# Tipsy, VTK, VOTable binary and XML tables

Issue [#553](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/553), the
last child of epic [#556](https://github.com/VisIVOLab/VisIVOVisualAnalytics/issues/556).
Readers: `backend/app/tipsy_snapshot.py`, `backend/app/vtk_source.py`,
`backend/app/xml_table.py`. The user's view is in the reference pages
[Tipsy and ChaNGa snapshots](../../user/reference/tipsy-snapshots.md),
[VTK files](../../user/reference/vtk-files.md) and
[the importer's XML tables](../../user/reference/importer-xml-tables.md).

## How they join the existing seams

| Format | Seam | Reference |
|---|---|---|
| Tipsy family | particle component (`COMPONENT_FORMATS` `tipsy`) | `<file>::tipsy-family=gas\|dark\|star` |
| VTK points | particle component (`vtk`) | `<file>::vtk-points=points` |
| XML table species | particle component (`xmltable`) | `<file>::xml-species=<species>` |
| VTK grid array | raw volume field (`RawField.kind == "vtk"`) | `<file>::vtk=<field>` |
| Hecuba family | particle component (`hecuba`) | `<descriptor>.hecuba::hecuba-family=gas\|dark\|star` |
| VOTable BINARY/BINARY2 | the existing catalogue reader (astropy) | none |

A component module offers `split_ref`, `resolve`, `components`, `has_family`
and the module-level `release`; `point_table.component_module` dispatches on it,
and every call site guards with `fmt in COMPONENT_FORMATS`. The component object
is the one Gadget and RAMSES give (`names`, `num_rows`, `take`, `columns`,
`column_dtype`, `units`, `physical`, `periods`, `describe`), so the point
sessions, the catalogue routes, the ray tracer, the copilot and the headset
needed nothing new. A volume is a `RawField` like a PLUTO variable or an HDF5
dataset: `volume_source._file_source` picks the module (`hdf5_source` or
`vtk_source`) that answers `ref_base`, `volume_placement`, `volume_shape`,
`volume_siblings` and `canonical_ref`, so the brick pyramid, the moments, the
statistics and the render sessions read it unchanged (`brick_pyramid`
signs a `vtk` field by its reference, as an HDF5 dataset).

Classify (`classify.py`) asks in this order: PLUTO, RAMSES, raw descriptors,
Gadget, yt, **Tipsy** (header counts and exact size), **VTK** (suffix or magic),
`.speck`, HDF5, FITS, then in the text branch the importer **XML table** (its
eleven `FIELD` names in the first bytes) before an ordinary VOTable. Each
looks at a few bytes first; the backend's other files cost next to nothing.
`particle_dataset_path` asks the same three after the HDF5 table reference.

## Tipsy

Detection by content: the header's dimension is 1 to 3, the counts add up, and
the file's size equals header + records for exactly one of the byte order
(both tried), header padding (32 or 28 bytes) and layout (floats, double
positions, double positions and velocities). Columns are fields of a structured
`np.memmap` per family: strided views, never a copy. ChaNGa auxiliary arrays
are `<file>.<name>` files whose first bytes match (ASCII: the count on the first
line; binary: the count as an int in the file's byte order, size `4 + 4N` or
`4 + 8N`). `aux_candidates` lists them from the directory alone, so the data
roots can check them before any is read (`tipsy_dataset_path(allowed)`). The
parsed ASCII arrays are the only memory held; `release` drops them with the
maps, and the product cache's identity covers the arrays beside the file.

## VTK

Pure Python and numpy; no `vtk` package, so the readers work on a cluster image
without one. Legacy files are parsed from their text lines; binary data is
recorded as an offset in the file (big-endian dtype), ASCII is parsed. XML files
are parsed with ElementTree after cutting the raw `AppendedData` off; arrays are
ASCII, base64 inline, or appended raw or base64, uncompressed or zlib (other
compressors are refused by name). An uncompressed appended raw array is an
offset too. Tested against files written by VTK's own writers in every mode.

A file is not trusted for what it inflates to: every XML array carries the byte
count its grid (or piece) declares as a limit (`_xml_array(count=...)`), a header
above it, a block count that cannot be in the file, or a block longer than zlib
can expand its compressed bytes (`MAX_RATIO`) is a `ValueError` at parse, and each
block is inflated with `decompressobj().decompress(data, max_length)` and must end
at its declared size. A compressed or base64 array is decoded whole on first use,
so `_check_room` refuses it above `ROOM_FRACTION` of the memory
`node_status.available_memory_bytes` reports (a `MemoryError` saying why).
Any other exception of a parser is a `ValueError` (`_parse`).

A volume field is mapped in place when its samples are one run (one component,
axes as written); otherwise it is copied once, a plane at a time, into the
HDF5 copy cache (`hdf5_source.copy_dir`, `make_copy_room`, same size limit and
least-recently-used removal); the planes are read from the mapped file, so
that holds in memory only for an array that is mapped (see above for the rest).

**Resampling a rectilinear grid.** An axis is uniform when its widths agree to
1e-4 of their mean or to `4 × 6e-8 × max|c|` (float32 coordinates). Otherwise
the axis is resampled onto `n` uniform samples, the same count as the file, from
the first to the last coordinate (cell centres for cell data): lower source index
by `searchsorted`, weight `(u - c[i]) / (c[i+1] - c[i])`, linear. Axes are
independent, so output plane `k` is the z-interpolation of two source planes,
then y, then x, in float64, cast to float32 (float64 for 8-byte sources). A
stretched axis is a documented approximation, flagged by `VTKRSMP` in the header
and in the classification detail.

A structured grid has no coordinates the cube can use: its axes count cells,
`VTKGRD = INDEX` and `PLUTOGRD = INDEX` for PLUTO, and `physical_units` claims no
length scale (`vtk_source.is_index_grid`).

**PLUTO.** `is_pluto`: the title says PLUTO, or the name is `<name>.NNNN.vtk`
beside `vtk.out`. Then `physical_units._pluto_split` answers the file and the
array name as for a `.dbl` reference, so the run's `definitions.h` search, the
typed run units and `variable_quantity` apply unchanged. The FITS header carries
`PLUTOVAR`, `PLUTONUM` (the number in the name) and `PLUTOTIM` (the `TIME` field
array, else the run's `vtk.out` line, parsed by `pluto_source.parse_out`).
`volume_series._vtk_series` lists the folder's files of the same name and another
number as a `kind: "pluto"` series with times; any other VTK steps by its name's
number like other volumes.

**Points.** Polydata and unstructured grids: `x y z` from the points array, then
point-data arrays (vectors as `_x _y _z`); cell data only when one value per
point. Arrays that are not in place (decoded) are kept in the parsed file, held in
a small cache of eight files; `release` pops the file and reports the bytes it
held, and `sessions.release_particle_cache` calls it when the dataset closes.

## XML table

Layout in the module docstring (read from the importer's source for layout
only). Rows with a bad precision, `long double`, more than three `Arraysize`
integers or a remote `href` are skipped with a reason; `Format` is not used
(the importer's own per-format reader is not reached when the binary layout is
complete). A column is `np.ndarray(buffer=memmap, offset, strides)`, so a stride
and an interleaved vector read in place; a file too short for its layout is
refused at open. The data files pass the data roots before any is mapped.

## Hecuba

`backend/app/hecuba_source.py`; the user's view is
[Hecuba stores](../../user/reference/hecuba-stores.md). Layout from the legacy
importer's `hecubasource` (read for the layout only, no code taken): a
`StorageDict` found by alias, whose first item is a `StorageNumpy`, float64, one
row per particle, 14 columns (`mass x y z vx vy vz rho temp eps metals phi type
tform`); column 12 is the type (0 gas, 1 dark, 2 star). Gas keeps columns 0-11,
dark matter 0-6, 9, 11, stars 0-6, 9, 10, 11, 13. The importer names column 9
`EPS` for all three families, as here.

A store has no path, and every route and the data roots start from one, so the
dataset is a `.hecuba` descriptor (JSON `{"alias": ...}` or the alias on a line).
The module is the third component module that fetches into memory instead of
mapping a file: `HecubaSnapshot` holds the array, `release` drops it when the last
dataset of the descriptor closes (`sessions.release_particle_cache`), and
`product_cache.file_identity` is the descriptor alone (it never asks the store).

The Hecuba Python client (`hecuba.hdict.StorageDict`, `get_by_alias`, `items`) is
optional: `_storage_dict_class` is the only import, and an absent client or a
store that cannot be reached is a `ValueError` with a message, so classify says
`unsupported` and no route fails. Tests replace that function with a stand-in.
The import and the fetch run in a daemon thread with a deadline (`_within`,
`VISIVO_HECUBA_TIMEOUT`); a failure, a timeout and `SystemExit` from an
import-time configuration included, becomes that message and is remembered for
`VISIVO_HECUBA_RETRY_SECONDS`, and concurrent opens of one descriptor share one
fetch (`_INFLIGHT`). A hung client thread is left behind, not killed.
Untested against a live store: the real client's `get_by_alias` (it can wait for a
stream object that is not created yet), the `StorageNumpy` it returns for an
array larger than memory, and the connection settings on a cluster.

## VOTable BINARY and BINARY2

astropy reads both and `_catalogue_load_dataframe` hands VOTables to it; no
reader was written. `backend/tests/test_votable_binary.py` pins units, nulls,
integer and string columns, and the catalogue route.

## Open risks

- A Tipsy file in the 28-byte layout and the same file padded and cut by 4 bytes
  have equal sizes; the padded reading wins.
- A Tipsy series by number needs digits in the file name's first part
  (`snap_000100.std`); ChaNGa's `name.000128` has none there.
- An XML `.vtu` written in ASCII by VTK's own writer crashes the library
  (`vtkXMLWriter::WriteAsciiData`); the tests write that form by hand.
- Multi-piece XML grids are refused, not assembled; multi-piece points are
  concatenated.
