# Meta, sessions, files and diagnostics

Backend health, session management, backend-side file browsing and the
diagnostics log. Every route here needs `X-Visivo-Token`.

## Meta

### `GET /v1/health`
Backend liveness and capacity.
```json
{
  "ok": true,
  "workers": 4,
  "worker_pool_restarts": 0,
  "active_sessions": 1,
  "product_cache_entries": 3,
  "product_cache_capacity": 64,
  "task_registry_entries": 0,
  "task_ttl_enabled": true,
  "task_ttl_seconds": 3600,
  "running_tasks": 0,
  "queued_tasks": 0,
  "recent_tasks": [
    { "operation": "products/moment", "status": "done",
      "duration_seconds": 2.4, "age_seconds": 31.0, "cache_hit": false }
  ],
  "timestamp": "2026-10-31T09:00:00+00:00"
}
```

`worker_pool_restarts` counts how often the worker pool had to be rebuilt
after a worker died (requests in flight then failed). `queued_tasks` is the
part of `running_tasks` that has not started yet.

`recent_tasks` is what the Data Hub shows as **Last 5 jobs**, and it holds two
kinds of entry: the asynchronous tasks (`/v1/tasks/moment`, `/v1/tasks/pv`) and
every other compute request, recorded by an HTTP middleware when its response
finishes. Without the second kind the list was almost always empty — the rest of
the backend is synchronous and registered nothing.

`operation` is the route template (`photometry/aperture/{dataset_id}`), so the
same tool run on twenty datasets reads as twenty runs of one operation rather
than twenty different ones. `status` is `failed` both for an HTTP error and for
the `{"valid": false}` envelope that most routes return with HTTP 200.

`duration_seconds` is the backend's own time for that request, from its arrival
to the end of its response. A file refused at once (a truncated FITS, a file
that is not FITS) takes a millisecond or two, however long the client spent
before asking (its health check, the classification, a decompression, which
is listed as its own `decompress` task). A file the backend never received,
because the client refused it first (not found, a format nothing opens), is
not in this list.

