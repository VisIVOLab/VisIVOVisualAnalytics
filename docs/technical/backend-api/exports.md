# Exports

The Workspace Exports directory is the backend-side folder where products are
written. It is one folder shared by the whole server, so the routes that
list, download or delete its files need the operator token once per-user
tokens are configured (403 for another token); `copy_dataset` and
`save_map_2d` need any valid token and the dataset's session.

## `GET /v1/exports/list`
Every regular file in the Workspace Exports directory, newest first:
`{valid, error, workspace_dir, entries}`, each entry
`{filename, size, modified_time, absolute_path}` (`modified_time` in ISO 8601
UTC). Files in sub-directories are not listed.

## `GET /v1/exports/download?filename=<name>`
Stream one Workspace file back to the client (`FileResponse` with the file
name set; the media type is `application/fits`, or `application/x-hdf5` for a `.hdf5` / `.h5` file such as a snapshot crop). The name is resolved
inside the Workspace: a name that escapes it is 400, a missing file 404.

## `POST /v1/exports/copy_dataset`
Copy the source file of a dataset open in the caller's session into the
Workspace, for datasets that have no dedicated export path.

```json
{ "dataset_id": "...", "output_basename": "" }
```

An empty `output_basename` keeps the source file name; a collision gets a
numeric suffix. Response: `{valid, error, workspace_filename, output_path}`.
An unknown dataset or a missing source file is `valid: false`. The file copied
is the one the dataset is read from: for a compressed FITS (`.fits.gz`, `.fz`)
that is its decompressed copy from the workspace cache (see
[Datasets](datasets.md)), so the export is an uncompressed `.fits`. When an intensity unit was typed for
the file (see [`/v1/datasets/intensity_unit`](datasets.md)) and the header has no
`BUNIT`, the copy gets it as `BUNIT` with a `COMMENT` saying it was typed: the
override is keyed to the original path and would not follow the copy.

## `DELETE /v1/exports/{filename}`
Remove one Workspace file. Response: `{valid, error, deleted_filename}`.
Idempotent: a file that does not exist, or a name outside the Workspace,
answers HTTP 200 with `valid: false`.

## `POST /v1/exports/save_map_2d`
Persist a 2-D map the CLIENT computed as a standalone FITS in the workspace.

```json
{
  "dataset_id": "...",
  "output_basename": "field_faraday_depth.fits",
  "width": 512, "height": 512,
  "pixels_base64": "…",
  "bunit": "rad m-2",
  "history": ["RM synthesis, φ -80…80 step 1", "Q from FIELD_Q.fits"],
  "region_origin": [x0, y0]
}
```

The generic export path. `/v1/cube/save_channel_2d` and the moment exporter
re-derive their pixels from a recipe, which only works for products the service
can recompute; everything else the viewer produces — polarised intensity,
position angle, Faraday depth, line-width — is finished pixels and leaves
through here.

The header is built service-side from `dataset_id`, so every export gets the
same treatment: `NAXIS=2` with the celestial axes only, `OBJECT` / `TELESCOP` /
beam carried over, `bunit` overriding the source's, and `history` written as
`HISTORY` cards. `region_origin` shifts `CRPIX` for a cropped map.

Returns `{valid, new_dataset_id, workspace_filename, output_path, width,
height, range_min, range_max}`; the file is registered as a session dataset, so
it can be reopened without going through the filesystem.
An empty `output_basename` gives `<source stem>_map.fits`, and `.fits` is
appended when the name has no FITS extension. Errors are HTTP: 404 for a
dataset not open in the session, 422 for a `region_origin` that is not
`[x0, y0]` or pixels that do not match `width × height`, 500 otherwise; a
failed export leaves no file.

