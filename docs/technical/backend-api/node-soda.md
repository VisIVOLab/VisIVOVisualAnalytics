# SRC node and SODA

A backend deployed on an SKA Regional Centre (SRC) node exposes two groups of routes for the services around it. The node routes tell a catalogue or a monitoring system whether the node is alive and how much work it can take on. The SODA routes implement the IVOA SODA service on the node, so that a subset or a derived product of a dataset is computed where the data are stored and only the result leaves the node.

## SRC node

The node routes are public by default: a catalogue (such as SKAVA) or a monitoring system can probe the node without holding a user token. They report capacity figures only, never users, datasets or paths. Setting `VISIVO_NODE_STATUS_PUBLIC` to `0`, `false` or `no` makes `GET /v1/node/status` and `GET /v1/metrics` require the `X-Visivo-Token` header (401 without a valid token). `GET /v1/ping` is always open.

### `GET /v1/ping`

Liveness probe for round-trip measurements. Constant and cheap, no authentication.

Response: `{"ok": true}`.

### `GET /v1/node/status`

What the node can take on now: CPU and memory under its limits, tasks, render sessions, available source finders. The same document is what the node pushes to its catalogue.

Figures are read where they hold for this process: in a container, from its cgroup (v2, or the v1 memory controller on older hosts), including the limits of parent groups; inside a SLURM job, also from the memory the scheduler granted (`SLURM_MEM_PER_NODE`, or `SLURM_MEM_PER_CPU` times `SLURM_CPUS_ON_NODE`); elsewhere, from the operating system. A field that cannot be read is `null`.

| Field | Type | Description |
|---|---|---|
| `node_code` | string or null | `VISIVO_NODE_CODE`, or `null` when unset. |
| `version` | string | `VISIVO_VERSION`, or the backend's version (`backend/app/VERSION`, the application's version). |
| `timestamp` | float | Unix time of the snapshot. |
| `cpu.cpus` | float | CPUs granted: the CPUs the process may run on, capped by the cgroup CPU quota (rounded to 2 decimals). |
| `cpu.limited` | bool | `true` when a CPU quota applies or the process may run on fewer CPUs than the host has. |
| `cpu.utilisation_pct` | float or null | Share of the granted CPUs used since the previous status request, in %. `null` on the first request and outside a cgroup. |
| `cpu.pressure_pct` | float or null | Pressure stall information, `some avg10`: share of the last 10 s in which a task waited for CPU, in %. |
| `cpu.load_1m` | float or null | The host's 1-minute load average (meaningful only outside a cgroup). |
| `memory.total_bytes` | int or null | The tightest memory limit (cgroup limits, SLURM grant), or the host's memory without limits. |
| `memory.available_bytes` | int or null | Memory still available under that limit: the limit minus the working set (usage minus reclaimable file cache), never more than the host has available. |
| `memory.pressure_pct` | float or null | Memory pressure stall information, `some avg10`, in %. |
| `disk.workspace_free_bytes` | int or null | Free disk space in the backend's workspace (exports) directory. |
| `workers.total` | int | Compute worker processes. |
| `tasks.running` | int | Background tasks running. |
| `tasks.queued` | int | Background tasks started but waiting to run. |
| `render.active` | int | Active server-side render sessions. |
| `render.capacity` | int | Render session cap. |
| `gpu` | bool or null | `VISIVO_NODE_GPU` as declared by the operator (`1`/`true`/`yes` or `0`/`false`/`no`); `null` when unset. |
| `platform` | string | Machine architecture (for example `x86_64`, `ppc64le`). |
| `capabilities.kinds` | array | Dataset kinds the node handles: `["image", "cube", "dynspec"]`. |
| `capabilities.finders` | array | Source finders available on this node, among `sofia2` and `photutils`. |
| `capabilities.finder_memory` | object | For each available finder, `{"factor": f, "floor_bytes": b}`: the finder needs about `f` times the dataset size plus `b` bytes. |

