# Opening a simulation in whatever format it was written

You will open simulation output that was not written by Gadget, RAMSES or PLUTO's
binary writer: a ChaNGa snapshot, a PLUTO run written as `.vtk`, a VTK point
set, and an index of binary files in the VisIVO Importer's XML format. Every one
opens where it lies, without conversion, and reaches the same tools as the formats
of the earlier use cases: the 3-D points window, ray-traced light, the cube
viewer, the time slider, the copilot and the headset.

## You need

- A running backend, the local one is enough.
- A ChaNGa or Tipsy snapshot, for example `cosmo25.000128`, with its auxiliary
  arrays (`.iord`, `.HI`, ...) beside it if it has them.
- A PLUTO run written with the `vtk` output, for example `out/data.0000.vtk` to
  `data.0020.vtk` with `vtk.out`, and `definitions.h` in the run folder.
- Optionally a VTK point file (`.vtp` or `.vtu`) and an importer XML table.

No data at hand? `backend/tests/tipsy_fixtures.py` and `backend/tests/vtk_fixtures.py`
write small examples when run as scripts (`python tipsy_fixtures.py /tmp/demo`).

## Steps

### A ChaNGa snapshot

1. Choose *File ▸ Open…*, set *File type* to *All files* and open the snapshot.
   The backend recognises a Tipsy file by its header. The *Open simulation
   snapshot* dialog lists the families that have particles:

   > Tipsy snapshot (big endian, float, time 0.5): 200 gas, 500 dark matter,
   > 100 stars. Each family opens as a table of points.

2. Pick *gas* and press *OK*. The 3-D points window opens on a sample of the
   particles. The columns are the file's fields (`mass`, `x`, `y`, `z`, `rho`,
   `temp`, ...) and any ChaNGa array found beside the file (`iord`, `HI`, ...).
   Positions and masses are in code units: the file states none, and you can type
   a factor and a unit for a column in the Inspector.

3. Everything of the earlier particle use cases applies: *Ray-traced light* for
   a projected map, the filters, 2 or 4 panes to compare gas and dark matter.

### A PLUTO run written as `.vtk`

4. Open any `data.NNNN.vtk` of the run. It opens as a cube of the density; the
   other variables, and each component of a vector, are fields to switch to.
   *Physical Units* uses the run's `definitions.h`, as for a `.dbl` output.

5. The Inspector's *Time series* section lists the run's outputs with their
   times. Press *Play*, or drag the slider. If the grid's cells are not equally
   wide, the cube says in its description which axes were resampled to a uniform
   spacing; a polar or spherical run shows its cell indices, not lengths.

### Points and importer tables

6. Open a `.vtp` or `.vtu`: its points open as a table in the 3-D catalogue
   viewer, with the point data as columns.

7. Open an importer XML table. Each species (`gas`, `dark`, ...) is a table;
   rows the importer would skip are listed in the description, with the reason.

## Reading the result

The tables and cubes are views of the files: nothing was copied unless the file
was ASCII, compressed, a component of a vector or resampled, in which case one raw
copy is in the workspace cache and is the first thing removed when the cache fills.
Closing a dataset releases what the backend decoded for it.

## Read more

[Tipsy and ChaNGa snapshots](../reference/tipsy-snapshots.md),
[VTK files](../reference/vtk-files.md),
[the importer's XML tables](../reference/importer-xml-tables.md),
[PLUTO simulation output](../reference/pluto-output.md).