## `POST /v1/tasks/snapshot_crop`
Crop a Gadget snapshot to a region or a SubFind object and keep the particles
as a **Gadget HDF5 file** in the Workspace (issue #601), to be fetched with
`GET /v1/exports/download` and opened on the desktop with the same particles,
values and units. Meant for a backend running next to a simulation on a
cluster, with the snapshot too large for a laptop and the region small enough
for one. A task like the diagnostics ones: `POST` answers `{valid, task_id,
status}`, `GET /v1/tasks/{id}` gives progress and the result, `DELETE` stops it
between two chunks of rows (the partial file is removed).

```json
{
  "dataset_id": "...",            // an open particle table of the snapshot, or
  "path": "",                     // the snapshot's path (a file, base name or snapdir)
  "filters": [ {"op": "inside", "box": {"fields": ["x","y","z"], "min": [..], "max": [..]}} ],
  "object": {"kind": "subhalo", "index": 12, "catalogue": ""},
  "types": [0, 1, 4],             // null: every type with particles
  "blocks": ["VEL", "U"],         // null: every block; POS, ID and, where the mass table gives a type none, MASS are always kept
  "output_basename": "halo12.hdf5",
  "max_bytes": 0,                 // 0: VISIVO_CROP_MAX_BYTES, 8 GiB
  "plan_only": false,
  "settle_seconds": null
}
```

`filters` are those of the diagnostics (`box`, `sphere` with their periodic
wrap, scalar predicates), evaluated by the same `_particle_matcher` on every
kept type; a scalar column has to exist in all of them. `object` selects the
members of a SubFind group or subhalo from a Gadget-4 HDF5 catalogue's
`GroupOffsetType` / `GroupLenType` (`SubhaloOffsetType` / `SubhaloLenType`),
read in the snapshot sorted by group; with no `catalogue` the one of the same
output beside the snapshot (or one folder up) is used, and it must be at the
snapshot's time. `object` and `filters` combine (both must hold). For an Arepo
or binary catalogue, crop a sphere or box round the object instead.

Two passes keep memory bounded whatever the snapshot's size: the first counts
what is kept, the second writes into datasets of exactly that size, a million
rows at a time. The result is `{valid, error, error_code, plan,
workspace_filename, output_path, bytes_written, provenance}`:

* `plan`: `{types: {"<t>": {name, source_rows, rows, bytes_per_row, bytes,
  blocks}}, rows, bytes, max_bytes, exceeds_limit}`, with only the types that
  hold rows. With `plan_only` this is all there is and nothing is written, so
  a client can show the size before running.
* `error_code`: `too_large` (the plan is attached; nothing is written),
  `snapshot_being_written` (see below), or empty.
* An empty selection, an unknown block, a type without particles, a group
  catalogue given as the snapshot are `valid: false` with the reason.

A snapshot that is `being_written`, including a whole one whose files changed
within `settle_seconds`, is refused (`snapshot_being_written`): crop it when
the run has finished writing it.

What the file keeps (`app/snapshot_crop.py`): the header (time, redshift, box,
cosmology, mass table, flags) with `NumPart_ThisFile`, `NumPart_Total` and its
high word set to the kept counts and `NumFilesPerSnapshot` 1; the units the
original resolved (`Units`, `Parameters/ComovingIntegrationOn`,
`Config/PERIODIC`, and `Units/VisIVO_HubbleUnits` for lengths and masses in
1/h), so the copy needs neither the parameter file nor the environment; every
block of the chosen types as stored (dtype, values, particle ids), rows in the
original's order; a `VisIVO_Crop` group with the source name, the selection
and the time. Positions are not shifted and the box size stays the original's,
so a periodic box's wrap is not undone. An entropic function in `U` (`Flag_Entropy_ICs`) is written as the internal
energy it stands for (needs `RHO`) with the flag cleared, so temperatures agree.
Derived columns (temperature, sound speed ...) are computed again when the copy
is opened.

## Snapshots being written (issue #601)
Opening a Gadget snapshot that a running simulation has not finished writing
(`/v1/catalogue/open`, `/v1/files/classify`, the points routes) answers
**HTTP 409** `{error, error_code: "snapshot_being_written", state:
"being_written"}` instead of a bad-file message or wrong particle counts. The
rules that decide it are in
[Gadget snapshots](../design/gadget-snapshots.md#running-simulations).