```json
{
  "node_code": "INAF-CT",
  "version": "1.1.0",
  "timestamp": 1793440000.12,
  "cpu": {"cpus": 16.0, "limited": true, "utilisation_pct": 12.5, "pressure_pct": 0.0, "load_1m": 3.1},
  "memory": {"total_bytes": 68719476736, "available_bytes": 51539607552, "pressure_pct": 0.0},
  "disk": {"workspace_free_bytes": 912345678901},
  "workers": {"total": 4},
  "tasks": {"running": 1, "queued": 0},
  "render": {"active": 0, "capacity": 8},
  "gpu": true,
  "platform": "x86_64",
  "capabilities": {"kinds": ["image", "cube", "dynspec"], "finders": ["sofia2", "photutils"],
                   "finder_memory": {"sofia2": {"factor": 2.3, "floor_bytes": 134217728},
                                     "photutils": {"factor": 8.0, "floor_bytes": 536870912}}}
}
```

Errors: 401 only when `VISIVO_NODE_STATUS_PUBLIC` disables public access and the token is missing or wrong.

### `GET /v1/metrics`

The same status in the Prometheus text exposition format (`text/plain; version=0.0.4`). Every metric is a gauge; a metric whose value is unknown (`null` in the status document) is omitted. Booleans are written as 1 or 0.

| Metric | Status field |
|---|---|
| `visivo_cpus` | `cpu.cpus` |
| `visivo_cpu_utilisation_percent` | `cpu.utilisation_pct` |
| `visivo_cpu_pressure_percent` | `cpu.pressure_pct` |
| `visivo_memory_total_bytes` | `memory.total_bytes` |
| `visivo_memory_available_bytes` | `memory.available_bytes` |
| `visivo_memory_pressure_percent` | `memory.pressure_pct` |
| `visivo_workspace_free_bytes` | `disk.workspace_free_bytes` |
| `visivo_workers` | `workers.total` |
| `visivo_tasks_running` | `tasks.running` |
| `visivo_tasks_queued` | `tasks.queued` |
| `visivo_render_sessions` | `render.active` |
| `visivo_render_capacity` | `render.capacity` |
| `visivo_gpu` | `gpu` |

```text
# HELP visivo_cpus CPUs granted to the node.
# TYPE visivo_cpus gauge
visivo_cpus 16.0
```

Errors: as for `GET /v1/node/status`.

## SODA

The SODA routes follow SODA 1.0, with UWS 1.1 for asynchronous jobs and VOSI for the service metadata.

### Authentication and ownership

All `/soda/sync`, `/soda/async` and `/soda/links` routes require the node's token, sent either as the `X-Visivo-Token` header or as an RFC 6750 bearer token (`Authorization: Bearer <token>`), which is what a VO client sends under the IVOA SSO `BearerToken` method. A missing or wrong token gives 401 with a JSON body (`{"detail": "Missing or invalid token (X-Visivo-Token or Authorization: Bearer)."}`) and the challenge `WWW-Authenticate: Bearer realm="VisIVO SODA", ApiKey realm="X-Visivo-Token"`. `/soda/capabilities` and `/soda/availability` are open; the capabilities document declares the `ivo://ivoa.net/sso#BearerToken` security method on the SODA sync, SODA async and DataLink interfaces, and none on the VOSI ones.

An asynchronous job belongs to the token that created it. The job list shows only the caller's jobs, and every job route answers 404 for a job owned by another token, exactly as for a job that does not exist. A job with no owner is reachable by any token only on a single-token backend.

### Parameters

Parameter names are case-insensitive, values are not (except `POL` states, read case-insensitively). Parameters can be sent in the query string or, with `POST`, as an `application/x-www-form-urlencoded` body; a `multipart/` body is refused. `POL` may be repeated, as SODA requires; every other parameter may appear once (a repeated non-empty value gives `MultiValuedParamNotSupported`). A parameter that the selected operation does not understand is refused with a `UsageError`, so a misspelled name is never ignored silently. `OPERATION`, `PHASE`, `RUNID` and `REQUEST` are accepted with every operation.

