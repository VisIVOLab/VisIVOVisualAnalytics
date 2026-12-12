# Datasets, catalogues and VBT

Opening data: FITS and HDF5 datasets (from a backend path, a URL or a SKAVA
access URL), node-side cutouts, CSV catalogues and VBT tables.

## Datasets

### `POST /v1/datasets/open`
Open a FITS file; registers a session.
```json
{ "path": "/data/cube.fits" }
```
`path` may also name a VBT volume (its data file or its `.head`), opened as a
cube of its first field, or a PLUTO binary output (see *PLUTO output* below). A compressed FITS (`.fits.gz`, `.fz`) is accepted
(see *Compressed FITS* below). Any other file type is answered with
`valid: false` ("Unsupported file type. Expected FITS (.fits, .fit, also
compressed: .fits.gz, .fz) or HDF5 (.h5, .hdf5, .bfdata).").
Response includes `dataset_id`, `session_id`, `kind` (`image`|`cube`), dimensions, WCS metadata (`wcs_status`, `wcs_warning_message`, `wcs_sanitized_axes`, `spacing`, `origin` (`CRVAL - CDELT * (CRPIX - 1)` on each axis: the linear value at pixel 0, which identifies the grid; on a projected sky axis it is not the sky position of pixel 0, which [`/v1/datasets/pixel_to_sky`](#post-v1datasetspixel_to_sky) or the header's WCS gives), `ctype[]`, `cunit[]`, `crval[]`, `crpix[]`, `cdelt[]` (a celestial axis written in `ARCSEC`, `ARCMIN`, `RAD` or another angular unit is converted: its `crval`, `cdelt` and `origin` are degrees and its `cunit` is `deg`, the same numbers the repaired WCS uses; a spelling WCSLIB refuses is also listed in `wcs_sanitized_axes`), and `radesys`, `equinox`: the header's `RADESYS` and `EQUINOX`, `""` and null when absent, which with the `CTYPE`s say the celestial frame of the sky axes), the spectral-axis summary (`spectral_axis_type` = the spectral `CTYPE`, `spectral_axis_unit`, always the display name of a spectral unit - `m/s`, `km/s`, `Hz`... - whatever the header's spelling: `m s-1`, `m / s`), beam (`beam_major`, `beam_minor`, `beam_pa` in degrees, `beam_per_channel`: true when a `BEAMS` table gives one beam per channel, the beam fields then being the header's, and `beam_source`: `header`, `user` for a beam typed with [`/v1/datasets/beam`](#post-v1datasetsbeam), `none`, or `not_applicable` for data without celestial axes such as VBT fields and raw simulation fields, where no beam can be set), `bunit` (the header's `BUNIT`, else the unit typed with [`/v1/datasets/intensity_unit`](#post-v1datasetsintensity_unit), possibly empty), `simulation_volume` and `physical_units` (see [`/v1/datasets/units`](#post-v1datasetsunits)), `intensity_unit` and `intensity_unit_note` (the unit of the values when `BUNIT` is missing: `K` when `TEMPSCAL` names a temperature scale, as on JCMT/ACSIS cubes with `TEMPSCAL = 'TA*'`, or when `BTYPE` or `LABEL` names a temperature; empty when nothing says; the note says which keyword gave it; `intensity_unit_source` says whose: `header`, `inferred`, `user` for a typed unit, `none`), and:

| Field | Type | Meaning |
|-------|------|---------|
| `rest_freq_hz` | `float \| null` | Header `RESTFRQ`, else `RESTFREQ`, in Hz. `null` when the header carries neither, or carries a non-positive value — a client must be able to tell "no rest frequency" from one it would divide by. Needed to place a rest-frame spectral-line list on a velocity axis, and to convert a frequency axis to velocity. |

The other response fields: `valid`, `error`, `active_axes`,
`degenerate_axes_summary`, `file_size_bytes`, `full_res_threshold_bytes` and
`recommended_load_mode` (`auto_full` or `preview_only`: a file at or above the
threshold should open as a preview first), and
`server_side_rendering_available` (this backend can host a
[render session](render.md) for the cube). For a multi-field source (a VBT
volume, a PLUTO output) `field_name` is the field opened and `fields` lists every field as
`{name, path}`, `path` being what `/v1/datasets/open` takes to open that field. The same response is returned by the
three routes below.

**VTK arrays (issue #553).** `path` may name a VTK file with a grid (legacy `.vtk`; XML `.vti`, `.vtr`, `.vts`) or a reference `<file>::vtk=<field>`. A file opens on its first field (the density for a PLUTO `.vtk`); `fields` lists the others (a vector's components are `<name>_x`, `_y`, `_z`). A field with one component whose samples are one run of the file is mapped in place (`byte_order` is refused); any other is copied once into the workspace cache, a plane at a time, with an axis of non-uniform spacing resampled to a uniform one by linear interpolation (the FITS header says so: `VTKRSMP`). A structured grid is a cube on cell indices (`VTKGRD = INDEX`). A PLUTO `.vtk` carries `PLUTOVAR`, `PLUTONUM` and `PLUTOTIM`, takes the run's `definitions.h` units as a `.dbl` does, and its outputs are a `/v1/volumes/series` series with times.

**PLUTO output (issue #315).** `path` may name a PLUTO binary output: a data
file (`data.NNNN.dbl` in `single_file` mode, `<var>.NNNN.dbl` or `.flt` in
`multiple_files` mode) with its `dbl.out` / `flt.out` and `grid.out` beside it,
the `.out` file itself (the newest output listed, its first variable whose file
is present), or a variable reference `<data file>::pluto-var=<name>`. The
variable is memory-mapped where it is (`.dbl` float64, `.flt` float32, in the
byte order the `.out` line gives; `byte_order` is refused), shape
(nx3, nx2, nx1) with x1 fastest, and the file's size is checked against the
grid. Nothing is read beyond the text files when it opens: a 32 GB variable
opens in milliseconds, with `recommended_load_mode: "preview_only"`. A 3-D run
is a `cube`, a 2-D run an `image`. `fields` lists the output's variables whose
files are present (a run copied one variable at a time offers only those);
face-centred fields (`Bx1s` …) are not offered.

*Companion files (issue #585).* `dbl.out` / `flt.out` and `grid.out` are looked
for, nearest first, in the data folder, its parent and the folder above that;
`definitions.h` (or a `pluto.ini` that sets a `UNIT_*`) there and in the data
folder's sibling folders (`app/pluto_source.py`, `find_companion`). Every
candidate passes the data-roots check. `/v1/datasets/open` and
`/v1/files/classify` take an optional `pluto_companions: {out?, grid?,
definitions?, forget?}` (paths on the backend; `""` forgets one; `forget` drops
everything kept first). The files are checked (readable inside the data roots,
parsing, and together describing the data file's size), then kept for the data
folder in `.pluto-companions.json` next to the physical-units store
(`VISIVO_PLUTO_COMPANIONS` overrides it), so every later open of that run, and
every worker that resolves a variable reference, finds them. A refusal is
`valid: false` with the file named, and nothing is kept. A data file that does
not open for want of files is `kind: "pluto"`, `opener: "unsupported"` in
`/v1/files/classify`, with `pluto_companions: {data, complete, reason, deduced,
files: [{role, label, required, path, how, note}]}` (`how`: `found`, `saved`,
`chosen`); `/v1/datasets/open` answers `valid: false` with the same reason.
`POST /v1/simulations/pluto/companions` (`{path, choice?}`, `path` a data file,
reference or Cartesian view) reports that status and, with `choice`, keeps it.

*A single variable without `dbl.out`.* `<var>.NNNN.dbl|flt` opens with only its
`grid.out`: `multiple_files` mode, the variable the name, the type the
extension, the byte order the one the samples read plausibly in, the file size
required to equal the grid's cells times the sample size (else 422-style
refusal naming both sizes). The record is marked `deduced`: its time and step
are not known, so `PLUTOTIM`/`PLUTOSTP` and `physical_units.time_code` are
absent. `data.NNNN.*` needs its `.out`. The header it is read with:

| Grid | Axes |
|------|------|
| Cartesian, every direction uniform (cell widths equal to 1e-6, plus the resolution `grid.out` was printed at, so an offset domain printed with few digits stays uniform) | `CTYPE` `X`/`Y`/`Z`, `CDELT` the cell width, `CRVAL` the first cell's centre at `CRPIX` 1, in code units; `PLUTOGRD = 'UNIFORM'` |
| Non-uniform, or a polar, cylindrical or spherical geometry | `CTYPE` `X`/`Y`/`Z` counting cells (`CDELT` 1, `CRVAL` 1 at the first: `grid.out`'s numbering), `PLUTOGRD = 'INDEX'` and `PLUTOWHY` the reason |

Every header also carries `OBJECT` and `PLUTOVAR` (the variable), `PLUTOTIM`
(the output time), `PLUTOSTP` (the step), `PLUTONUM` (the output number) and
`PLUTOGEO` (the geometry). A pyramid or cached product of a variable is keyed
by its data file, its `grid.out` and what its own `.out` line says, so a running
simulation appending outputs to the `.out` does not invalidate it.

**VBT byte order (issue #165).** For a VBT volume the request may carry
`byte_order` (`"little"` or `"big"`), and the response carries `byte_order`
(the order the values are read in), `byte_order_declared` (the `.head`'s) and
`byte_order_warning`; see [VBT byte order](#vbt-byte-order) below.

The open routes take the session from `X-Visivo-Session`; the reply carries the
`session_id` the client must echo from then on.

**Truncated FITS files.** Before a FITS file is opened, its size on disk is
compared with what its headers declare: every header and every HDU's data with
its padding, from the start of the file up to and including the image HDU that
is read. A shorter file is refused on all three open routes with **HTTP 422**
and the reason as `detail`, rather than opening and failing at the first read
with numpy's "buffer is too small for requested array":

```json
{ "detail": "The file Eridanus.fits is truncated: 697.9 GB on disk, 961.4 GB declared (5644 of 7776 planes present)." }
```

The parenthesis says how much is there: planes of a cube (every axis beyond
the second counts, degenerate ones included), rows of a 2-D image, or which HDU
is incomplete when that cannot be counted (a tile-compressed image, a table, an
HDU before the image). A file cut inside a header says so instead: "The file
x.fits is truncated: 1.0 kB on disk, ending inside the header of HDU 0." Sizes
are decimal (kB, MB, GB, TB); when both round to the same figure they are given
in bytes.

The check reads header blocks and `os.stat` only, never the data, so it costs
the same on a 1 TB cube. A tile-compressed image is sized as the binary table
it is stored in (rows plus heap, `PCOUNT`), and random groups and `GCOUNT` are
followed as the FITS standard has them. Not refused: bytes after the declared
end; a file cut only inside the last 2880-byte padding block (all the data is
there, and astropy reads it); a truncated HDU after the one being read. A
gzip-compressed FITS (`.fits.gz`) is checked once decompressed (below); a
truncated gzip stream is refused there. All other open failures still answer
200 with `valid: false`.

**Compressed FITS.** `.fits.gz` (`.fit.gz`, `.fts.gz`) and tile-compressed
files (fpack, `.fz`, or any FITS whose image HDU is a `ZIMAGE` binary table)
open like their uncompressed versions. Neither can be memory-mapped, so the
first open decompresses the file once into the workspace cache
(`VISIVO_DECOMPRESS_CACHE_DIR`, see [Configuration](../configuration.md)) as an
ordinary FITS file, and every reader (previews, slices, moments, spectra, the
brick pyramid, render sessions, SODA) reads that copy. Tile-compressed images
become image HDUs (an fpack primary, `ZSIMPLE = T`, becomes the primary again,
as funpack does); other HDUs are copied byte for byte. The copy keeps the
source's name without the compression suffix (`cube.fits.gz` → `cube.fits`), so
products are named as from the uncompressed file. Opening the same file again
finds the copy (keyed by path, size and modification time). The dataset keeps
the original path: the session entry has it as `source_path`, and provenance
(`/v1/reproducibility/provenance`, product provenance) names it, never the
cache. Lossy fpack quantisation of floats (`fpack` default, `-q 4`) is
already in the file; the copy holds exactly what cfitsio/astropy decompress.

**CASA images and MIRIAD datasets (issue #495).** `path` may name a directory
that is one image: a CASA image (a casacore table: `table.dat`, `table.info`
with `Type = Image`, the pixels in `table.f0_TSM0`, an optional `mask0` table)
or a MIRIAD dataset (`header` and `image`). Neither is a file to memory-map, so
the first open converts the directory once into an ordinary FITS file in the
same cache as the compressed FITS above, by the same mechanism (locks,
eviction, `source_path`, [`/v1/tasks/decompress`](tasks-finders.md) with
progress and cancel), and every reader then reads that file. The copy is named
as the directory without `.image`/`.mir` (`cube.image` → `cube.fits`);
`compression` in the session entry and the task result reads `casa` or
`miriad`. The readers are in the backend (`app/casa_image.py`,
`app/miriad_image.py`), pure Python on top of numpy and astropy: python-casacore
has Linux wheels only and casatools is a 70 MB binary per platform, so neither
could ship in the release bundles, and the part of the format an image needs is
small. What is written: the pixels (a pixel the CASA default mask blanks is
NaN, as CASA's FITS export writes it); `CTYPE`/`CRVAL`/`CDELT`/`CRPIX`/`CUNIT`
of every axis, a rotation as `PCi_j`, `RADESYS`, `EQUINOX`, `LONPOLE`,
`LATPOLE`, `PVi_m` of the projection; Stokes; `BUNIT`, `BTYPE`, `OBJECT`,
`TELESCOP`, `DATE-OBS`, `RESTFRQ`, `SPECSYS`; the beam as `BMAJ`/`BMIN`/`BPA`,
or, for a per-channel beam, the `BEAMS` table CASA writes. The spectral axis
keeps its stored unit (CASA: `FREQ` in Hz; MIRIAD `VELO-*`: `VRAD` in m/s with
the frame as `SPECSYS`; MIRIAD `FELO-*`: the `FREQ` grid it is linear in, which
needs `restfreq`). MIRIAD stores angles in radians, frequencies in GHz and
velocities in km/s; they are converted. Refused with a message that names the
reason: complex pixels, a tabulated spectral axis, a Stokes axis that is not a
regular sequence, a removed axis, a truncated pixel file, a file inside the
directory that is a link out of it, MIRIAD `visdata`. A MIRIAD `mask` item is
not applied (a `HISTORY` card says so). The directory goes through the data
roots like any path; no read leaves it. The classifier, the header route and
the file preview answer for the directory from its converted header.

A large `.fits.gz` takes a while to decompress (about 5 s for 2 GB on an
M-series laptop, warm disk): `/v1/datasets/open` does it in one request, off
the event loop; [`POST /v1/tasks/decompress`](tasks-finders.md) does it as a
task with progress and cancellation, after which the open is a cache hit. The
desktop client uses the task, and for a cached copy the task's create response
already says `completed`, so a reopen costs what a plain open does. The
headers of a `.fits.gz` (for the classifier and the size estimate) are read
off the start of the gzip stream, without decompressing the rest of it. Refusals, as `valid: false` with the reason: a truncated
gzip stream ("x.fits.gz is truncated: the gzip stream ends before its end
marker …"), a damaged gzip or tile-compressed file, a gzip that does not hold a
FITS file, a cache disk without room, a cache whose limit cannot be met; a
gzip of a truncated FITS is refused with HTTP 422 like any truncated FITS. If
the cached copy is deleted while the dataset is open, the next request on it
answers **503** with `Retry-After` while the copy is made again.

### `POST /v1/datasets/pixel_to_sky`

The ICRS position of a pixel of an open image or cube, from the file's full
WCS; used for SAMP `coord.pointAt.sky`. See [SAMP](samp.md), "Pixel positions".

### `POST /v1/datasets/beam`

Type the restoring beam of a FITS image or cube whose header has none (no
complete `BMAJ`/`BMIN` and no `BEAMS` table), or forget it.

```json
{ "dataset_id": "...", "major_arcsec": 15.0, "minor_arcsec": 15.0, "pa_deg": 0.0,
  "clear": false }
```

`minor_arcsec` defaults to `major_arcsec` (a circular beam) and `pa_deg` to 0.
The beam is kept with the file, not the session: it is stored in
`.beam-overrides.json` in the Workspace (or `$VISIVO_BEAM_OVERRIDES`), keyed by
the file the user opened and valid while that file is unchanged (size,
modification time, inode). Every later request on the file, in any session
and in every worker process, then sees it as if the header carried
`BMAJ`/`BMIN`/`BPA`: per-beam fluxes, beam areas and the per-beam error terms
use it, and moment maps and PV diagrams saved as FITS carry it with a
`COMMENT` saying it was typed. Reopening the file reports
`beam_source: "user"`. A complete header beam is never overridden; an
incomplete one (only one of `BMAJ`/`BMIN`, or a zero or non-finite value) is,
and `note` says so. Rewriting the file, a header edit included, retires the
typed beam.

Response: `valid`, `error`, `beam_major`, `beam_minor`, `beam_pa` (degrees,
as in the open response), `beam_source` and `note`. `valid: false` when the header
already has a beam (the header's beam is returned), when `major_arcsec` is
missing, when an axis is not positive, the minor axis exceeds the major, the
major exceeds 10 degrees, or the position angle is not finite, and for a
dataset that is not a FITS image or cube or has no celestial axes (`beam_source: "not_applicable"`).


### `POST /v1/datasets/intensity_unit`

Type the intensity unit of a FITS image or cube whose header has no `BUNIT`, or
forget it. Nothing is converted: the values are taken to be in that unit.

```json
{ "dataset_id": "...", "unit": "K", "clear": false }
```

`unit` is kept as typed (trimmed, plain ASCII, at most 68 characters; `Jy/beam`,
`mJy/beam`, `K`, `K (Tmb)`...), not parsed. Like the typed beam it is kept with
the file, in the same store (`.beam-overrides.json`, one entry per file that
holds the beam, the unit or both), valid while the file is unchanged. Every
later request on the file, in any session and worker process, sees the unit as
if the header carried `BUNIT`: the open response (`bunit`, `intensity_unit`,
`intensity_unit_source: "user"`), spectra, statistics, per-beam fluxes (a typed
`Jy/beam` makes the cube a per-beam one), moments, PV, channel maps, map maths
and exports, and the colour bars of the clients. A FITS product written from it
carries `BUNIT` and a `COMMENT` saying the unit was typed; the file itself is
never changed. A header `BUNIT` is never overridden (`valid: false`); a unit
inferred from `TEMPSCAL`/`BTYPE`/`LABEL` is, and `note` says so. Rewriting the
file retires the unit.

Response: `valid`, `error`, `bunit`, `intensity_unit`, `intensity_unit_note`,
`intensity_unit_source` and `note`. `valid: false` for an empty or non-ASCII
unit, one over 68 characters, a header that has a `BUNIT`, and data that is not
a FITS image or cube.

### `DELETE /v1/datasets/{dataset_id}`
Close a dataset of the session (any kind: image, cube, catalogue, VBT); what it
holds (a catalogue's table, a VBT's memory map) is dropped. The desktop sends
it when the last user of a dataset lets go: a window, a dialog, or the layer,
field or product that opened it (`app/DatasetUsers.h`, `app/DatasetRelease.h`).
`GET /v1/sessions/{session_id}/datasets` lists what is still open; its length
is the count shown by *View ▸ Diagnostics ▸ Count datasets*. Answers
`{"valid": true, "error": "", "closed": true}`, or `closed: false` when the
session has no such dataset (already closed or expired), which is not an error.

### `POST /v1/units/brightness`

What a brightness can be shown in (issue #582). Request: `bunit`, the file's own
unit. Response: `valid`, `file_unit` and `options`, a list of `{unit, fits, scale}`: the
file's unit first (scale 1), then the other prefixes of its Jy (Jy, mJy, `µJy`) or K (K, mK)
with what stands next to it kept (`Jy/beam` offers `mJy/beam`, `Jy/beam km/s` offers
`mJy/beam km/s`). `unit` is what a viewer prints, `fits` the ASCII a `BUNIT` card carries
(`uJy/beam`) and `scale` what a value in the file is multiplied by to be shown in it. The
unit is parsed with astropy (case-only spellings such as `JY/BEAM` are read); a unit it
cannot parse, or one with neither Jy nor K, has an empty `options`: no conversion is
offered. Nothing is stored and the data is never rewritten. The routes that take a
`display_unit` (moments, PV, `save_subregion`, `save_channel_2d`) accept only one of these.

### `POST /v1/volumes/series`
`{"dataset_id"}` of an open volume (issue #586): the outputs of the run it
belongs to, for the cube window's timeline. Answers `valid`, `kind`, `paths`
(references `/v1/datasets/open` takes, in order), `numbers`, `times`, `time_unit`,
`index` (of the open one) and `count`.

- A **PLUTO** variable (`kind: "pluto"`): the outputs `dbl.out` / `flt.out`
  lists, read through `pluto_source.parse_out`, whose file for that variable is
  present (`variable_file`) and that the data roots allow; where a restart wrote
  an index again, the last line. Each member is the same variable of that
  output (`data.0062.dbl::pluto-var=rho`). `times` are the output times of the
  `.out` file in code units (`time_unit: "code"`); the client converts them with
  the run's time factor, as for the open output's `physical_units.time_code`.
  The series is the `.out` file's own list: the name-based detection of
  `/v1/points/series` does not match PLUTO names (`data.0061.dbl` has no digits
  before its first dot).
- **Any other volume** (`kind: "files"`: a VBT field, an HDF5 volume, a FITS
  cube): the files in its folder whose names differ only in the last run of
  digits of the stem (`app/snapshot_series.py`), each member the open reference
  with its file replaced (`snap_008.bin::vbt-field=1::vbt-order=little`);
  `times` are null.

A series of one when the run has no other output. Only names and the `.out`
file are read (`app/volume_series.py`); a member is opened as any volume is.

### `POST /v1/datasets/units`

Physical units of a dataset (issue #524), one table for every reader in
`app/physical_units.py`: `{column: {factor, unit[, source]}}`, the factor that
makes the column physical and the unit it is then in. Each reader states its
own columns (a Gadget snapshot through its unit system, `Component.physical()`;
a RAMSES family or output folder from the `unit_l`, `unit_d`, `unit_t` of its
`info_*.txt`: `x`, `y`, `z`, `dx` in kpc, `vx`.. in km/s, `mass` in Msun,
`density` in g/cm³, `pressure` in erg/cm³, proper at the output's `aexp`;
a PLUTO output through the run's code units; a VBT field or a FITS cube has
none of its own), `scales(path)` lays what the user typed over them, and every
route, export and client reads that. What was typed is kept with the file
(`$VISIVO_PHYSICAL_UNITS`, else `.physical-units.json` in the workspace; under
the cross-process lock of the other stores). Data are never rewritten: a viewer
shows `value * factor` in `unit` and asks the data routes for `value_scale`
(see [`/v1/cube/slice`](cube.md)).

A volume has the columns `value` (the variable's values), `x`, `y`, `z` (its
coordinates) and, for PLUTO, `time`; a Gadget snapshot its own (`x`, `mass`,
`hsml`, `vx`, ...). A column that is absent has no known conversion (code
units).

Request (`DatasetUnitsRequest`): `dataset_id`; `unit_density` (g/cm³),
`unit_length` (cm), `unit_velocity` (cm/s), the run's units, shared by every
variable and output of a PLUTO run; `columns`, `{column: {factor, unit}}`, a
typed conversion for any column of the dataset (the coordinates and the time
of a PLUTO run are shared by its variables; a Gadget column is shared by the
snapshot's particle types); `clear` (forget everything typed for this dataset
and run, then apply the rest). A factor must be a positive finite number
(`valid: false`). For a simulation volume or a particle snapshot (`valid:
false` otherwise). After a change on a Gadget dataset the profile and total
routes use the new factors.

Response (`DatasetUnitsResponse`): `valid`, `error`, `physical_units`. The
same object is in the open response of a volume, with `simulation_volume`
(true for a VBT field, a PLUTO variable, or a cube whose three axes are `X`,
`Y`, `Z`): `columns`, `active` (a column was stated by the run or typed),
`source` (`definitions`, `user`, `none`), `origin` (the `definitions.h` it was
read from), `variable`, `unit_density`, `unit_length`, `unit_velocity` (cgs,
null when unknown), `value_quantity` (`density`, `velocity`, `pressure`,
`magnetic`, or empty) and `time_code` (the output's time in code units,
PLUTO). Each column carries `source`: `definitions`, `user`, or empty for a
reader's own table.

Priority: what was typed, then the producer: for PLUTO the `UNIT_*` of the
run's `definitions.h` (or a `pluto.ini` that sets them) in the data directory
or up to two above it; for Gadget the snapshot's unit system (header,
parameter file, `VISIVO_GADGET_UNITS`); then nothing (code units).
Expressions are evaluated with PLUTO's `CONST_*` (`(1.0e-24*CONST_mp)`);
anything else in a definition is ignored. Derived as PLUTO does: time = L/V,
pressure = ρV², magnetic field = V√(4πρ) (Gaussian). Variables are matched by
name (`rho`; `vx1`…, `vr`, `vphi`; `prs`; `Bx1`…; `tr1`… are dimensionless
and stay unconverted); another variable gets a factor only if typed. A grid
shown in cell indices (`PLUTOGRD = INDEX`) has no coordinate columns.

### `POST /v1/datasets/open_url`
Download a FITS or HDF5 file from an `http(s)` URL into the backend's cache and
open it as a session dataset. Used after a SKAVA discovery, when the dataset
lives on another node.

```json
{ "url": "https://node.example.org/data/cube.fits",
  "obs_id": "", "bearer_token": "" }
```

| Field | Meaning |
|---|---|
| `url` | `http://` or `https://` address of the file |
| `obs_id` | SKAVA observation id; used only to name the cached file |
| `bearer_token` | Sent to the remote node as `Authorization: Bearer …` |

The file is cached under `<workspace exports>/skava_cache/`, keyed by a hash
of the URL, so the same URL is downloaded once; it is streamed to disk in
8 MiB chunks with a 600 s timeout. The URL goes through the SSRF check:
when `VISIVO_OPENURL_ALLOWED_HOSTS` is set, only the listed hosts are
accepted; otherwise private addresses are refused only when
`VISIVO_OPENURL_BLOCK_PRIVATE=1` (federated nodes often sit on private
networks). A refused URL, a remote
HTTP error or a file that does not classify is answered with `valid: false`
and the reason. A truncated download is refused with 422 (see above) and
removed from the cache, so opening the URL again downloads it again; so is a
damaged gzip or tile-compressed download (`valid: false`).

### `POST /v1/datasets/open_skava`
Open a dataset in place on this node, from the `file://` access URL a SKAVA
DataLink returned ("compute next to data": nothing is copied).

```json
{ "obs_id": "ivo://…", "access_url": "file:///data/survey/cube.fits" }
```

`obs_id` is required and recorded with the dataset. `access_url` must be
`file://` with no host (or `localhost`); an `http(s)` URL is refused with a
pointer to `/v1/datasets/open_url`. When `VISIVO_DATA_ROOT` or
`VISIVO_DATA_ROOTS` is set, the resolved path must lie inside one of those
roots. Failures are answered with `valid: false`, except a truncated FITS
file: 422, as above.

### `POST /v1/datasets/cutout`
Cut a FITS subset out of a node-local dataset. This is what SKAVA's SODA
service delegates to, and what the desktop's SODA subset action calls.

```json
{ "obs_id": "ivo://…", "access_url": "file:///data/survey/cube.fits",
  "pos": "CIRCLE 83.82 -5.39 0.1", "band": "0.2106 0.2112",
  "time": null, "responseformat": "application/fits",
  "save_to_workspace": true }
```

| Field | Meaning |
|---|---|
| `obs_id`, `access_url` | As for `open_skava`; the same path rules apply |
| `pos` | SODA position: `CIRCLE <ra> <dec> <radius>` or `RANGE …`, degrees |
| `band` | `<min> <max>` wavelength in metres |
| `time` | Accepted, not a sliceable axis |
| `save_to_workspace` | `false` (default): the FITS is the response body. `true`: the cutout is written under `<workspace exports>/soda_cutouts/` and the reply is JSON |

With `save_to_workspace: false` the response is `application/fits` with a
`Content-Disposition` filename and an `X-Soda-Applied` header naming the
constraints that were applied. With `true` it is
`{valid, error, obs_id, path, applied}`, `path` being the backend file to open
with `/v1/datasets/open`. Errors are HTTP: 400 (missing `obs_id`, refused
access URL, unusable cutout parameters), 415 (not a supported FITS dataset),
422 (a truncated FITS file, with the message of the open routes).
This route needs the token but no session.

---

## Catalogue

### `POST /v1/catalogue/open`
Open a catalogue file on the backend.
```json
{ "path": "/data/catalogue.csv", "format": "csv" }
```
A CSV with a `DESIGNATIONFT` column (the VLKB band-merged view) is read as one row per source:
rows with the same designation are merged and the response's `notes` says so
(`notes` is a list of strings, empty otherwise). A table with `GLON`/`GLAT`
reports them in `coordinate_fields` with `system: "galactic"`.

`format` is `csv` (default), `votable`, `fits`, `ipac`, `speck`, `vbt`,
`gadget` or `ramses`. A RAMSES output (issue #549) is recognised the same way:
its `output_NNNNN` folder, any file in it (`info_*.txt`, `amr_*.out*`,
`part_*.out*`) or a family reference `<output folder>::ramses-family=<slug>`
(`dm`, `stars`, `sinks`, ..., and `cells`: the leaf cells of the mesh, issue
#550) opens that particle family (dark matter first)
as a table of particles, response `format: "ramses"`
([RAMSES outputs](../design/ramses-outputs.md)). A Gadget snapshot (issue #31) is recognised by its content whatever
format is asked for: a file of it, its `snapdir` folder, or a particle-type
reference `<first file>::gadget-type=<N>` opens that particle type (the first
with particles for a file or a folder) as a table of particles, read in place
([Gadget snapshots](../design/gadget-snapshots.md)). A reference to a type
with no particles answers `valid: false`, and a snapshot opens one type at a
time (not with `paths`).
A Tipsy/ChaNGa snapshot (issue #553, recognised by its header counts and exact size), the points of a VTK file (polydata, an unstructured grid), or a species of an importer XML table opens the same way, by the file or by a reference (`<file>::tipsy-family=gas|dark|star`, `<file>::vtk-points=points`, `<file>::xml-species=<species>`), response `format` `tipsy`, `vtk` or `xmltable` and `components` the families or species ([importer formats](../design/importer-formats.md)). Columns are strided views of the files; a Tipsy file's `<name>.<array>` ChaNGa arrays are columns too. A family of a Hecuba store opens by its `.hecuba` descriptor or a reference (`<descriptor>::hecuba-family=gas|dark|star`), response `format` `hecuba`; the store is fetched on open and released when the last dataset of the descriptor closes. A VOTable with `BINARY` or `BINARY2` data is an ordinary catalogue (`format` `votable`): astropy reads it.
A generic HDF5 file (issue #552) opens with `format` `hdf5` through a table reference `<file>::hdf5-table=/group[offset:count]` (either separator is accepted), or by the file when it holds one table; with several the answer is `valid: false` listing the references. Columns of a contiguous, uncompressed dataset are views of the file's map; the others are read by rows in whole chunks (the Gadget reader's windows and cache budget), so opening reads no data. It is a component of the particle seam, so sampling, filters, profiles and the ray-traced renders read it as they read a snapshot.
`csv` is any delimited text table: the separator (comma, tab or semicolon) is
detected as `/v1/files/classify` detects it, on the same first 8 KB — the
first one that splits the first lines (up to ten, `#` comments and blank lines
left out) into the same number of fields, two or more. Quoted fields may hold
any separator. With N the field count of the first line not starting with `#`:

- the header is that line, unless the `#` line just above it (blank lines
  allowed between), with the `#` and the spaces around it removed, splits into
  N non-empty names none of which is a number while that first line holds a
  number: then the `#` line is the header (`#id,ra,dec` over `1,10,20`);
- below the header, a line starting with `#` is a comment, and skipped, only
  when it does not split into N fields; one that does is a row (a source named
  `#S5`). A `#` inside a quoted field spanning lines is part of the field;
- a semicolon table is read with decimal commas when at least two columns of
  its first rows are entirely numbers written that way (`12,5`) and no number
  in them has a decimal point; a single column such as `1,2` is left as text.

A file no separator makes consistent is read as a plain comma-separated file
was always read (short rows padded, a trailing comma, a single column) when
that gives a number somewhere; otherwise it answers `valid: false` with an
error saying it is not a delimited text table. A header with no rows opens as
an empty catalogue.
`paths` (optional) opens several files of the same format, with identical
columns, as one catalogue; `path` is then only a label.
Returns `dataset_id`, `session_id`, `num_rows`, the field list with types
(`fields`), the detected coordinate columns (`coordinate_fields`: `ra`,
`dec`, `glon`, `glat`, `x`, `y`, `z` and `system`, one of `sky`, `galactic`,
`cartesian`) and `server_side_rendering_available` (a VBT point table on a
backend that renders server-side), `format` (the format read), `particles`
(a simulation's particles read in place, a VBT of points or a snapshot's
particle type: always cartesian, drawn ray-traced by default in VR), `path`
(the path the dataset is known by: a snapshot's particle-type reference),
and for a snapshot `components` (its particle types, `[{name, path,
num_rows}]`), `snapshot` (format, files, time, `scale_factor`, `redshift`,
`box_size`, `omega0`, `omega_lambda`, `hubble_param`, `mass_table`,
`npart_total`, `units`, `blocks`, `skipped_blocks`) and `component` (type,
name, columns, `units` per column as stored, `physical` factor and unit per
column, `derived` columns and how they were computed, `mass_from_table`).
A missing file or one that does not parse is answered with `valid: false`.
With `format: "vbt"` the request may carry `byte_order` and the response
carries `byte_order`, `byte_order_declared` and `byte_order_warning`
([VBT byte order](#vbt-byte-order)); `byte_order` with any other format is
answered with `valid: false`.

### `POST /v1/catalogue/subset`
Legacy: return up to `max_rows` (default 100000) rows without filtering.

### `POST /v1/catalogue/query`
Paginated, filtered query.
```json
{
  "dataset_id": "...",
  "limit": 50000,
  "offset": 0,
  "filters": [
    { "field": "flux", "op": ">", "value": "0.1" }
  ],
  "sort": { "field": "flux", "direction": "desc" }
}
```
`limit` defaults to 100000 and `offset` to 0; `sort.direction` is `asc`
(default) or `desc`. Filter operators: `=`, `!=`, `<`, `<=`, `>`, `>=`,
`in` (comma-separated values) and `contains` (case-insensitive), for a loaded
catalogue and a snapshot's particle type alike. On a particle type read out of
core, a sort orders NaN last and equal values by row number ascending in both
directions, so successive pages neither repeat nor skip rows; `offset + limit`
may not exceed 1,000,000.
Response: `total_rows`, `returned_rows`, `rows[]` (key-value maps), and
`row_index[]`: for each returned row, its 0-based position in the catalogue as
opened, before any filter, sort or sample (empty if the table's index cannot
say). SAMP row messages use these numbers.

`"even_sample": true` (with `"phase"`, default 0): when more rows match than
`limit`, one in every `step` of them from the `phase`-th, instead of a page;
`offset` then does not apply and the response gives `step`
(⌈`total_rows` / `limit`⌉). The phases 0 … `step` − 1 together are every
matching row once. The desktop loads a point table this way: a simulation's
table is stored by region of space, so its first rows are a few blocks of it,
while an even sample covers it all.

Supported filter operators: `<`, `<=`, `>`, `>=`, `=`, `!=` (numeric on a numeric
column, string comparison otherwise), `contains` (case-insensitive substring)
and `in` (comma-separated values). An unknown field or operator is answered
with `valid: false`.

A spatial selection is a filter with `"op": "inside"` or `"outside"` and a
`box` (`{"fields": [x, y, z], "min": [...], "max": [...]}`) or a `sphere`
(`{"fields": [x, y, z], "center": [...], "radius": r}`). Either may carry
`"period": L`, the length of a periodic box: distances then use the nearest
periodic image and a box wraps round the faces. Without it, a cosmological
Gadget snapshot's `BoxSize` is the period of its position columns (`x`, `y`,
`z`, `centre_of_mass_*`) when the run is periodic (a Gadget-4 `Config/PERIODIC`,
`periodic=` in `VISIVO_GADGET_UNITS`, else a comoving run); `"period": 0`
turns wrapping off. A VBT or catalogue
wraps only when the period is given. On a loaded table the selection is one
boolean mask applied with the scalar filters, so a big-endian VBT read in
place works and only the page's rows are copied.

### `POST /v1/catalogue/diagnostics`

Exact histogram and summary moments over the complete filtered population:

```json
{
  "dataset_id": "...",
  "field": "rho",
  "weight_field": "mass",
  "bins": 64,
  "range_min": 1e-12,
  "range_max": 1e-3,
  "percentiles": [16, 50, 84],
  "filters": [
    { "field": "x", "op": ">=", "value": "-1000" }
  ]
}
```

`weight_field`, the range (both ends or neither) and `percentiles` (at most
16, each strictly between 0 and 100) are optional; `bins` is between 4 and
512. The response contains `selected_rows`, `finite_rows`,
extrema, mean and standard deviation (population, combined chunk by chunk with
Chan's update, so it keeps its digits far from zero), the `sum` of the finite
values, `percentiles` (`[{percentile, value}]`, in the order asked, of the
finite values, unweighted, with numpy's default definition: exact when at most
four million finite rows were selected, within 3e-8 of the column's range
beyond), optional `weighted_mean`
and `weight_sum`, `bin_edges`, `counts`, the field and weight units, and
textual weighting and selection provenance. Counts are floating point because
weighted bins contain sums of weights. A loaded table is read a million rows
at a time, only the columns the filters, the field and the weight need.

### `POST /v1/tasks/catalogue_diagnostics`

The same request and computation as a task, for a table large enough that the
two passes take a while: the answer is `{task_id, status: "running"}`. It
takes one of the session's compute slots until the computation ends (HTTP 429
when none comes free), as the other heavy tasks do.
`GET /v1/tasks/{task_id}` gives `progress` (0 to 1 over the passes: the moments;
a second one for the histogram of an automatic range and the percentiles'
coarse histogram; a third for the percentiles' refinement, made only when
`percentiles` is not empty and more than four million finite rows were
selected) and, once `completed`, `result`, the diagnostics
response above (`valid: false` with the reason for an unknown field or a bad
range). `DELETE /v1/tasks/{task_id}` stops it between two chunks (status
`cancelled`).

For out-of-core particle tables the calculation is a bounded-memory two-pass
scan over the full component. It is independent of the point-render sample and
render budget. Non-finite field values are excluded. A row whose weight is non-finite
or negative weighs zero in the weighted mean, weight sum and histogram, and
stays in the unweighted count, range, mean and standard deviation, which do
not depend on the weight field. An unknown field, invalid range or
population with no finite values returns `valid: false`.

### `POST /v1/catalogue/profile` and `POST /v1/tasks/catalogue_profile`

Radial profile of the selected particles of a catalogue (a Gadget particle
type read out of core, a VBT or another loaded table), in log-spaced shells
around a centre. The task route takes the same body and is polled and
cancelled like `/v1/tasks/catalogue_diagnostics`, reporting progress over the
centre search and the passes.

```json
{
  "dataset_id": "...",
  "filters": [],
  "position_fields": ["x", "y", "z"],
  "velocity_fields": null,
  "mass_field": null,
  "columns": ["temperature", "radial_velocity"],
  "centre": { "mode": "shrinking_sphere", "start": null, "initial_radius": null,
              "shrink_factor": 0.975, "min_particles": 1000, "velocity": null },
  "r_min": null, "r_max": null, "bins": 32,
  "axis": null,
  "period": null,
  "geometry": "spherical", "z_min": null, "z_max": null,
  "radius_unit": "table", "radius_reference": null
}
```

- `radius_unit`: what `r_min`, `r_max`, `z_min` and `z_max` are measured in.
  `table` (default) is the table's own length unit, a Gadget snapshot's
  comoving kpc/h. `kpc` is physical kpc, through the reader's factor
  (× a / h for a comoving run; refused when the position columns have no
  declared kpc factor). `r200` and `r500` are units of the object's R_200
  (`group_r_crit200`) or R_500 (`r500`), read from the row of the **target**
  catalogue the centre uses (an HDF5 SubFind catalogue; the legacy `group_tab`
  has neither column and is refused with that explanation), or `radius_reference`
  (a length in table units) when given. The radius is converted from the
  catalogue's unit to the particles' through the kpc factors both declare. The
  shell edges of `profile` stay in table units; `profile.radius_axis` repeats
  them in the unit asked, `{unit, factor, note, r_lo, r_hi, r_mid, r_mean}`
  (`z_*` for an axial profile; `factor` multiplies a table value), and the
  provenance states `radius_unit`. The centre search's `start` and
  `initial_radius` remain in table units.
- Projected surface density in annuli along a chosen axis is
  `geometry: "cylindrical"` with `axis` (see below): `surface_density` in
  `units.physical.surface_density` (Msun/kpc² for a Gadget snapshot). Mass-weighted
  temperature, entropy and radial velocity are `columns` of a gas component
  (`temperature`, `entropy`, `radial_velocity`; the mean is mass-weighted);
  bound the gas of one object with `r_max` and a `sphere` filter of the same
  radius about its centre so that only its particles are read.
- `velocity_fields`: `null` uses `vx, vy, vz` when present, `[]` none.
  `mass_field`: `null` uses `mass` when present, `""` gives every particle
  weight 1 (densities are then number densities).
- `columns`: numeric columns profiled per shell, plus the derived
  `radial_velocity` and `mach_radial` (v_r / `sound_speed`, dimensionless;
  needs the velocity fields and a `sound_speed` column, as a Gadget gas
  component has). The provenance gives `derived_columns` (the formula and
  γ of `sound_speed`) and `mach_radial`.
- `period`: `null` is the dataset's own box (a periodic Gadget snapshot), `0`
  turns wrapping off, a length sets it on the three position fields.
  Distances use the minimum image.
- `centre.mode`:
  - `point` with `point: [x, y, z]`;
  - `target` with `target_dataset_id` and `target_row`, the position columns
    of a row of another open catalogue, such as a SubFind group or subhalo.
    It is taken to be in the particles' coordinate units;
  - `shrinking_sphere`. The nested shrinking spheres of Power et al. (2003),
    mass-weighted. Each sphere is `shrink_factor` times the last and holds
    only the particles of the previous one. The search stops before fewer
    than min(`min_particles`, max(100, 1 % of the selection)) particles
    remain. The default start is the periodic centre of mass (Bai & Breen
    2008), and the default initial radius is the largest distance from it.
    Step 0 is the centre of the start sphere itself. A selection with fewer
    than 100 particles, or a start sphere holding fewer than the minimum,
    is refused. A table is read twice, not once a step. The first pass
    counts the selection and keeps a random sample (fixed seed, so a table
    gives the same sample; not tied to the row order) of at most 1 million
    rows, one row in `stride`; a selection that fits is kept whole and the search
    is exact. Otherwise the spheres shrink on the sample until one holds
    about 500 000 particles, and the second pass collects the particles
    within 1.25 times that radius of its centre, which the remaining steps
    use exactly (more passes only when they do not fit in 2 million rows,
    with one bit per row for the current sphere's members). The sample is
    checked against the whole selection: its weight times the stride must be
    the selection's total weight within 5 standard errors, and the first
    exact sphere must hold about the predicted count (within a factor 2) with
    its centre of mass within half its radius of the sample's estimate. If
    either fails, `sample_rejected` says so and the search reads the table
    once per step (slow, exact). On the 44.8 M gas
    particles of a Gadget snapshot this takes about two profile passes
    instead of about 35 minutes. The nested spheres of the last steps are
    those of the exact algorithm; the early ones follow the sample, so the
    centre agrees with the exact one to within the last sphere.
- `centre.velocity`: velocities are measured relative to it. They are
  peculiar velocities, without the Hubble flow. The default is the
  mass-weighted mean velocity of the smallest sphere about the centre that
  holds 1000 particles. A small sphere keeps a halo's own motion from being
  diluted by the background of a large selection.
- `axis`: the polar axis of the polar and azimuthal velocity components. The
  default is the angular momentum, about the centre and in the centre's
  frame, of the particles of that same sphere. The table's z is used when the
  angular momentum vanishes. The radial velocity does not depend on it.
- `r_max` defaults to the smallest of the largest distance, half the period,
  and the distance to the nearest boundary of the selected region on the
  position fields. The boundaries counted are `inside` boxes and spheres,
  comparisons such as `x > 10` (half-spaces), and the nearest point of an
  `outside` box or sphere. `r_min` defaults to the larger of the smallest
  positive distance and `r_max`/1000.

- `geometry`: `spherical` (default, shells in the distance from the centre),
  `cylindrical` or `axial`. Both of the last two use an axis through the
  centre: `axis` if given, else the angular momentum of the particles of the
  centre-velocity sphere above (needs velocities), else the table's z. The
  result's `axis` says which. R, the distance from the axis, and z, the
  signed height along it, come from the minimum-image vector from the centre.
  - `cylindrical`: log-spaced annuli in R from `r_min` to `r_max` (`r_max`
    as above; `r_min` defaults to `r_max`/1000). With both `z_min` and `z_max`, only particles with
    `z_min` ≤ z < `z_max` count (a slab); without them the whole selection
    along the axis does.
  - `axial`: linear slabs in z from `z_min` to `z_max` (default ±the
    `r_max` default above). `r_max`, when given, keeps only particles with
    R < `r_max`; `r_min` is refused.
  - `axis` no longer needs velocities for these two.

The response has `profile`, `centre`, `units` and `provenance`.

`profile`:
- `r_lo`, `r_hi`, `r_mid` (geometric) and `r_mean` (mass-weighted);
- `complete`: true while the shell is inside the selected region (as for
  `r_max`) and within half the period. It is never true when the centre
  itself is outside the region;
- `count`, `mass`, `density` (shell mass over shell volume);
- `enclosed_mass`: every particle closer than `r_hi`, those inside `r_min`
  included;
- `inside_r_min`, `outside_r_max`, `selected_rows`, `r_min`, `r_max`,
  `complete_radius`;
- `columns.<name>`: `mean`, `std`, `p16`, `median`, `p84` (mass-weighted),
  `weight`, and `quantile_axis`. The quantiles are read from a 1024-bin
  histogram per shell, refined once inside the quantile's bin, on log10 when
  the shell's values are positive and span more than a factor 100;
- with velocities, `velocity`: `centre_velocity`, `axis`,
  `centre_velocity_from` (the radius and particle count of the central
  sphere, and where the velocity and axis came from),
  `mean_radial`, `mean_azimuthal` (over the particles with finite
  velocities; the others still count in the mass and density), `sigma_r`, `sigma_theta`, `sigma_phi`,
  `sigma_1d` = sqrt((σ_r² + σ_θ² + σ_φ²)/3), each about its shell mean so
  that infall and rotation are not counted as dispersion, `beta` = 1 −
  (σ_θ² + σ_φ²)/(2σ_r²), and `sigma_cartesian_with_streaming`.

Empty shells give `null`.

With `geometry: "cylindrical"` the bins keep the `r_*` names (R) and
`inside_r_min`, `outside_r_max` (now with their mass too), and add:
- `surface_density`: annulus mass over π (r_hi² − r_lo²), the selection
  projected along the axis;
- `density`: annulus mass over that area times `z_max − z_min`, or `null`
  without a slab;
- `enclosed_mass`: every particle with R < `r_hi` (inside the slab, if any);
- `z_range` (`null` without a slab), `outside_z_range` (`count`, `mass`:
  particles outside the slab, in no bin);
- `axis`: `vector`, `from` (`given`, the angular momentum of the central
  particles, or the table's z) and `through` (the centre);
- `complete` is conservative: the farthest corner of the annulus's cylinder
  (R = `r_hi`, height `max(|z_min|, |z_max|)`) must be inside the region the
  selection samples fully, and a cylinder without a slab is complete only
  when nothing bounds the selection.

With `geometry: "axial"` the bins are `z_lo`, `z_hi`, `z_mid`, `z_mean`
(mass-weighted) and `z_min`, `z_max`, with `count`, `mass`, `columns`,
`axis` as above, and:
- `linear_density`: slab mass over `z_hi − z_lo`;
- `density`: slab mass over π `r_max`² (`z_hi − z_lo`), or `null` without
  `r_max` (`r_limit` echoes it);
- `enclosed_mass`: every particle below `z_hi` (within R < `r_max` when given), those below `z_min` included;
- `below_z_min`, `above_z_max` (`count`, `mass`) and `outside_r_limit`
  (particles with R ≥ `r_max`, in no bin);
- `complete`: as for the cylinder, with the slab's largest |z| and `r_max`.

In both, the closure is: every usable particle is below, in a bin, above, or
outside the slab or cylinder. `velocity` holds the cylindrical components
about the axis instead of the spherical ones: `mean_cylindrical_radial`,
`mean_azimuthal`, `mean_vertical`, `sigma_R`, `sigma_phi`, `sigma_z`,
`sigma_1d` = sqrt((σ_R² + σ_φ² + σ_z²)/3) and
`sigma_cartesian_with_streaming`; v_R is 0 on the axis. `units` adds
`height`, `surface_density` and `linear_density`.

`centre`: the mode and the centre. For `shrinking_sphere` it also has
`radius`, `particles_inside`, `steps`, `n_min`, `start`, `initial_radius`,
`shrink_factor`, `selected_particles` and `out_of_core_passes` (the passes
over the table: 2 on a large selection), and, when a sample was used,
`sample_stride` and `refined_from_radius`, or `sample_rejected`.

`units`: the units the table states (a Gadget snapshot's code units: comoving
and /h where the run uses them, velocities as v/√a) for `radius`, `mass`,
`density`, `velocity` and each column. `units.physical` gives the reader's
factor and unit to physical kpc, M☉ and km/s, and M☉/kpc³ for the density.

`provenance`: the dataset, the selection, the position and velocity fields,
the weights, the frame (periods and minimum image), the binning, the
definitions of every quantity, and the snapshot's redshift, time, h and box.

### `POST /v1/catalogue/totals` and `POST /v1/tasks/catalogue_totals`

Physical totals of the exact selected population (every row the filters
keep), read out of core in one pass, with the progress and cancellation of
the profile task.

```json
{
  "dataset_id": "...",
  "filters": [],
  "velocity_fields": null,
  "mass_field": null,
  "energy_field": null,
  "position_fields": ["x", "y", "z"]
}
```

`velocity_fields` (`null`: `vx, vy, vz` when present, `[]`: none),
`mass_field` (`null`: `mass` when present, `""`: none) and `energy_field`
(`null`: `u`, the specific internal energy, when present, `""`: none).
`position_fields` only supplies a column to count rows with when none of the
others is read. A field the request names that the table lacks is refused.

`totals`:
- `count`, and `rows`: `selected`, `with_mass` (finite, non-negative mass),
  `with_velocity` (those that also have finite velocities) and
  `with_energy` (finite internal energy ≥ 0). `mass_with_velocity` is the
  mass of the `with_velocity` rows, which the centre-of-mass velocity is
  relative to;
- `quantities.<name>`: `mass`, `centre_of_mass_velocity`, `momentum` (vector),
  `momentum_magnitude`, `kinetic_energy` (0.5 Σ m |v|², in the frame of the
  stored velocities), `kinetic_energy_com_frame` (0.5 Σ m |v − v_com|²),
  `velocity_dispersion_1d` (sqrt of 2 × that over 3M) and `thermal_energy`
  (Σ m u). Each has `value` (physical), `unit` (Msun, km/s, Msun km/s or
  erg), `stored` (`value` and `unit` in the table's own units) and `reason`.

A `value` is `null` when a field it needs has no declared physical factor,
or one in another unit, or when the factors of the three velocity fields
differ (compared relatively, with no absolute tolerance, so small units such
as 1e-9, 2e-9 and 3e-9 are different; the reason lists the factors and no
single conversion is applied). `reason` then says what is missing and
`stored` is kept.

Three cases are kept apart. An empty selection (`count` 0) has a total mass
and thermal energy of 0 and no velocity totals. A non-empty selection in
which no row could be measured has no value at all (`value` and `stored`
`null`, with the reason): no finite non-negative mass for any mass-weighted
total, no finite velocities for the velocity totals, no finite internal
energy >= 0 for `thermal_energy`. A measured zero (valid rows whose energy or
mass is 0) is a value of 0, with no reason; the centre-of-mass velocity and
dispersion are `null` when the measured rows have zero total mass. The panel
and the CSV export show `null` as an empty value with the reason in the note
column. When the
field itself is missing (no velocities, no mass, no `u`, as for dark matter),
`stored` is `null` too. Velocities are the peculiar velocities the reader
converts to km/s (a cosmological snapshot stores v/√a), so the energies are
those of the peculiar motion in the simulation frame. The centre-of-mass
frame energy is accumulated from per-chunk second moments merged pairwise
(Chan et al. 1983), not as Σ m v² − M v_com², so a large bulk velocity does
not cancel it.

`provenance` has the dataset, the selection, the fields used, the
definitions and the snapshot's redshift, time, h and box.

### `POST /v1/catalogue/phase_diagram` and `POST /v1/tasks/catalogue_phase_diagram`

2-D histogram of two columns of the selected rows, weighted or not; the task
route as above.

```json
{
  "dataset_id": "...",
  "filters": [],
  "x": { "field": "rho", "scale": "log", "bins": 64, "min": null, "max": null },
  "y": { "field": "temperature", "scale": "log", "bins": 64 },
  "weight_field": "mass",
  "centre": null,
  "position_fields": ["x", "y", "z"], "velocity_fields": null, "mass_field": null,
  "period": null,
  "contour_fractions": [0.5, 0.9, 0.99],
  "export_formats": [], "export_basename": ""
}
```

The simulation group's diagram of a Gadget snapshot (issue #707) is
`x = {"field": "rho", "scale": "log", "bins": 500}`, `y = {"field":
"temperature_block", "scale": "log", "bins": 500}` and `weight_field: ""`: the
`RHO` block in code units against the stored `TEMP` block (declared in K), a count
per particle, over the data range. The bins of a logarithmic axis are equal in
log10, so the counts equal numpy's `hist2d(log10(rho), log10(temp), bins=500)` of the
float64 logarithms bin by bin (checked on a zoom-in production snapshot: none of the
250,000 bins differs); the group's script takes the logarithm in float32, which
moves a few particles in 10^5 across a bin edge and is not reproduced.

A Gadget gas type opened with `POST /v1/catalogue/open` is read out of core by
this route: no 3-D load or render session is needed, and a Remote backend
answers it the same way. Its derived `n_h` (cm⁻³, physical) and `overdensity`
columns are valid axes (`overdensity` only when the snapshot states Ω_b; the
refusal says so). The phase diagram of all the gas is
`x = n_h` (log), `y = temperature` (log), `weight_field = "mass"`.

An axis `field` is a numeric column, or `radius`, `radial_velocity` or
`mach_radial`, which need a `centre` (as for the profile). With a `centre`, these names take
the place of table columns with the same name. Without one, a table column
with that name is used.

`min`/`max` give both ends of an axis range, or neither. Without them the
range is the extent of the selection's placeable values.

Bins are [lo, hi), except the last, which holds its upper edge.

`diagram` has:
- `x_edges`, `y_edges`;
- `counts` and `weights`, indexed [x][y];
- `selected_rows` and `selected_weight`, `binned_*`, `outside_*` (outside a
  given range) and `dropped_*` (non-finite values, or values ≤ 0 on a log
  axis);
- `invalid_weight_rows`: rows whose weight is not finite and ≥ 0. They carry
  no weight;
- `contours`: for each of `contour_fractions` (fractions of the binned weight,
  `[]` for none), `{fraction, level, bins, enclosed_weight, enclosed_fraction}`:
  the smallest set of bins holding that fraction, and `level` the weight of its
  faintest bin, in the unit of `weights`. Contouring `weights` at `level`
  encloses it; ties are taken together, so `enclosed_fraction` ≥ `fraction`.

The totals close: `binned + outside + dropped` equals the selected weight,
and `binned + outside + dropped + invalid_weight` equals the selected rows.

`units` gives `x`, `y`, `weight` (the stored unit), `physical` (per column) and
`weight_physical` (`{factor, unit}` to physical, e.g. M☉; null without a mass
weight). `centre` and `provenance` are as for the profile; for `n_h` and
`overdensity`, `provenance.conversions` has `hubble_param`, `scale_factor`,
`redshift`, `hydrogen_mass_fraction` and `omega_baryon`, and
`provenance.derived_columns` the formulas.

`export_formats` (`"fits"`, `"csv"`) writes the histogram into the Workspace
Exports in the same pass; `exports` lists `{format, workspace_filename, size}`
and each file downloads with `GET /v1/exports/download?filename=…`
(`text/csv` for CSV). `export_basename` is the file name stem (default
`<snapshot>_phase_<x>_<y>`; a numeric suffix is added on collision). A failed
export removes the files already written and fails the request.

- FITS: the primary image is the weight per bin (NAXIS1 = x, NAXIS2 = y) with
  BUNIT (`Msun` for a mass weight, `count` without weight, else the stored unit
  with no WGTFAC). Each axis has CRPIX 0.5 at the first edge,
  CRVAL, CDELT; on a log axis these are in log10 of the variable
  (`AXTYPn` = `log`). CTYPEn is `LINEAR` on both axes, as FITS wants (eight
  characters at most); the quantity is `CNAMEn` (`log10(<field>)` on a log
  axis) and, on a linear axis whose unit astropy can parse, the unit is
  `CUNITn`. Files written before this (CTYPEn = `LOG10_<FIELD>`) still open.
  `AXFLDn`, `AXUNTn`, `AXLOn`,
  `AXHIn` and `AXBINn` give the column, its unit, the first and last edge in the
  variable itself and the bin count. Provenance cards: `SNAPPATH`, `REDSHIFT`,
  `SNAPTIME`, `SCALEF` (a), `HUBBLE` (h), `OMEGAB`, `XH`, `WGTFLD`, `WGTFAC`,
  and HISTORY lines (weights, selection, derived-column formulas, binning).
  Extensions: `COUNTS` (rows per bin), `XEDGES` and `YEDGES` (exact `LO`, `HI`
  per bin) and `LEVELS` (`FRACTION`, `LEVEL` in BUNIT, `BINS`).
- CSV: `#` lines (provenance, `x_edges:` and `y_edges:` with all digits,
  contour levels), then `x_index,y_index,x_lo,x_hi,y_lo,y_hi,count,weight` for
  each non-empty bin; weight is in the unit of the `# weight:` line.

### `POST /v1/catalogue/star_formation` and `POST /v1/tasks/star_formation`

Star formation of one object (a SubFind or FoF group, or a point) within an
aperture: the instantaneous rate from the gas and the star formation history
from the stars. The task route takes the same body, is polled and cancelled
like the profile task (progress over the passes, a stop between two chunks,
exports already written are removed on a cancel) and reads out of core, so a
28-million-star snapshot is one pass.

```json
{
  "gas_dataset_id": "...", "star_dataset_id": "...",
  "centre": { "mode": "target", "target_dataset_id": "...", "target_row": 0 },
  "aperture": 50.0, "radius_unit": "kpc", "radius_reference": null,
  "bin_width_myr": 100.0, "mass_field": null,
  "position_fields": ["x", "y", "z"], "period": null,
  "export_formats": ["fits", "csv"], "export_basename": ""
}
```

- `gas_dataset_id` (type 0, with the `sfr` block) gives `sfr`;
  `star_dataset_id` (type 4, with `age`) gives `history`. One of them is
  enough. Both are open particle tables of the same snapshot.
- `centre.mode` is `point` or `target`; no centre is searched, the aperture
  belongs to an object already found. `aperture` and `radius_unit` are as
  `radius_unit` of the profile (`table`, `kpc`, `r200`, `r500`).
- The aperture holds the particles whose minimum-image distance from the centre
  is at most the radius.
- `sfr`: `sfr_msun_yr`, the sum of the gas `sfr` column in the aperture, in
  Msun/yr (the SFR block of Gadget-3, Gadget-4 and Arepo is in Msun/yr whatever
  the code units, and the reader declares it so); `gas_rows`,
  `star_forming_rows` (sfr > 0), `invalid_sfr_rows`, `gas_mass_msun`,
  `star_forming_gas_mass_msun`. An aperture with no gas gives 0.
- `history`: mass formed per bin of **lookback time** from the snapshot,
  t(a_snap) − t(a_form), where a_form is the star's `age` (the formation scale
  factor of a comoving run; a run that is not comoving is refused). Bins are
  `bin_width_myr` wide from 0 to the age of the universe at the snapshot, the
  last one shorter when the width does not divide it; at most 20 000 bins.
  Per bin, in `lookback_edges_myr`, `cosmic_edges_myr` (cosmic time, Big Bang
  = 0), `width_myr`, `mass_msun` (formed), `sfr_msun_yr` (formed mass over the
  bin's own width), `count` and `cumulative_mass_msun` (formed from the Big
  Bang to the end of the bin). Closure: Σ `sfr_msun_yr` × width × 10⁶ =
  `binned_mass_msun`, and `binned_rows` + `invalid_age_rows` +
  `invalid_mass_rows` = `selected_rows`, the stars in the aperture. A formation
  scale factor that is not finite, not positive or later than the snapshot's is
  an invalid age and counted apart.
- `mass_field`: `null` sums `initial_mass` when the stars have it (the mass
  formed: no correction for the loss to winds and supernovae is needed), else
  `mass` (the current mass: the formed mass is underestimated, and
  `history.mass_definition` says so). A column can be named.
- `cosmology`: the snapshot's own Omega_0, Omega_Lambda and h with
  Ω_k = 1 − Ω_0 − Ω_Λ, `hubble_time_myr` and the model: cosmic time
  t(a) = (1/H0) ∫₀ᵃ da′ / (a′ E(a′)), E² = Ω₀ a⁻³ + Ω_k a⁻² + Ω_Λ, without
  radiation (the same as astropy's `LambdaCDM` with no CMB temperature). It
  agrees with a 10⁻¹³ quadrature of that integral to 10⁻¹⁰ and with astropy to
  its own 10⁻⁷.
- `centre`, `aperture` (`radius`, `unit`, `radius_table`, `radius_kpc` when the
  reader declares kpc, `note`), `units` and `provenance` (dataset paths, the
  snapshot's header, the definition of each part) complete the response.
- Exports: FITS (extension `SFH`, columns `LOOKBACK_LO/HI`, `COSMIC_LO/HI`
  in Myr, `MASS_FORMED`, `SFR`, `COUNT`, `CUMULATIVE_MASS`; header cards
  `SNAPPATH`, `CENX/Y/Z`, `APERTURE`, `APERKPC`, `MASSFLD`, `REDSHIFT`,
  `SCALEF`, `HUBBLE`, `OMEGA0`, `OMEGAL`, `NSEL`, `NBINNED`, `NBADAGE`,
  `NBADMASS`, `BINWIDTH`, `TSNAP`, and HISTORY lines with the definitions) and
  CSV (the same columns after `#` lines with the provenance and the units).
  Download with `GET /v1/exports/download`.

Several objects, or two snapshots, are several requests; the response of each
carries everything needed to overlay them.

### `POST /v1/catalogue/object_properties` and `POST /v1/tasks/object_properties`

Stellar, gas and black-hole mass, instantaneous SFR and particle counts of
every group or subhalo of a SubFind/FoF catalogue, from the catalogue and its
snapshot (the stellar mass – black-hole mass relation). The task route takes
the same body and is polled and cancelled like the others (progress shared over
the passes by the rows they read, a stop between two chunks, exports already
written removed on a cancel); a refused request still creates the task and its
result says why (`valid: false`). It reads out of core.

```json
{
  "catalogue_dataset_id": "...",
  "star_dataset_id": "...", "gas_dataset_id": "...", "bh_dataset_id": "...",
  "membership": "aperture",
  "aperture": 30.0, "aperture_unit": "kpc", "half_mass_search_kpc": 100.0,
  "centre": "catalogue", "centre_search_kpc": null,
  "bh_rule": null, "star_mass_field": null, "bh_mass_field": null,
  "centrals_only": false, "most_massive": null,
  "min_stellar_mass_msun": 0.0, "min_star_particles": 0,
  "definition": null, "bh_search_half_mass_factor": null, "bh_association": "subhalo_to_bh",
  "central_star_aperture": null, "central_star_aperture_unit": "table",
  "uncontaminated_only": false, "min_group_mass_msun": 0.0,
  "position_fields": ["x", "y", "z"], "period": null,
  "export_formats": ["fits", "csv"], "export_basename": ""
}
```

- `catalogue_dataset_id`: an open FoF-groups (type 0) or subhalos (type 1)
  table of a SubFind catalogue (`...::gadget-type=0|1`). `star_dataset_id`
  (type 4), `gas_dataset_id` (type 0, with `sfr`) and `bh_dataset_id` (type 5)
  are the whole open types of the snapshot the catalogue was made from: the same
  files and header, and (for `aperture`) the same output time; a loaded sample
  is refused. `catalogue` membership needs none of them.
- `membership`:
  - `catalogue`: the catalogue's own columns, `{group|subhalo}masstype_4`
    and `_0`, `...bhmass`, `...sfr`, `...lentype_k`, declared by the reader
    (mass in Msun with h removed, SFR in Msun/yr). The black hole is the
    catalogue's sum, so `bh_rule` must be `sum` or absent (unless
    `bh_search_half_mass_factor` takes the black holes from the snapshot, below); `centre` must be
    `catalogue`. A Gadget-3 SubFind file has the stars' mass as `stellar_mass_4`
    (SMST[4]) in place of `{group|subhalo}masstype_4`; either is taken. A missing column is left out and named in `warnings`.
  - `members`: the particles of the object's runs of rows
    (`...OffsetType`, `...LenType`, `snapshot_crop.subfind_run_table`). Only a
    Gadget-4 HDF5 catalogue of the snapshot's own output qualifies; a legacy
    `group_tab` (its offsets index a separate ID list), a lightcone or another
    time are refused with that reason. The snapshot must be sorted by group:
    the stars of up to 24 objects are summed over their runs and compared with
    the catalogue's stellar mass; more than 1 % apart refuses
    (`provenance.order_check` says what was verified).
  - `aperture`: the particles with a minimum-image distance from the centre
    of at most the radius. `aperture_unit` `kpc` is physical kpc (the reader's
    factor, x a/h for a comoving run); `half_mass_radius` makes `aperture`
    a multiple of the object's stellar half-mass radius, the radius that holds
    half the star mass within `half_mass_search_kpc` of the centre (200 log
    bins, interpolated, within 1 % of the exact value; at most 250 000 objects).
    All objects are answered together: objects are put on cell grids (one per
    factor 2 of radius, periodic when the box is), each chunk of particles is
    sorted by cell once and a parallel kernel (under `numba_parallel.LOCK`)
    visits 27 cells per object. An aperture over a third of the box is refused.
- `centre`: `catalogue` (SubFind's `GroupPos`/`SubhaloPos`, the potential
  minimum; for a legacy FoF catalogue its centre of mass, which for a cluster can
  be hundreds of kpc from its galaxy); `potential_minimum` (the star with the
  lowest `potential` within `centre_search_kpc`, one pass; needs the POT block);
  `stellar_centre` (shrinking spheres on the stars, each half the last, down to
  10 kpc, an object with fewer than 20 stars in a sphere stops; one pass per
  sphere; a disturbed cluster can draw it onto a substructure). `centre_search_kpc`
  `null`: each object's R_200c from its catalogue mass and the snapshot's cosmology.
  The refined centre replaces `x`, `y`, `z` and is used by the aperture and
  the black-hole distances; `centre_shift_kpc` is how far it moved.
- `bh_rule` (default `most_massive`; `sum` for `catalogue`): `most_massive`
  (ties: the closest to the centre), `closest`, `lowest_potential` (the
  black holes' `potential` column), `sum`. `bh_mass_field` null: `bh_mass`
  (the subgrid BHMA) when stored, else `mass`, and `definitions.black_hole` says
  which. `star_mass_field` null: the stars' current `mass`.
- `aperture_unit` `table` takes `aperture` in the table's own length unit
  (comoving kpc/h for a cosmological Gadget snapshot) as the simulation group
  states its apertures; `aperture_kpc` still answers in physical kpc.
- The simulation group's definitions (issue #707), which complete the
  `catalogue` membership with the snapshot's particles. All three need a SubFind
  subhalo catalogue of a Gadget-3 run (a format-2 `sub_NNN`: `SMST`, `RHMS`,
  `SOFF`, `SLEN`, and the ID list `PID`, which the reader exposes as the type-2
  component's `pid` column) and `bh_dataset_id`; `centre` stays `catalogue`.
  - `bh_search_half_mass_factor` (> 0): the snapshot's black holes are searched
    within this multiple of each object's catalogue half-mass radius (`RHMS`),
    with `bh_rule` (`most_massive`, `closest`, `lowest_potential`, `sum`; default
    `most_massive`) and the periodic minimum image; the stellar mass stays the
    catalogue's (`SMST[4]`, `stellar_mass_4`). The black hole's distance is
    answered in physical kpc (`bh_distance_kpc`) and in table units
    (`bh_distance_table`).
  - `bh_association` `bh_to_subhalo`: every black hole of the snapshot takes its
    nearest subhalo among the selected ones (a k-d tree, periodic) and is kept
    when closer than `bh_search_half_mass_factor` × that subhalo's `RHMS`. One row
    per black hole kept: `index` is the subhalo's, an object with several black
    holes repeats and one with none is absent. At most 50 million black holes.
  - `central_star_aperture` (> 0, in `central_star_aperture_unit` `table` or
    `kpc`): the stellar mass of each central subhalo is the sum of the `mass` of
    the stars of its own ID list (`PID` rows `SOFF` .. `SOFF + SLEN`) within that
    radius of its centre; other subhalos keep the catalogue's. Needs
    `star_dataset_id`. One pass over the stars keeps the candidates in the cells
    round a central (at most 60 million, else refused), each central's ID list is
    streamed once against them (4 million IDs a time), and the owner's own
    distance is tested exactly; an ID belongs to one subhalo, so nothing counts
    twice. IDs are compared as 64-bit integers, bit for bit (a LONGIDS run's IDs above
    2^53 stay distinct; a repeated star ID counts on every copy).
    `star_mass_from_ids` is 1 for those rows.
  - `uncontaminated_only` (the group's `NCON` is 0) and `min_group_mass_msun`
    (the group's `MTOT` in M☉, h removed, strictly above): cut the objects by their
    group; a subhalo's group is its `group_number`.
  - `definition`: a name that sets the fields above for the group's scripts when
    the request leaves them out (a field the request states always wins):
    `nearest_bh` = `bh_rule` `closest` with factor 2 (their `Association = 0`);
    `nearest_subhalo` = the same with `bh_association` `bh_to_subhalo` (their
    `Association = 1`); `central_aperture` = `most_massive`, factor 1,
    `central_star_aperture` 36 `table`, `uncontaminated_only` (their analysis
    script; give `min_group_mass_msun` for its threshold, M☉ with h removed).
    `definitions.named_definition` echoes the fields applied. The comparison with
    a plain-numpy rewrite of these definitions is
    `backend/tests/test_d10_validation_707.py`.
- `centrals_only` (subhalo catalogues): the central of each group, by
  `SubhaloRankInGr` or else the first subhalo listed of each group.
  `most_massive`: the N objects of largest catalogue mass, before the minimums.
  `min_stellar_mass_msun` and `min_star_particles` filter the result;
  `definitions.minimums` counts the objects before and after.

The response:

- `rows` and `table`: one list per column, `null` where a value is not known
  (an object with no black hole has no `bh_mass_msun`, not 0). Columns:
  `index` (row in the catalogue, what a client frames), `group`, `central`
  (subhalos), `x`, `y`, `z` (the centre used, table units),
  `catalogue_mass_msun`, `stellar_mass_msun`, `gas_mass_msun`,
  `sfr_msun_yr`, `bh_mass_msun`, `bh_total_mass_msun` (the sum of every black
  hole counted, with a single-hole rule), `bh_id`, `bh_distance_kpc`,
  `bh_distance_table`, `star_mass_from_ids`, `n_star`,
  `n_gas`, `n_bh`, `aperture_kpc`, `half_mass_radius_kpc`, `centre_shift_kpc`
  (those the request could compute). Masses are in Msun and lengths in
  physical kpc, h removed. `bh_id` travels in the table as a float64, exact up to 2^53
  (ids above that, as some runs encode in their high bits, are rounded).
- `units` and `descriptions` per column; `catalogue` (`kind`, `objects`,
  `selected`, `listed`); `definitions` (what each column is, the centre, the
  aperture, which objects, the minimums); `cosmology` (redshift, scale factor,
  h, Omega_0, Omega_Lambda, box); `provenance` (dataset paths, the centre, the
  order check, the units); `warnings`; `timing_s`; `exports`.
- Exports: FITS (extension `OBJECTS`, one column per table column with its
  unit; cards `SNAPPATH`, `KIND`, `MEMBERS`, `NOBJ`, `REDSHIFT`, `SCALEF`,
  `HUBBLE`, `OMEGA0`, `OMEGAL`, and HISTORY lines with the definitions) and CSV
  (`#` lines with the same, then a header row; empty where unknown).

Measured on a zoom-in production snapshot (over 10^8 particles, tens of
thousands of FoF groups, 8 cores): `catalogue` 0.2 s; an aperture of 30 kpc
about the catalogue's centres for every group 12.5 s; about the stars'
potential minimum 24 s; 100 groups 15 s.

### `POST /v1/catalogue/box_population` and `POST /v1/tasks/box_population`

The inputs of the galaxy stellar mass function and the black-hole luminosity
function of a box (issue #602): the comoving volume of the snapshot's box, the
evidence that it is a zoom-in, and the accretion rate of every black hole. The
binning, the luminosity and the errors are the client's
(`src/app/MassFunctions.h`): the rates travel unbinned so that the efficiency,
the bin width and the volume can change without reading the snapshot again. The
task route takes the same body and is polled and cancelled like the others
(progress over the black-hole table, a stop between two chunks); a refused
request still creates the task and its result says why (`valid: false`).

```json
{ "dataset_id": "...", "bh_dataset_id": "...", "mdot_field": "bh_mdot",
  "max_rates": 5000000 }
```

- `dataset_id`: any open particle table of the snapshot (its header gives the
  box). `bh_dataset_id` (type 5, the whole type, of the same snapshot) is left
  out for the volume alone; `mdot_field` is its accretion-rate column (the
  `BHMD` block, `bh_mdot`).
- `volume`: `volume_mpc3` and `volume_mpc_h3` (comoving), `edge_mpc`,
  `edge_mpc_h`, `hubble_param`, `redshift`, `cosmological`. The box is
  `box_size` in the snapshot's length unit, comoving, cubed; Mpc divides by the
  header's h when the lengths are stored in kpc/h, and `volume_mpc_h3` is
  `volume_mpc3` times h cubed. `zoom_suspected` is true, with
  `low_resolution_particles` (the counts), when the snapshot has particles of
  type 2 or 3, the low-resolution dark matter of a zoom-in (a tracer type 3 in
  a full box looks the same, and `notes` says so). A zoom-in's box volume is not
  the volume its galaxies are counted in.
- `black_holes`: `n_total`, `n_accreting`, `n_not_accreting`, `n_not_finite`,
  `rates_msun_yr` (the accreting ones, Msun/yr: positive and finite) and the
  column's `definition`. More than `max_rates` accreting black holes are refused.
- The reader declares `bh_mdot` (and the legacy catalogue's `groupbhmdot`) in
  Msun/yr: the code mass per code time, `UnitMass / (UnitLength / UnitVelocity)`
  with the year of Gadget's `SEC_PER_YEAR`, the h of mass and time cancelling
  (10.2273 Msun/yr per code unit for the Gadget defaults). The value is taken as
  the accretion rate the code writes; it is not checked against a growth rate.

Measured on a zoom-in production snapshot (a few thousand black holes, almost
all accreting, types 2 and 3 present): under a second.

---

### `POST /v1/tasks/bh_history`, `POST /v1/simulations/bh_history/list`, `/series` and `/discard`

Black-hole histories from the `blackhole_details` logs of a Gadget run
(issue #708; the user's view is in [Gadget snapshots](../../user/reference/gadget-snapshots.md)).
The reader, the index, the units and the merger inference are in
`backend/app/bh_details.py`.

Every request names the logs and, for physical units, a snapshot of the run:

```json
{
  "source": "/run/blackhole_details",
  "snapshot": "/run/output/snapdir_147/snap_147.0",
  "omega0": null, "omega_lambda": null, "hubble": null, "comoving": null,
  "max_separation": 50.0, "mass_tolerance": 0.2
}
```

`source` is a folder of task files or one file, inside the data roots; empty,
it is the `blackhole_details` folder found beside the snapshot, in the folder
that holds it or the one above (the answer carries the `source` it used).
`snapshot` gives h, Ω₀ and Ω_Λ and the code units (its header and parameter
file); `omega0`, `omega_lambda` and `hubble` replace or stand in for them.
Without a Hubble parameter masses and lengths stay in M☉/h and kpc/h, and
there is no cosmic time. `comoving` null: the snapshot's, else "the time of the
logs is a scale factor if none is above 1" (said in `units.notes`).

**`POST /v1/tasks/bh_history`** (the only route that reads the logs) also takes
`sort` (`final_mass`, `max_mass`, `id`, `entries`, `first_time`, `last_time`),
`descending`, `offset`, `limit` (at most 100000), `min_entries` and `workers`.
It indexes the logs and answers, as the task result, with what `/list` answers.
A `source` that is one task file of a folder of several is the folder's index
(the history of a black hole is spread over all of them); `source` in the
answer names the folder. A lone file stays its own source.
Progress is over the bytes read (the first 90 % of the bar; the rest is the
listing and the merger matching, with their own notes); a cancel keeps the
earlier index. A second call reads only the files that changed, from the end of
their last complete line; when nothing changed it reads no log and answers
"The index of N files is up to date" at once: the task files are listed once
and stat-ed sixteen at a time (a file is opened only when its size or time
changed), and the listing is read from a summary saved with the index
(`summary.<generation>.npy`: one row per black hole with where its segments are;
`summary.<generation>.json`: the mergers and seed matches of the default
settings), so its cost is a few megabytes whatever the size of the logs. The
segment, event and shard tables are not read for it. An index made before the
summary existed gets it on its first listing (once, the slow way) and keeps it
until the logs change; mergers with other `max_separation`/`mass_tolerance`
are worked out from the tables on demand. `/series` reads the segments of the
black holes asked for from the group files (below): one slice of one file per
black hole, whatever the number of shards its rows were spread over.

The rows of a black hole are written twice, because a history that has to open a
file per shard (up to a thousand on a full run) is limited by the file system's
latency, not by the bytes: once in the shards, in the order the logs are read, and
once in `grouped/g<generation>-<n>.npy`, each black hole's rows together in time
order with repeated steps already dropped, with `groups.<generation>.npy` (id, file,
offset, count, repeated steps dropped) saying where. A build ends with that pass: buckets
of up to two million rows (one black hole alone when it has more) are gathered by the
reading processes, each holding one bucket and, in threads, reading eight shards at a
time. When logs are appended only the black holes that changed (new rows, or rows of a
file that was rewritten or removed) are grouped again, into new files; the others keep
their place. When most are dirty, or under half of the rows in the group files are still
in use, everything is grouped again, and a file no black hole refers to is deleted. The
index format is version 4: an index of an earlier version is rebuilt from the logs.

**`POST /v1/simulations/bh_history/list`** answers from the index
(`needs_index: true` when there is none): `black_holes`, `rows` (per black hole:
`id`, `entries`, `first_time`/`last_time`, `first_redshift`/`last_redshift`,
`first_time_gyr`/`last_time_gyr`, `initial_mass`, `final_mass`, `max_mass`,
`last_position`, `seed` (the `BHSEED` line matched by time and position, with
the distance), `absorbed_by`, `absorbed_count`), `mergers`, `time_range`,
`totals` (files, `growth_rows`, `growth_lines_unparsed`, `swallow_refused`,
`swallow_completed`, `seeds`, bytes, seconds the index took), `stale` (the
files changed since) and `units`.

**`POST /v1/simulations/bh_history/series`** takes `ids` (1-64, each an unsigned 64-bit integer, else 422), `columns` and
`max_points` (default 20000; a longer history is cut into that many bins of equal
step count, the last mass of each and the mean rate weighted by the step) and
answers, per black hole, `columns` (lists, `null` where a value is not finite),
`entries`, `points`, `rows_per_point`, `repeated_rows_dropped` (a restarted run
logs a step twice: only a row identical in every column is dropped, since the logs print
the time with six digits and short steps can share time, mass and rate; rows of one
printed time are ordered by `mbh`, then `Mnow`, so the mass never decreases within it;
the listing's final mass, last time and positions use the same order and ignore a repeated row;
every column is kept in double precision) and the `mergers` it took part in; ids not in the logs are
in `missing`. Columns: `time` (scale factor of a comoving run), `redshift`,
`time_gyr` (cosmic time, a cosmology needed), `mass` (the `mbh` of the step, in
the unit of `units.mass_unit`), `eddington` (`mdot / mdot_edd`), `mdot_edd_msun_yr`,
and the raw columns of the reference code in its order: `x y z time mbh rho
cold_mdot cold_rho cold_csnd cold_bhvel hot_mdot hot_rho hot_csnd hot_bhvel
mdot_edd eps_feed eps_tot dt mdot mnow`. Masses are converted by the unit factor
(`mbh`, `mnow`, `mass`), rates to M☉/yr (`mdot`, `mdot_edd`, `cold_mdot`,
`hot_mdot`), positions to the length unit; the rest are as logged.

**`POST /v1/simulations/bh_history/discard`** deletes the index of a source.

The `BHGROWTH` line layout is the one of OpenGadget3's log; a line that has the
tag and another layout is counted in `growth_lines_unparsed`, not guessed.
`DYNFRIC` and `VERBOSE_DYNFRIC` lines are not read. `BHSEED` lines (no ID) are
joined to a black hole by time and position. A `SWALLOW` line that does not say
"but" is read as a completed merger when it has `time=`, `id=` and a second ID
after a verb (`swallow`, `merg`, `absorb`); that layout is assumed, not
seen in a log, and the refusals are only counted.

**The index.** One `.npy` shard per part of a task file (rows sorted by ID and
time; at most 2 million rows, about 110 bytes each, in memory per worker) and a
table of segments (one ID in one shard: where its rows are, its first and last
time, mass and position), the mass jumps that accretion does not explain, the
seeds and the completed swallows. A black hole's history is a binary search in
the table and a slice of a few memory-mapped shards. It is under
`VISIVO_BH_CACHE_DIR` (default: a hidden `.bh_histories` folder of the Workspace
Exports: `VISIVO_EXPORTS_DIR`, which the SLURM launcher sets to
`<workspace>/exports`, else `~/.visivo/exports`), one folder per source, and costs about a fifth of the size of the
`BHGROWTH` text it was made from. Nothing is ever written next to the logs: they may be on a read-only mount
of another group's area (the cluster case), and the index is keyed by the logs' path with
each file's size, head and modification time recorded in its manifest. Files are read in 8 MiB blocks, in parallel
over byte ranges of 256 MiB at line boundaries, by `VISIVO_BH_WORKERS`
processes (default: the CPUs the job may use, at most 32, and at most what the
available memory holds at 0.5 GB per process). A file whose first
bytes changed or that got shorter is read again from its start; one that only
grew, from its last complete line. `python -m app.bh_details <folder>`
(from `backend/`) builds the index and prints the throughput and the index
folder it used (`--workers`). The command line and the backend resolve that
folder alike (`cache_root`), without importing the backend's settings (which
would make a token): `--cache DIR` or `VISIVO_BH_CACHE_DIR` name it; `--workspace
DIR`, or the launcher's `VISIVO_WORKSPACE` when `VISIVO_EXPORTS_DIR` is not set
(a login node), means `DIR/exports/.bh_histories`, the folder of the backend the
launcher starts with that workspace. An index is keyed by the source's resolved
path: the logs must be at the same path on the node that builds it and in the
backend's container. The list route's `dataset: "bh_details"` entry in
`/v1/files/list` lets a client open the folder like a file (see Files).

**Merger inference.** An ID is *stopped* when its last row is more than three of
its own steps before the end of the logs. It is matched to a mass jump (the mass
of a step above the previous step's `Mnow`, at least 0.1 per cent of it) of
another black hole whose step contains the time it stopped (three of its steps
either side), within `mass_tolerance` of its last `Mnow` and `max_separation`
(code length units) of its last position. Best match first (mass, then
distance); a jump and an ID are used once. Without a periodic wrap: a zoom-in
run is meant. The result says `inferred from a mass jump` in `source`.
For each candidate the search takes the narrower of two sets of jumps: those
whose step ends near where it stopped, or those of about its mass (both sorted
once, contiguous in memory); the test applied to them is the same, so the
answer does not depend on which. A fine time step puts millions of jumps near
a stopped black hole while the jumps of about its mass are few. Measured on a
synthetic run of 17,000 black holes: the list took 37.8 s before and takes 0.4 s
now; the time on a full run is still to be measured on the cluster.

A folder is recognised as a run's logs (`folder_kind`, `classify`: the same
rule) when its name starts with `blackhole` or `bh` and one of its first
`SNIFF_FILES` (8) task files, in directory order, starts with a log line in its
first 64 KB (an early task that held no black hole writes an empty file); the
directory scan stops after `SCAN_ENTRIES` entries. A file maps to its folder
(`canonical_source`) only when it is itself a log and the folder holds at least
two files of the same numbered name (`blackhole_details_0`, `_1`, ...); a lone
log, or one beside `bh_table.csv`, is its own source. The answer is kept per
(file, folder modification time).

### `POST /v1/simulations/run_log/read`

The plain-text run logs of a Gadget run (`sfr.txt`, `blackholes.txt`, any
whitespace-separated file with an optional `#` header; issue #595, the user's
view is in [Gadget snapshots](../../user/reference/gadget-snapshots.md#run-logs-star-formation-and-black-holes)).
Stateless: nothing is kept between calls.

Request: `path` (on the backend's machine, confined to the data roots),
`offset` (bytes already read, 0 for the start), `fingerprint` (the last
answer's), `columns` (a list of `{name, kind, unit}` the user gave: `kind` is
`time`, `mass`, `rate`, `msun_yr`, `count` or `value`; used only when its
length is the file's column count), `parameter_file` (default: the
`parameters-usedvalues` beside the log or a folder up), `time_kind` (`auto`,
`scale_factor`, `code_time`, `none`), `omega0`, `omega_lambda`, `hubble`
(typed, override the parameter file), `physical` (M☉ and M☉/yr, default true)
and `max_rows` (default 100000).

Answer: `rows` (lists per column name, `null` where a value is not finite; the
lines after `offset`, all of them after a `reset`), `columns` (`name`, `kind`,
`label`, `unit`, `derived`: `redshift` and `time_gyr` are derived from the time
column, the first with a scale factor, the second when the cosmology is
known), `layout_source` (`given`, `header`, `preset`, `generic`) and `preset`,
`next_offset`, `size`, `mtime`, `fingerprint`, `reset`, `more`, `skipped`,
`waiting_bytes`, `tentative_start` (-1: none), `stride`, `time_kind` (what `auto` decided: send it back so the
next calls agree), `units` (as the black-hole histories' `RunUnits.describe`),
`notes` and `suggested` (plots for a layout the code documents: `title`, `x`,
`y`, `logx`, `logy`).

Following a run: ask again with `next_offset` and `fingerprint` of the last
answer. Only complete lines (ending in a newline) are read; a started line is
counted in `waiting_bytes` and read when it is finished. A last line without a
newline is taken only when it has every column and the file has not changed for
5 s, as a tentative row: `tentative_start` is the byte where it starts, the
`fingerprint` covers only what precedes it, and the caller asks again from
`tentative_start` (replacing that row), so a number the writer finished later
is not skipped as a fragment. A file shorter than `offset`, or whose first bytes (`fingerprint`: up to
4096 bytes hashed, with their count and the file's inode) differ, is read again from the start with
`reset: true`. At most 64 MB are read per call (`more: true`: ask again); more
than `max_rows` new lines are thinned to every k-th and the last (`stride`).

The layouts of the two logs it knows are the documented ones of the codes'
sources (`PRESETS` in `app/run_log.py`): `sfr.txt` is time, stellar mass formed
in the step, SFR of the gas (M☉/yr), SFR of the step (M☉/yr), total stellar
mass; `blackholes.txt` is time, number of black holes, total mass, accretion
rate, dynamical mass, Eddington rate. They have not been checked against a log
of every code version: a file with another column count is read as
`col1, col2, ...` with that said in `notes`, and `columns` names it. Units go
through `bh_details.resolve_units` (its `parameters` argument is the parameter
file), the same conversions the black-hole histories use. The classifier
(`/v1/files/classify`) answers `opener: run_log` for a file named like one of
these logs whose first line is numbers; it never takes a table by content.

## VBT

### `POST /v1/vbt/open`
Open a VBT file.
Returns `dataset_id`, `session_id`, `kind` (`point`|`volume`), `fields[]`, `num_rows`, `scalar_type`, and for a volume `dimensions` (`[nx, ny, nz]`) and `spacing`.
Takes `byte_order` and returns `byte_order`, `byte_order_declared` and
`byte_order_warning` as below.

### VBT byte order

Some converters write a VBT's data in one byte order and its `.head` in the
other (ChaNGa/Tipsy snapshots are big-endian; tables converted from them were
found declaring `little`). Read as declared, every value is absurd. The three
open routes that take a VBT (`/v1/catalogue/open` with `format: "vbt"`,
`/v1/datasets/open` on a VBT volume field, `/v1/vbt/open`) check it before
answering:

- Up to 16 chunks of 128 values per field are read, spread from the first row
  to the last (at most 256 reads and 64 fields in all; a few milliseconds even
  on a 51-million-point table). Tables of fewer than 64 rows are not checked.
- Both byte orders are scored on the same bytes: the share of the non-NaN
  values that are infinite, subnormal, or more than 20 decades from the
  field's median magnitude. No absolute magnitude counts, so cgs values
  (masses of 1e33 g, densities of 1e-24 g/cm³) are as plausible as Mpc
  positions, and a density spanning 30 decades is plausible too. NaN is left
  out (a masked field is full of it; read the other way those NaNs are
  subnormals, which count there). A field that scores 0 both ways (constant,
  all zero) gives no evidence and is left out.
- The two orders are compared with each other: the declared one is flagged
  when its mean score exceeds the other's by at least 0.2 and the other's is
  at most a quarter of it. A table read in the wrong order scores about
  0.45–1.0, one read in the right order 0.

The warning is

```json
{"declared": "little", "suggested": "big", "confidence": "overwhelming",
 "evidence": {"implausible_declared": 0.62, "implausible_suggested": 0.0,
              "sampled_values": 18432, "informative_fields": 7,
              "fields": [{"name": "MASS", "implausible_declared": 0.0,
                          "implausible_suggested": 0.0,
                          "first_declared": "-1.273e+24",
                          "first_suggested": "2.45e-05"}]}}
```

`confidence` is `overwhelming` when at least 40% of the sampled values are
absurd as declared, at most one in a hundred in the other order, over two or
more fields; `strong` otherwise. `fields` lists at most twelve fields. The
warning describes the FILE (its header against its values): it is given
whenever `byte_order` is left out, also when the file is already read in the
other order, so that a client can ask again on a fresh open.

`byte_order` in a request reads the file in that order from then on, for
every reader of that file (catalogue queries, point and ray-traced renders,
volume fields, cube tools, pyramids, moments, previews), in every process of
the backend; the file is never rewritten. Asking for the declared order drops
the choice; leaving `byte_order` out keeps whatever the backend already reads
the file in.

- **Where it is kept.** The byte order is a property of the header and its
  data, so the choice is per backend installation (and per store: backends
  sharing a workspace share it), not per session. It is kept in
  `$VISIVO_VBT_BYTE_ORDERS`, by default `.vbt-byte-orders.json` in the
  workspace (`$VISIVO_EXPORTS_DIR`), which every backend process finds from
  its environment. An entry is keyed by the real path of the `.head` the
  header parser reads (the one beside the path given, so a symlinked data
  file with its own `.head` works) and holds the order, the declared order,
  the size, modification time and inode of the `.head` and its data, when it
  was set and by which session. Correcting the `.head` or rewriting the data
  retires it; a rewrite that keeps size, modification time and inode
  (`touch -r` after an in-place edit) does not. An entry whose files cannot
  be stat'ed for the moment (an offline mount) is kept. Asking for an order
  that cannot be kept (the header or its data cannot be read) is answered
  with `valid: false`.
- **Writing.** Atomically (temporary file, fsync, rename), under an exclusive
  lock: `flock`, `msvcrt.locking` on Windows, a lock directory with a 30 s
  stale timeout where the file system refuses `flock` (Lustre without it,
  some SMB/NFS mounts); failing all of them the write goes ahead unlocked
  and says so in the log. Every change is logged (`[vbt-byte-order]`).
- **Open datasets keep their order.** The store decides how a file is read
  when it is OPENED. An open dataset carries that order in its path
  (`…::vbt-order=big`), so every reader of it, in any process, a task
  running while the choice changes, a cached product, a render session,
  reads that order whatever the store says later, also when another backend
  sharing the store changes it.
- **Datasets and render sessions already open.** When an open changes the
  order, every dataset open on that file in another order, in any session of
  this backend, is closed, and so are this backend's render sessions drawing
  it in the other order (logged): one `dataset_id` never serves two sets of
  values. A request on such a dataset is answered as for any unknown dataset;
  a client finds its render session gone, as after an expiry, and opens
  again. Another backend sharing the store keeps its open datasets in the
  order they were opened in.
- **Caches.** Pyramids and cached products of a file read against its header
  are kept apart from those of the declared order.
- **Provenance.** The dataset's entry in `/v1/reproducibility/provenance`
  records `visivo:byte_order` and `visivo:byte_order_declared`.

### `POST /v1/vbt/subset`
Legacy bulk fetch (no filter, `max_rows` cap).

### `POST /v1/vbt/query`
Same request shape as `/v1/catalogue/query`.
Response: `total_rows`, `returned_rows`, `fields[]`, `columns` (base64-encoded float64 column vectors), `num_rows`.