The desktop client fills both gaps itself (`src/gui/OpenJobMerge.h`). It keeps
an in-memory record of its last opens (when the user asked, when the open
ended, how, whether it reached the backend) and merges it into the panel: an
open whose backend job finished inside the client's open, from request to
result (an `…/open` route preferred over a `decompress` task, then the one
closest to the client's end), is shown with the client's end-to-end time and
outcome, the backend's time in its tooltip; an open refused before the backend
is added as an entry of its own. The response names no file, so the match is
by time: each job finished `age_seconds` before the response arrived, which
needs no agreement between the two clocks.

A finished job reads `done` when the middleware recorded it and `completed` when
it came from the task registry — the task API's own terminal status. Both are
successes; a client that treats anything other than `done` as a failure marks
every moment as broken. (The registry itself used to recognise only `done`, so
no `/v1/tasks/*` job appeared in this list at all: not running, not finished.)

Not recorded: browsing and classification (`/v1/files/*`), session bookkeeping,
image tiles, SAMP, WebRTC signalling, interactive scrubbing (`/v1/cube/slice`,
`/v1/spectral/probe`), job polling (`/v1/vlkb/mcutout/phase`), the single-redshift
`/v1/cosmology/distance` lookup, and the `/result/binary` collection of a product
that was recorded when it was computed. The cosmology BATCH is recorded: it is
asked for once, when a user picks a different cosmology, and it recomputes the
position of every source in a catalogue.
Only `POST`/`PUT`/`PATCH` count. The history holds the last 50 operations.
Once per-user tokens are configured, `recent_tasks` is filled only for the
operator (primary token), since it names other users' operations; any other
token gets an empty list and the rest of the snapshot.

### `POST /v1/sessions/new`
Mint a fresh backend session owned by the calling token and return its id.
No request body.

```json
{ "valid": true, "session_id": "…" }
```

A client calls this once and sends the id as `X-Visivo-Session` on every later
request. A server-minted id is what makes session ids non-enumerable: with
`VISIVO_STRICT_SESSIONS` on (the default once per-user tokens are configured)
the backend refuses ids a client invented, so an unknown id and another user's
id both answer 404. When the token already holds its quota of sessions the
route answers 429.

### `GET /v1/sessions`
Aggregate session-registry statistics: `active_sessions`, `ttl_seconds` and
one entry per session with a redacted id. Server-wide, so once per-user tokens
are configured only the operator (primary token) may read it (403 otherwise).

### `GET /v1/sessions/{session_id}/datasets`
Enumerate the datasets currently open in a backend session. Used by
cross-dataset tools (Spectral Stacking, etc.) to populate selection lists in
the desktop client. Returns `404` if the session does not exist or belongs to another token.
Each entry also carries `bunit` (the brightness unit, possibly empty) and
`spectral_axis_type` / `spectral_axis_unit` (empty without a spectral axis), so
a tool can tell a line map from a continuum one without opening it (the LTE
tool's pickers do). A dataset opened from a file also has `eta_mb_from_header`:
true when its header gives a main-beam efficiency (`eta_mb_for`), false when
η_mb has to be typed, so the LTE block lists it before the first Run. A derived
dataset leaves the key out.

```json
{
  "session_id": "anon-abc",
  "datasets": [
    { "dataset_id": "ds_f558b5d90c55", "kind": "cube",
      "path": "/data/cubehi-clean-m31.fits",
      "width": 512, "height": 512, "depth": 200 },
    { "dataset_id": "ds_…", "kind": "cube", "path": "…",
      "width": 512, "height": 512, "depth": 200 }
  ]
}
```

### `GET /v1/vr/backend_check`
Whether this backend can serve the desktop's VR headset (issue #187), so that
a backend running older code than the desktop (on a cluster, typically a
`--backend-src` overlay copied weeks ago) is visible before the headset's page
fails on a missing route. Needs the token. *Open in VR Headset…* asks it
before pairing (without following redirects) and shows the page build and any
warning.

```json
{
  "vr_api": 2,
  "page": { "present": true, "build": "c09cce3dcfba" },
  "missing_routes": [],
  "stereo": { "depth": "auto" }
}
```

`vr_api` is the headset protocol level (2: stereo frame headers carry
`reprojection` and `depth_unavailable`, a running push stream takes a new ack
window). `page.build` is a hash of the files under `app/static/vr`.
`missing_routes` names the routes the page calls that this backend does not
serve, among ping, sessions/new, files/list, datasets/open, the cube routes
the page uses (`reduced_info`, `reduced_bin`, `subvolume_bin`,
`kinematic_select_bin`, `mask_stats_bin`), spectral probe, pixel_to_sky, and
the render routes (`create_session`, the queue's DELETE, the session's DELETE,
its WebSocket), which are missing on a backend without server-side rendering.
`stereo.depth` is `"off"` when `VISIVO_XR_DEPTH=0` makes the backend send
stereo frames without depth, else `"auto"`.

The details for an operator are in one line of the backend's startup log, not
in the answer: `[startup] VR page c09cce3dcfba (20 files, newest …) at /vr/;
backend code newest … in /app/app; VR routes all present; stereo depth auto`.
The dates are those of the newest page file and of the newest Python file of
the backend's code: a copy made weeks ago shows there.

---

## Files

### `GET /v1/files/list?path=<dir>`
List backend-side directory. Returns `{valid, error, current_path, entries}`, `entries` being `FileEntry[]` with `name`, `path`, `type`, `size`, `modified_time`, `is_fits`, `dataset`. `dataset` is `"casa"` or `"miriad"` for a directory that is one image (a CASA image or a MIRIAD dataset, recognised by content: `table.dat` with `table.info` saying `Type = Image`, or `header` with `image`), `"bh_details"` for a run's `blackhole_details` folder (a directory named `blackhole*` or `bh*` that holds task files of that name, issue #729), `""` for anything else; such an entry keeps `type: "directory"` and is opened like a file (issue #495). The desktop file browser lets a `bh_details` folder be picked only for File > Open and the black-hole history window; for any other caller it is a folder to walk into. `POST /v1/files/classify` of a `bh_details` folder answers `opener: "bh_history"` with `open_path` the folder; of one task file of a folder of several, the same `open_path`: the index belongs to the folder. `is_fits` is true for a FITS name (also compressed) and, for a regular file with no extension or one not known to be another format, when its first card reads `SIMPLE  = T` (plain, or inside a gzip stream; symbolic links followed; at most 80 bytes read per file, issue #501). `POST /v1/datasets/open`, `/v1/files/header`, the layer and contour pickers and the SODA media type use the same test. A missing or refused directory is `valid: false` ("Directory not found."). `POST /v1/files/header`, `/v1/files/preview` and `/v1/files/classify` answer for a CASA or MIRIAD directory from its converted header (`kind` image or cube, `opener` `dataset`), reading no pixel.

### `POST /v1/files/header`
```json
{ "path": "/data/cube.fits" }
```
Returns `{valid, error, cards}`, the FITS header cards as `string[]` ("FITS file not found." with `valid: false` for a missing or refused path).
The cards are the image HDU's, followed by the primary header's descriptive
cards it does not repeat. For a `.fits.gz` they are read off the start of the
gzip stream, without decompressing the rest.

### `POST /v1/files/read_text`
Body `{"path"}`; answers `{path, size_bytes, text}` with the whole text of a
file, for overlays that the client reads itself (catalogue overlay, region
files) when the backend is remote. Larger than `VISIVO_READ_TEXT_MAX_BYTES`
(default 32 MiB) is 413, a binary file 415, a missing one 404, a path outside
the allowed roots 403.

### `POST /v1/files/preview`
What the file browser shows for any selected file or directory. Only the start
of the file is read, so the preview is as quick through a remote backend as on
this machine.

```json
{ "path": "/data/catalogue.csv", "max_bytes": 16384, "max_lines": 60 }
```
`max_bytes` (default 16384) bounds both the file content read and the UTF-8
size of `text`; `max_lines` (default 60) bounds the lines of `text`. Values
above the caps (65536 bytes, 400 lines) are clamped; values below 1, or
not integers, are `422`.

Returns
```json
{ "path": "/data/catalogue.csv", "size_bytes": 81234, "kind": "text",
  "format": "Comma-separated table, 5 columns",
  "text": "id,ra,dec,flux,z\n0,0.0,0.0,0.0,0.00\n…", "truncated": true }
```
`path` echoes the request. `truncated` is true when the file holds more than
`text` shows. The kind is decided from the bytes, not the name:

| `kind` | `format` (examples) | `text` |
|---|---|---|
| `fits` | `FITS image 700×700×158`, `FITS image 9×8 (tile-compressed)`, `FITS image 7×5×6 (gzip)`, `FITS table, 2 columns, 4 rows` | One line per HDU (first 10), a blank line, then the cards `/v1/files/header` gives. A `.fits.gz` is read off the gzip stream, skipping at most 64 MiB of decompressed HDU data to reach later headers (the headers before that point are shown); a stream whose first header has no `END` card within 1000 blocks is reported as unreadable. |
| `text` | `Comma-separated table, 5 columns`, `Tab-separated table, 3 columns`, `Semicolon-separated table, …`, `VOTable`, `XML`, `JSON`, `IPAC table`, `speck point catalogue`, `Text`, `Empty file`; ` (Latin-1)` appended when the bytes are not UTF-8 | The first lines (a line cut by the byte bound is dropped). The separator and column count are the ones the catalogue reader uses. |
| `vbt` | `VisIVO Binary Table, volume 64×64×64, 2 fields`, `VisIVO Binary Table, 1000 points, 3 fields` | The `.head`. For a `.bin`, the `x.bin.head` (else `x.head`) beside it, when it is inside the data roots. A `.head` that is not a VBT header is `text`. |
| `hdf5` | `HDF5, 3 groups, 12 datasets` (`+` when the walk stopped) | The group/dataset tree, indented, with shapes and dtypes; at most 200 objects (and `max_lines`); no data read, external links not followed. |
| `compressed` | `Comma-separated table, 5 columns (gzip-compressed)`, `bzip2-compressed data`, `ZIP archive, 4 files`, `Text (zip: notes.txt)` | gzip/bzip2/xz: the first lines of the decompressed stream when it is text (at most `max_bytes` decompressed). zip: the member list, or the only member's first lines. |
| `binary` | `Binary data`, `Empty file`, `Special file (not read)` | A hex/ASCII dump of the first 256 bytes (none for a FIFO or device). |
| `directory` | `Directory, 12 entries` (`1000+` past 1000) | Folders first, then files, one name per line. |

Errors: `403` for a path outside the allowed data roots (existing or not, and
also for a symlink that resolves outside them) or a hidden path on a shared
backend, `404` for a missing path, `422` for bad arguments (including a path with a null byte).

### `POST /v1/files/header/patch`
Apply header edits to a **copy** of the file, in the Workspace. The input is
never modified.

```json
{ "path": "/data/broken.fits",
  "cards": [{ "key": "CTYPE1", "value": "RA---TAN", "comment": "" },
            { "key": "CTYPE2", "value": "DEC--TAN" }],
  "remove": ["EQUINOX"], "output_basename": "" }
```
Returns `output_path`, `workspace_filename`, `changes` (one line per edit,
naming the old value as well as the new), `hdu_index`, and `wcs_status` /
`wcs_message` / `wcs_celestial`.

That last part is the point. The legacy's header modifier appeared only when a
file failed to open, offered three keyword groups, and reported "File has been
saved!" whether or not the values typed produced a header anything could read.
Here the WCS is built from the result and the reply says what it amounts to — a
celestial solution, a degraded one, or still nothing.

Refused: `SIMPLE`, `BITPIX`, `NAXISn`, `EXTEND`, `XTENSION`, `PCOUNT`, `GCOUNT`,
`TFIELDS` — they describe the bytes on disk — and `BSCALE`, `BZERO`, `BLANK`,
which say how the stored integers map to physical values: editing one does not
annotate the data, it multiplies it. A value that reads as a number is written
as a number, since a quoted `'-0.001'` in `CDELT1` is a string card that every
WCS parser ignores; quote it explicitly to force a string.

### `POST /v1/files/classify`
What is this file? Answers from the file itself — magic bytes, extension, and at
most one FITS header; nothing is opened, converted or registered.

```json
{ "path": "/data/unknown.fits" }
```
```json
{ "valid": true, "error": "", "path": "/data/unknown.fits", "open_path": "",
  "kind": "cube", "opener": "dataset", "confident": true,
  "detail": "FITS cube (512 × 512 × 200)." }
```

| Field | Meaning |
|-------|---------|
| `kind` | `image`, `cube`, `dynspec`, `velocity-field`, `fits-table`, `catalogue`, `vbt`, `pluto`, `particles`, `compressed`, `directory`, `unknown` |
| `opener` | `dataset` → `/v1/datasets/open`; `catalogue` → `/v1/catalogue/open`; `vbt` → `/v1/vbt/open`; `velocity` → `/v1/velocity/open`; `ask` → the content is ambiguous, let the user choose; `unsupported` → nothing here opens it, say so |
| `open_path` | The path to hand the opener when it differs from `path`: a VBT chosen by its `.bin` opens through the `.head` beside it. Empty means "use `path`". |
| `confident` | `false` when the answer is a guess — a FITS whose header would not parse, for instance |
| `detail` | One sentence naming what was found, shown to the user when we have to ask |
| `pluto_companions` | A PLUTO output that does not open for want of its `dbl.out` / `grid.out` (issue #585): `{data, complete, reason, deduced, files: [{role, label, required, path, how, note}]}`, so the client can ask for the files; null for any other file. The request takes `pluto_companions: {out?, grid?, definitions?, forget?}` to keep a choice first (see [datasets](datasets.md)). |
| `components` | A particle snapshot's particle types with particles, `[{name, path, num_rows}]`, each opened by its own `path`; `open_path` is the first. Empty for anything else. |

A VBT is classified by its header: a volume as `cube` / `dataset` (each field
opens as a cube), a table of points as `vbt` / `catalogue` (opened with
`format: "vbt"`). A PLUTO output (a `dbl.out` / `flt.out`, or a data file with
one beside it) is a `cube` or an `image` / `dataset` with `open_path` the
reference of the variable to open (for the `.out`, the newest output's first
variable present); one that cannot open (no `grid.out` beside it, files that
do not match the grid, a 1-D run) is `pluto` / `unsupported` with the reason. A Gadget snapshot (issue #31), recognised by its first record or its HDF5
`Header`, whatever its name, is `particles` / `catalogue`: a file of it, the
`snapdir` folder holding it, or a particle-type reference
(`<first file>::gadget-type=<N>`), with `open_path` the first type with
particles and `components` all of them; one that cannot be read (a file
missing, counts that do not add up) is `particles` / `unsupported` with the
reason ([Gadget snapshots](../design/gadget-snapshots.md)). A RAMSES output
(issue #549), judged by the content of its `info_*.txt`, is the same for its
folder or any file in it (`info_*.txt`, `header_*.txt`, `amr_*.out*`,
`part_*.out*`): `particles` / `catalogue` with `open_path` the first family
(`<output folder>::ramses-family=<slug>`) and `components` all of them, the
gas cells of a mesh with hydro files last (`...::ramses-family=cells`, issue
#550); an output with a mesh and gas and no particle file opens as its cells;
one with a mesh and no hydro file is `amr` / `unsupported`; one with a process's file missing is `particles` /
`unsupported` with the reason ([RAMSES outputs](../design/ramses-outputs.md)).
A descriptor of the legacy VisIVO Importer (`rawPointsDesc`, `rawGridsDesc`, `flyDesc`, issue #551), recognised by its first word, or a bare `*.fly` file, is read in place (`app/raw_descriptor.py`): points are `particles` / `catalogue`, a grid `cube` or `image` / `dataset`, each with `open_path` the reference of the first listed file (`<descriptor>::raw-points=<k>`, `<descriptor>::raw-grid=<k>`); one that cannot be read (a size that does not match, a 1-D grid, a file not there) is `unsupported` with the reason. A bare FLY file whose type and byte order its size and values do not settle is `fly` / `ask` with `confident: false`, and the detail says to write a `flyDesc`. `/v1/files/classify` and `/v1/files/header` also take a reference; `/v1/datasets/open` takes a grid's descriptor or reference (its `byte_order` is refused: the descriptor declares it) and `/v1/catalogue/open` a points descriptor or reference (`format` in the answer is `rawpoints`).
A Tipsy/ChaNGa snapshot (issue #553, `app/tipsy_snapshot.py`), judged by the header's counts and the file's exact size and not by its name, is `particles` / `catalogue` with `open_path` the first family with particles (`<file>::tipsy-family=<slug>`) and `components` all of them; the arrays beside it are named in `detail`. A VTK file (`app/vtk_source.py`), by its suffix or first bytes, is `cube` or `image` / `dataset` for a grid (`open_path` the first field's reference; `detail` says which axes were resampled and whether the axes count cells, and whether it is a PLUTO output), `particles` / `catalogue` for polydata or an unstructured grid, and `vtk` / `unsupported` with the reason for one that cannot be read (a compressor other than zlib, a truncated file). An importer XML table (`app/xml_table.py`), a VOTable declaring the eleven `FIELD` names Species ... Rank, is `particles` / `catalogue` with the species as `components`, `detail` counting the rows it skipped; any other VOTable stays `catalogue` / `VOTable.`. A Hecuba descriptor (`<name>.hecuba`, `app/hecuba_source.py`) is `particles` / `catalogue` with the families as `components` and the dict's alias in `detail`; the store is asked at classify time, and an absent Hecuba client or an unreachable store is `particles` / `unsupported` with the reason. The preview of a Tipsy or VTK file (`kind` `text`) is its header and arrays, parsed from the header alone.
A generic HDF5 file (issue #552, `app/hdf5_source.py`) that is neither a Gadget snapshot nor a dynamic spectrum (the LOFAR BFData groups, sampling attributes such as `TSAMP`/`FCH1`, or a dataset named like one keep `dynspec` / `dataset`; so does a file h5py cannot read) is classified from its layout alone: one table (a group's 1-D numeric datasets of the most common length, or a 1-D compound dataset), one rank-3 dataset or one rank-2 dataset is `catalogue` / `cube` / `image` with `open_path` its reference; several are `hdf5` / `ask` with `confident: false`, `open_path` the first and `components` all (`{name, path, num_rows}`, the name carrying shape, type and unit); none is `hdf5` / `unsupported`. References are `<file>::hdf5=/group/dataset[offset:count,...]` (volume or image) and `<file>::hdf5-table=/group[offset:count]` (table); `/v1/files/classify` takes either separator and answers for what it names (the other kind, or a dataset not in the file, is `valid: false`).
A gzip-compressed FITS is classified by what it holds
(read through the start of the gzip stream) and a tile-compressed one like
any FITS, the `detail` adding that it is decompressed into the workspace cache
when opened; `compressed` / `unsupported` is a compressed file that holds no
FITS (a gzipped CSV, say). A FITS **table** is reported as `fits-table` / `ask`: it can be a source
catalogue or a table to overlay, and only the user knows which. A missing path
and a refused one answer identically (`"File not found."`), so the classifier
cannot be used to enumerate what lies outside the allowed data roots.

This is what lets the client offer a single **Open…** instead of one action per
file type.

---

## Diagnostics

The backend keeps its recent log entries in an in-process ring buffer, so the
desktop client can mirror them in its own Diagnostics window
(`backend/app/routers/diagnostics.py`).

### `GET /v1/diagnostics/events?since=<id>&limit=<n>`
Long-poll read of the buffer: every entry with an id strictly greater than
`since`, oldest first.

| Query | Default | Meaning |
|---|---|---|
| `since` | `0` | Watermark: the `last_id` of the previous call |
| `limit` | `500` | Entries per response, 1 to 2000 |

```json
{ "valid": true, "error": "", "last_id": 1042,
  "events": [{ "id": 1041, "ts": 1761900000.123, "level": "warning",
               "category": "Backend", "source": "visivo.backend",
               "message": "…", "dataset_id": "", "session_id": "",
               "operation_tag": "" }] }
```

`last_id` is the highest id in the buffer; pass it as `since` on the next call.
`level` is `debug`, `info`, `warning` or `error`; `category` is one of
Scientific, Client, Backend, Task, WCS, Remote, Rendering, Performance.

The buffer mixes every user's activity, so once per-user tokens are configured
only the operator (primary token) may read it; another token gets 403.

### `GET /v1/diagnostics/stats`
Buffer occupancy for monitoring: `{entries, capacity, last_id}`. Any valid token.

---

## The VR page

The WebXR page of [Cubes in a VR headset](../../user/reference/vr.md) and its
lifecycle routes (`backend/app/routers/vr.py`, epic #166).

### `GET /vr/` and `GET /vr/b/<build>/…`
The page, public like any static file (it holds no data and no token).
`/vr/` is always revalidated (`Cache-Control: no-cache`) and loads its
modules from `/vr/b/<build>/…`, where `<build>` is a 12-character hash of the
page's files (dotfiles are neither hashed nor served): an upgraded backend
serves the page from new addresses, so a fresh load never mixes yesterday's
modules with today's. The current build's files are cached for good
(`immutable`). Another build's address (a tab older than the backend) gets
today's file, revalidated: such a tab can run a mix of old cached modules and
new ones until it reloads, which its version check asks it to do. The
unversioned `/vr/js/…` addresses keep working, revalidated.

### `GET /v1/vr/info`
Public, like `/v1/ping`; `Cache-Control: no-store`. The page calls it at
start, every 5 s, and with a backoff (1, 2, 4, 5, 5… s) while nothing answers.
Each check gives up after 4 s (a connection that hangs counts as no answer, and
the next check is scheduled as usual); *Retry* cancels a check still pending and
makes a new one. The requests a recovery makes (datasets/open, sessions/new,
reduced_info) give up after 30 s each.

```json
{ "vr_api": 1, "vr_api_min": 1, "build": "8cc84c409df0",
  "instance": "2ba71142538a", "token_ok": true, "backend_version": "1.1.0" }
```

`vr_api` and `vr_api_min` bound the page API this backend serves (a page
outside them is told to reload, or to update the application); `build` is the
page build it serves; `instance` changes at every backend start (the page then
knows the backend's sessions and datasets are gone and opens its cube again);
`token_ok` says whether the `X-Visivo-Token` header sent is accepted (`null`
when none was sent). Token checks are limited to 20 a minute per client
(the last 256 clients are tracked) and 200 a minute in all: beyond that
`token_ok` is `null` and `"token_check": "rate-limited"` is added, and
repeated refused tokens from one client are logged (at 5, 20 and 100 in a
minute). A client is its socket address, except that every request carrying
`X-Forwarded-For`, `Forwarded` or `X-Real-IP` counts as one client: uvicorn
trusts those headers from 127.0.0.1 by default, which is how adb reverse and
ssh tunnels arrive, so they cannot be used to pick a fresh bucket. Locally
all clients are loopback, so the limit is in effect shared by all of them;
that is harmless, since a skipped check answers `null` and the page keeps the
state it knew.
`backend_version` is present only for an accepted token: `VISIVO_VERSION`
when set, else the application's version from `backend/app/VERSION` (the
file CMakeLists.txt also reads). A token with
non-ASCII characters is refused like any wrong token (401 on the other
routes), never an error.

### `POST /v1/vr/log`
The page's errors and lifecycle events, written to the backend log
(logger `visivo.vr`, one line per event: `[vr <build>] <event>: <message>`).
Needs the token.

```json
{ "build": "8cc84c409df0", "user_agent": "…",
  "events": [{ "level": "error", "event": "webgl-context-lost", "message": "in VR", "t": 1762873000000 }] }
```

| Limit | Value | Beyond it |
|---|---|---|
| Body | 16 KiB | 413 |
| Events per request | 25 | 422 |
| `level` | `debug`, `info`, `warning`, `error` | 422 |
| `event` | 1–64 of `A–Z a–z 0–9 _ . : -` | 422 |
| Per token, per sliding minute | 20 requests, 60 events | 429 with `Retry-After` |

Each message is scrubbed before it is written, in a worker thread (never on the
event loop), in this order. Steps 1 and 2 run over the whole message; the
pattern rules (3 to 5) only over its first 1200 characters, and every rule is
linear (a 4000-character adversarial message scrubs in a few milliseconds):

1. `%`-escapes are decoded first (a pairing link writes `path=%2FUsers%2F…`);
2. every accepted token, and the caller's own, becomes `<token>`;
3. the value of any key that contains `token` or `session` (`token=`,
   `session_id=`, `sessionId:`, `access_token=`, `X-Visivo-Token:`, JSON
   `"token": "…"`), quoted or not, before `=` or `:`, becomes `<redacted>`
   when it looks like a secret (6 or more characters with a digit, 8 or more
   hex characters, or 16 or more of any kind), so `sessions: 3` stays as it is;
4. the id in `/v1/render/<id>/…` (a render session) becomes `<id>`;
5. paths keep only their last component (`…/cube.fits`): `file://` URLs, the
   path of a URL with a host (the backend's own `/v1/…` and `/vr/…` routes
   are kept whole), Windows paths (`C:\…`, `C:/…`, `\\server\share\…`) and
   POSIX paths (`/…`, `~/…`). Directory names may hold single spaces
   (`/Users/John Doe/data/cube.fits` → `…/cube.fits`) only up to the first
   file name with an extension (also in a `file://` URL); otherwise
   directory names may hold single spaces when another `/` follows
   (`/mnt/Shared Drive/Alice Smith/x` → `…/x`: better too much than a name
   left behind), the last component never does, so the rest of the message is
   kept (`open /data/c.fits failed at 12/11` → `open …/c.fits failed at
   12/11`), and `3/5` or `1 / 2` are no paths. A home directory (`/Users/…`,
   `/home/…`, `C:\Users\…`, `C:/Users/…`, in a `file://` URL too) is never
   shown: `/Users/John Doe/data` → `…/data`, and a path that ends at the home
   directory gives `…/<user>` (`/home/alice` → `…/<user>`);
6. control and format characters (Unicode categories Cc, Cf, Zl and Zp:
   newlines, NEL, C1 controls such as CSI, bidirectional overrides, zero-width
   characters, U+2028/2029) become spaces;
7. a message is cut at 600 characters.

Not redacted: a known token shorter than 6 characters, and a short value
without a digit after a token key (`token=letmein`): they cannot be told from
ordinary words. Use generated tokens (the backend makes one when none is set;
`python -c "import secrets; print(secrets.token_urlsafe(32))"`).

The page applies the same rules before sending (`diagnostics.js`
`scrubText`); both are tested against the same cases
(`backend/tests/vr/scrub_cases.json`). Answer: `{"accepted": <n>}`.

### `POST /v1/vr/measurements`
A batch of a measurement record of the VR page (issue #224): the samples and
events it records, appended to one JSON-lines file per record in
`VISIVO_VR_MEASURE_DIR` (default `~/.visivo/vr-measurements/`), named
`vr-measure-<record>.jsonl`. Needs the token; the page sends it directly or
through the pairing bridge like any other request. What a record holds is
described under
[Recording measurements](../vr/reference.md#recording-measurements).

```json
{ "record": "20261113-142233-a1b2c3d4", "seq": 3,
  "lines": [ {"k": "s", "t": 4003.2, "dur": 1000.1, "frames": {"n": 72, "fps": 71.9}, "iv": [13.9, 14.0]},
             {"k": "e", "t": 4100.5, "name": "refined-first", "data": {"ms": 150}} ] }
```

`record` is `YYYYMMDD-HHMMSS-` and 8 hex digits (the record's start, UTC);
`seq` is the batch's number, from 0. Each line is written as sent, compact,
with `"q": <seq>` added, and the batch's last line also `"qn": <its number
of lines>`, which marks the batch as written whole (`q` and `qn` sent by the
page are replaced by these). A batch whose number is
not above the last one written whole is acknowledged and not written again
(`"duplicate": true`), also after a backend restart (read back from the
file's last `qn` line), so a batch resent after a lost answer is never
written twice. A batch only partly written (a full disk in the middle of the
append, or a crash) is cut off the file again, at once or when the record is
next written, so it goes in whole when it is sent again.

Answer: `{"accepted": <lines written>, "file": "vr-measure-<record>.jsonl",
"bytes": <file size>}`: the file's name, never its directory.

| Limit | Value | Beyond it |
|---|---|---|
| Body | 256 KiB | 413 |
| Lines per request | 1–120 | 422 |
| A line | an object with `"k"` one of `h` (header), `s` (sample), `e` (event); at most 32 KiB as sent | 422 |
| Keys | 1–64 of `A–Z a–z 0–9 _ . , * -` and space | 422 |
| Nesting, lists, strings | 6 levels; 512 items or keys; 2000 characters | 422 |
| Numbers | finite (`NaN`, `Infinity` are written as `null`) | |
| Per token, per sliding minute | 40 requests, 4000 lines | 429 with `Retry-After` |
| A record | 64 MiB | 507 |
| The directory | no new record once its `.jsonl` files hold 2 GiB | 507 |

Every string is scrubbed with the rules of [`POST /v1/vr/log`](#post-v1vrlog)
(tokens, render-session ids, directory paths) before it is written. Scrubbing
and writing run in a worker thread. When the record cannot be written (a full
disk, a directory that cannot be created or written, a record or directory
over its size) the answer is **507** with the reason and no path (`cannot
write the record (No space left on device)`); the page then stops sending
that record and its session carries on. The backend log names the record's
directory once, when the record starts.

### The render WebSocket's token (the VR page)
The page opens `/v1/render/<id>/ws` with the subprotocols `visivo.v1` and
`visivo-token.<token>`; the backend takes the token from there and answers
`visivo.v1` only, so the token is in no URL and no access log. A token with
characters a subprotocol cannot carry falls back to `?token=`. The desktop's
remote 3-D view still sends `?token=` (see the render API).

