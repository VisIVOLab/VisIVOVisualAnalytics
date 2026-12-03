# VTK files

VTK files open where they lie, with *File ▸ Open…*: the legacy format (`.vtk`,
ASCII or binary) and the XML formats `.vti` (image data), `.vtr` (rectilinear
grid), `.vts` (structured grid), `.vtp` (polydata) and `.vtu` (unstructured
grid). The backend reads them itself, without the `vtk` package, so they open
on any backend, local or on a cluster.

| The file holds | It opens as |
|---|---|
| image data, a rectilinear grid, a structured grid | a cube (an image when it is 2-D); each array is a field |
| polydata, an unstructured grid | a table of points in the 3-D catalogue viewer |

## Grids as cubes

Each array of point data or cell data with one component is a field of the
cube. A vector (three components) gives three fields, `name_x`, `name_y` and
`name_z`; other arrays with several components give `name_0`, `name_1`, ...
An array that does not have one value per point or per cell of the grid is
left out. A file with several arrays opens on the first (the density first for
PLUTO) and lists the others as fields, as a PLUTO output does.

- Cell data has the grid's cells, point data its points. The first sample sits
  at the first cell centre (or the first point), the step is the grid's spacing.
- A binary legacy file, and an XML file with uncompressed appended raw data,
  are read in place when the array has one component: nothing is copied. ASCII,
  base64 and zlib-compressed arrays, and a component of a vector, are written
  once to the workspace cache (the same cache and limit as an HDF5 dataset's
  copy) and read from there. A compressed or base64 array is decoded whole
  before it is written, so it has to fit in the memory the backend has free: a
  larger one is refused with a message that says so (write the file uncompressed,
  with raw appended data, to read it in place whatever its size).
- A file is not trusted for what it inflates to. An array may not hold more than
  its grid (or its piece) says, a compressed block must end at the size its
  header gives, and a header that cannot be in the file, or that asks zlib for
  more than it can produce, is refused when the file is opened.
- XML files compressed with something other than zlib (LZ4, LZMA) are refused
  with the compressor's name; write them uncompressed or with zlib.

### A stretched axis is resampled

A rectilinear grid whose cells are not equally wide cannot be a regular cube.
Each such axis is resampled onto a uniform one: the same number of samples as the
file has, from the first to the last coordinate (cell centres for cell data),
each by linear interpolation between the two samples that surround it. The
interpolation is separable and done a plane at a time; the grid is read in place
when it is uncompressed raw data, so a large one does not need to fit in memory
(a compressed or text one is decoded whole first, see above). The classification and the header (`VTKRSMP`) say which
axes were resampled. Values on a stretched axis are interpolated, not
conserved: integrate a field on the file's own cells where that matters. An axis
whose widths are equal to within 1e-4 of their mean, or to what the stored
coordinates resolve, is left as it is.

### Structured grids

A structured grid places each point anywhere (a polar or spherical run written
in Cartesian coordinates). The cube is the data on the grid's indices, one unit
a cell, and the axes say so (*cell index*); no physical length is claimed.

## Points

Polydata and unstructured grids open as a table: `x`, `y` and `z` of the points,
then each point-data array (a vector as `name_x`, `name_y`, `name_z`). Cell data is a
column only when the file has one value per point. Cell lists are not read.
A binary file's columns are views of the file; compressed ones are decoded when
first used and dropped when the dataset is closed.

## PLUTO `.vtk` output

PLUTO can write its output as `.vtk`: a rectilinear grid (a structured grid for
polar and spherical runs), cell data, one array per variable, in one file
(`data.0061.vtk`) or one file per variable (`rho.0061.vtk`). It opens as a
simulation volume, like a `.dbl` ([PLUTO output](pluto-output.md)):

- the density comes first, the other variables are fields;
- the output number comes from the file name, the time from the file's `TIME`
  field, else from the run's `vtk.out`;
- `definitions.h` (or `pluto.ini`) in the run's folders gives the physical units,
  found the same way as for `.dbl`; a structured grid has cell indices for axes,
  so no length unit is claimed for it;
- the outputs of the run are a series: the time slider steps through the files of
  the folder with the same name and another number, each with its time.

A `.vtk` is taken for PLUTO's when its title says PLUTO, or when its name is
`<name>.NNNN.vtk` beside a `vtk.out`. Any other `.vtk` has no run units and
steps by the number in its name, like any numbered volume.