| Parameter | Value | Description |
|---|---|---|
| `ID` | `file://` URL | The dataset: the replica's identifier on this node, the `file://` URL that SKAVA's DataLink hands out. The path must lie inside the node's data roots. `http(s)://` URLs and non-local hosts are refused. Required. |
| `OPERATION` | `CUTOUT` (default), `MOMENT`, `PV` | What to compute. `MOMENT` and `PV` run only as asynchronous jobs. |
| `RESPONSEFORMAT` | `application/fits` | Optional. `image/fits` and `application/x-fits` are also accepted; anything else is a `UsageError`. |
| `RUNID` | string | Optional label stored with an asynchronous job. |

`CUTOUT` parameters (positions are ICRS degrees, converted to the dataset's own frame, Galactic included):

| Parameter | Value | Description |
|---|---|---|
| `POS` | `CIRCLE <ra> <dec> <radius>` | The square of side twice the radius around the centre, trimmed to the dataset. |
| | `RANGE <ra1> <ra2> <dec1> <dec2>` | The pixel box covering the coordinate range. |
| | `POLYGON <ra1> <dec1> <ra2> <dec2> <ra3> <dec3> ...` | At least three vertices; reduced to their bounding box. |
| `CIRCLE` | `<ra> <dec> <radius>` | Same as `POS=CIRCLE ...`. |
| `POLYGON` | `<ra1> <dec1> ...` | Same as `POS=POLYGON ...`. |
| `BAND` | `<min> <max>` | Wavelength interval in metres, converted to the dataset's spectral axis (frequency, wavelength or energy axes). On an Obit MFImage cube (`CTYPE = 'SPECLNMF'`) it selects whole sub-bands; see [Sub-band cubes](#sub-band-cubes-speclnmf). |
| `TIME` | `<mjd_lo> <mjd_hi>` | MJD interval. A cube has no time axis to cut: the interval is checked against the observation time recorded in the header, and a miss selects nothing. Without a recorded time it is not applied. |
| `POL` | `I`, `Q`, `U`, `V`, `RR`, `LL`, `RL`, `LR`, `XX`, `YY`, `XY`, `YX`, `POLI`, `POLA` | Polarization states (the ObsCore vocabulary), one per parameter: `POL=Q&POL=U`. All values make one result. See [Polarization](#polarization-pol). |

Only one of `POS`, `CIRCLE` and `POLYGON` may be given. A `POS` on a dataset with no celestial axes, or a `BAND` on a dataset with no spectral axis, is a `UsageError`. The cutout keeps all axes, cuts the celestial, spectral and STOKES ones, fixes their WCS (`CRPIX`, and the pixel scale for a stepped STOKES selection) and is written as a single primary HDU, except for the uneven polarization selections described below. A dataset stored as scaled integers (`BSCALE`, `BZERO`, `BLANK`) is read in place and its cutout holds the values: float32, `BLANK` as NaN, and none of the three keywords.

#### Polarization (`POL`)

`POL` selects planes of the dataset's `STOKES` axis. The state of each plane is read from the axis WCS (`CRVAL`, `CDELT` or `CD`/`PC`, `CRPIX`) and the FITS Stokes codes: 1 to 4 are `I`, `Q`, `U`, `V`; −1 to −4 are `RR`, `LL`, `RL`, `LR`; −5 to −8 are `XX`, `YY`, `XY`, `YX`. A plane with any other value has no state and is never selected.

- **Order.** Planes come back in the file's order, whatever the order of the `POL` values; a repeated state counts once.
- **Several states.** When the selected planes are evenly spaced on the axis (`Q` and `U`, or `I` and `V` of an `I Q U V` cube), the result is one HDU whose `STOKES` axis holds exactly those planes (`CDELT` multiplied by the spacing). When they are not (`I`, `Q` and `V` of `I Q U V`), a linear axis cannot list them without the others, so each state is its own image HDU, the first as the primary, named `STOKES_I`, `STOKES_Q`, ... Every HDU carries the same `POS`/`BAND` cut.
- **No match.** A request whose states are not in the dataset selects nothing: 204 on `/soda/sync`, a `No data:` result for an asynchronous job, with the states the dataset has in the message. `POLI` and `POLA` (polarized intensity and angle) have no FITS Stokes code, so they never match a plane: they are not computed from `Q` and `U`.
- **No `STOKES` axis.** The dataset is total intensity: `POL` including `I` returns it uncut along polarization, any other state selects nothing. A `STOKES` axis declared only in the WCS (`WCSAXES` larger than `NAXIS`) is one plane, treated the same way with its own state.
- **One state per file.** Releases that keep each Stokes parameter in its own file (an MFImage `Q` cube with a one-plane `STOKES` axis, `CRVAL4 = 2`) are one state each: `POL=Q` on the `Q` file returns it, `POL=U` selects nothing. SODA cuts the one dataset that `ID` names and does not look for companion files; a client wanting `Q` and `U` finds the companion IDs in the catalogue (for example its ObsCore table) and asks each file separately. `/soda/links` links only the IDs it is given.
- **Errors.** A value outside the vocabulary is a `UsageError`. `POL` is a `CUTOUT` parameter only; `MOMENT` and `PV` refuse it.

```text
GET /soda/sync?ID=file:///data/pol/field_IQUV.fits&POL=Q&POL=U&CIRCLE=264.07%20-27.82%200.02
```

#### Sub-band cubes (`SPECLNMF`)

Obit MFImage cubes, such as the MeerKAT Milky Way Bulge and MGCLS releases, carry `CTYPE3 = 'SPECLNMF'`: `NTERM` fitted planes (total flux, spectral index, ...) followed by `NSPEC` sub-band planes, each with its centre frequency in `FREQnnnn` and, in recent releases, its edges in `FRELnnnn` and `FREHnnnn` (Hz). The axis keywords `CRVAL3`/`CDELT3` do not describe these planes (on `G000.0+2.5` they give 1284 to 2147 MHz over all 16 planes; the sub-bands run from 908 to 1656 MHz), so `BAND` reads the `FREQnnnn` table instead, the same one RM synthesis uses.

- **Selection.** `BAND` returns the sub-bands whose centre frequency falls inside the interval, ends included. A sub-band whose edge the interval only clips is not returned, and the fitted planes are never returned. An interval that holds no centre (between two sub-bands, or outside them all) selects nothing: 204, as for other cubes. Blank sub-bands (flagged ones, all NaN) are returned as they are.
- **Header.** The cutout keeps the MFImage convention, renumbered to the planes it holds: `NTERM = 0`, `NSPEC` = the number of sub-bands returned, and `FREQnnnn` from `0001` (with `FRELnnnn`/`FREHnnnn` when the source has edges for every sub-band). When the returned centres are evenly spaced to within 1 Hz (one sub-band, two, or a regular run), axis 3 also becomes a standard linear `FREQ` axis in Hz (`CRPIX3 = 1`, `CRVAL3` the first centre, the increment the spacing, or for a single sub-band its width, or the source's `CDELT3` when there are no edges, 1 Hz when it has none either), which any FITS reader understands and which places each plane at its `FREQnnnn` to within that 1 Hz. The increment is written to `CD3_3` when the header uses a CD matrix, to `CDELT3` otherwise, and any `PC`/`CD` element coupling axis 3 to another axis is removed. When the centres are not evenly spaced, no linear axis can place every plane correctly, so the axis stays `SPECLNMF`, with `CRVAL3` the first centre and the increment the mean spacing, and `FREQnnnn` remains the per-plane reference. A cutout of a cutout reads the same keywords, whichever of the two forms it has.
- **Without usable keywords.** A `SPECLNMF` axis whose `NTERM` + `NSPEC` does not match its planes, or that lacks a `FREQnnnn`, refuses `BAND` with a `UsageError`, and its descriptor has no `BAND` range.
- **DataLink.** The descriptor's `BAND` `MIN`/`MAX` span the sub-band edges (`c / FREH` of the highest to `c / FREL` of the lowest), or their centres when the header gives no edges.

```text
GET /soda/sync?ID=file:///data/meerkat_bulge/G000.0%2B2.5_Q.fits&BAND=0.1999%200.2498&POL=Q&CIRCLE=264.0%20-27.61%200.05
```

returns the four sub-bands at 1255.8, 1317.2, 1381.2 and 1448.1 MHz (the first one blank in this release).

**Whole file.** A `CUTOUT` request with none of `POS`, `CIRCLE`, `POLYGON`, `BAND`, `TIME` or `POL` returns the dataset as stored on `/soda/sync`: the original file with every HDU and the original header, not a rewritten copy (this is what a DataLink `#this` link through the service fetches). Any regular file inside the data roots can be returned this way, including compressed FITS and HDF5. `RESPONSEFORMAT`, if given, must match the file's own media type (`application/fits` for `.fits`, `.fit`, `.fts` and tile-compressed `.fz`; `application/x-hdf5` for `.h5`, `.hdf5`, `.he5`; `application/gzip` for `.gz`; `application/octet-stream` otherwise), since the node converts nothing. An unconstrained `CUTOUT` submitted as an asynchronous job is not served as stored: it produces a FITS file holding the first image HDU's full data. Constrained cutouts, moments and PV diagrams of a compressed FITS (`.fits.gz`, `.fz`) are computed from its decompressed copy in the workspace cache (see [Datasets](datasets.md), *Compressed FITS*); the first request on such a file pays the decompression, and an asynchronous job's `ABORT` stops it.

`MOMENT` parameters:

| Parameter | Value | Description |
|---|---|---|
| `MOMENT` | integer 0 to 10 | Moment order. Required. |
| `CHANNELS` | `<first> <last>` | 0-based inclusive channel range, `0 <= first <= last`. Default: the whole spectral axis. |
| `THRESHOLD` | number | Voxels below this value are masked. Default: no mask. |

The result is the 2-D moment map as FITS.

`PV` parameters:

| Parameter | Value | Description |
|---|---|---|
| `PVPATH` | `<ra1> <dec1> <ra2> <dec2> [...]` | Path vertices in ICRS degrees, at least two. Required. A path outside the dataset's projection selects nothing. |
| `PVWIDTH` | positive integer | Width of the path in pixels. Default 1. |

The result is the position-velocity diagram as FITS.

### Errors

SODA errors follow DALI: a `text/plain` body that starts with the error type, followed by the message.

| Status | Body | When |
|---|---|---|
| 400 | `UsageError: <message>` | Invalid or missing parameter, unknown parameter, unsupported `RESPONSEFORMAT`, an `ID` that cannot be served (wrong scheme, outside the data roots), a file that is not a supported dataset (FITS or HDF5), a cutout that cannot be made. |
| 400 | `MultiValuedParamNotSupported: <message>` | A parameter given more than once. |
| 422 | `Error: The file <name> is truncated: ...` | The dataset is shorter than its headers declare (see [truncated FITS files](datasets.md#post-v1datasetsopen)). Only operations that read the data are refused: a request for the whole file as stored still returns it. |
| 404 | `UsageError: ID not found on this node: ...` | The `ID` resolves to no file. |
| 404 | `UsageError: no such job: <job_id>` | Unknown job, or a job of another token. |
| 401 | JSON `{"detail": ...}` | Missing or invalid token. |

A valid request that selects nothing (a position, band or time that misses the data) is not an error: `/soda/sync` answers 204 with no body, and an asynchronous job completes with a short text result that says why.

### `GET /soda/sync`

### `POST /soda/sync`

Synchronous `CUTOUT`. Answers 200 with the FITS cutout (`application/fits`, `Content-Disposition: attachment; filename="<stem>_cutout.fits"`), or the whole file as stored when no constraint is given (see above). The `X-Soda-Applied` header lists the constraints that took effect, comma-separated from `pos`, `band`, `time` and `pol` (empty for the whole file). `OPERATION=MOMENT` or `PV` is a `UsageError`: use `/soda/async`.

```text
GET /soda/sync?ID=file:///data/hi/cube.fits&POS=CIRCLE%20150.1%202.2%200.05&BAND=0.2105%200.2112
```

Errors: see [Errors](#errors); 204 for an empty selection.

### `GET /soda/async`

The caller's SODA jobs as a UWS job list (`text/xml`, one `uws:jobref` with its `uws:phase` per job). With `Accept: application/json` the answer is a JSON array of `{"job_id", "phase", "href"}`.

### `POST /soda/async`

Creates a job from the parameters above (any `OPERATION`). The parameters are validated at creation, so an invalid request fails here with the errors above and no job is created. The job is created in phase `PENDING`; with `PHASE=RUN` it starts at once (any other `PHASE` value is a `UsageError`). Answers 303 with `Location` set to the job URL.

```text
POST /soda/async
Content-Type: application/x-www-form-urlencoded

ID=file:///data/hi/cube.fits&OPERATION=MOMENT&MOMENT=1&CHANNELS=120%20240&THRESHOLD=0.004&PHASE=RUN
```

Job phases map from the backend's task registry: `PENDING` (created, not started), `QUEUED`, `EXECUTING`, `COMPLETED`, `ERROR`, `ABORTED`.

A job's product is written in the backend workspace under `soda/<job_id>`. Jobs are kept by the task registry and forgotten after `VISIVO_TASK_TTL_SECONDS` (default 1800) without activity, unless still running; the product directory is removed with the job.

### `GET /soda/async/{job_id}`

The job as a UWS 1.1 `uws:job` document (`text/xml`): job id, run id, phase, creation, start and end times (UTC, millisecond precision), `executionDuration` 0, destruction time, parameters, results and, for a job in `ERROR`, the error summary. `ownerId` is always nil.

With `Accept: application/json` the answer is a JSON object:

| Field | Description |
|---|---|
| `job_id`, `phase`, `operation`, `run_id` | Identity and state. |
| `parameters` | `ID` and the operation's parameters. |
| `creation_time`, `start_time`, `end_time`, `updated_time`, `destruction` | ISO 8601 UTC times, or `null`. |
| `progress` | Fraction from 0 to 1. |
| `results` | `[{"id": "result", "href": ".../results/result"}]` once completed, else `[]`. |
| `error` | The error message, or `null`. |
| `output_path` | Completed with a product only: the product's path on the node, so a client of this backend can open it in place. |
| `applied` | Completed with a product only: the constraints applied (for a cutout), or `moment` / `pv`. |
| `no_data` | Completed with an empty selection only: the reason. |

### `POST /soda/async/{job_id}/phase`

`PHASE=RUN` starts a `PENDING` job (a `UsageError` in any other phase). `PHASE=ABORT` aborts a pending, queued or executing job; the job goes to `ABORTED` at once and its product, if any, is deleted. A running moment or PV computation stops within one slab; a running cutout runs to its end but its output is discarded. `ABORT` on a finished job changes nothing. Any other value is a `UsageError`. Answers 303 to the job URL.

### `GET /soda/async/{job_id}/results/result`

The product: the FITS file (`application/fits`) of a completed job, or, for a completed job whose selection was empty, a `text/plain` body starting with `No data:`. 404 (`UsageError: job <id> has no result (phase <phase>)`) when the job is not completed or the file is gone.

### `DELETE /soda/async/{job_id}`

Aborts the job if it is still running, deletes its product directory and forgets the job. Answers 303 to the job list.

### Other UWS job resources

All require the token and answer 404 for an unknown job or a job of another token.

| Route | Response |
|---|---|
| `GET /soda/async/{job_id}/phase` | The phase as `text/plain`. |
| `GET /soda/async/{job_id}/results` | A `uws:results` document listing the result link (empty until completed). |
| `GET /soda/async/{job_id}/error` | The error message as `text/plain` (empty when there is none). Messages start with `UsageError:` or `FatalError:`. |
| `GET /soda/async/{job_id}/parameters` | A `uws:parameters` document; `POL` appears once per state. |
| `GET /soda/async/{job_id}/quote` | Empty `text/plain`: no completion estimate is made. |
| `GET /soda/async/{job_id}/executionduration` | `0` (`text/plain`): no limit beyond the backend's own task timeouts. |
| `POST /soda/async/{job_id}/executionduration` | Ignored: the service keeps its own limits. 303 to the job. |
| `GET /soda/async/{job_id}/destruction` | The destruction time (ISO 8601 UTC, the last update plus the task retention time), as `text/plain`. |
| `POST /soda/async/{job_id}/destruction` | Ignored, as above. 303 to the job. |
| `GET /soda/async/{job_id}/owner` | Empty `text/plain`: owners are tokens and are never disclosed. |

### `GET /soda/links`

### `POST /soda/links`

DataLink 1.1 `{links}` for datasets on this node, so that a VO client (pyvo, TOPCAT) can discover the cutout service and the values a dataset accepts. Requires the token, like `/soda/sync`. Parameters: `ID` (repeatable, the same `file://` identifiers as SODA), optional `RESPONSEFORMAT` (`application/x-votable+xml`, `text/xml` or `votable`), `REQUEST`. Answers 200 with `application/x-votable+xml;content=datalink`.

For each `ID` the links table has:

| `semantics` | Link |
|---|---|
| `#this` | `access_url` = `/soda/sync?ID=...`, the dataset as stored, with its `content_type` and `content_length`. |
| `#cutout` | `service_def` = `soda-sync-<n>`: the SODA sync descriptor. |
| `#cutout` | `service_def` = `soda-async-<n>`: the SODA async descriptor. |

Each descriptor (`RESOURCE type="meta" utype="adhoc:service"`, with `standardID` and `accessURL`) lists the input parameters the dataset can use, from its own header: `ID` (`ref` to the table's ID column), `POS`, `CIRCLE` and `POLYGON` only when it has celestial axes, `BAND` with `MIN`/`MAX` (its wavelength coverage in metres) only when it has a spectral axis astropy can convert or a `SPECLNMF` sub-band table, `TIME` always (with `MIN`/`MAX` when the header records the observation time; without them the parameter is accepted but not applied, as for `/soda/sync`), and `POL` with one `OPTION` per state the `STOKES` axis holds (`I` for a dataset without one). A file that is not an image (HDF5, a FITS table) gets only its `#this` row.

An `ID` this node cannot serve gets a `#this` row with an `error_message` (`NotFoundFault: ...` for a missing file, `UsageFault: ...` otherwise) and no other link. No `ID` gives an empty table. An unknown parameter or `RESPONSEFORMAT` gives 400 with a VOTable whose `INFO name="QUERY_STATUS" value="ERROR"` holds `UsageFault: <message>`, followed by the empty links table. Each descriptor carries a `DESCRIPTION` naming its mode and dataset.

```text
GET /soda/links?ID=file:///data/pol/field_IQUV.fits
```

### `GET /soda/capabilities`

VOSI capabilities (`text/xml`): the SODA sync (`ivo://ivoa.net/std/SODA#sync-1.0`) and async (`ivo://ivoa.net/std/SODA#async-1.0`) interfaces, the DataLink links interface (`ivo://ivoa.net/std/DataLink#links-1.1`) and the two VOSI endpoints, each with its full access URL on this node. No authentication.

### `GET /soda/availability`

VOSI availability (`text/xml`): always `<vosi:available>true</vosi:available>` when the service answers. No authentication.
