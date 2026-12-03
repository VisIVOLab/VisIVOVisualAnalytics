"""Writers of small VTK files for the tests (issue #553), made with the VTK
library's own writers so that what app/vtk_source.py reads is what VTK writes.

Run as a script it writes a PLUTO-style output into a folder, to open in the
app::

    python vtk_fixtures.py /tmp/vtk-demo
"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np

_module = None


def _vtk():
    global _module
    if _module is None:
        import vtk as _v
        _module = _v
    return _module


def available() -> bool:
    try:
        _vtk()
        return True
    except ImportError:
        return False


def _array(name, values, ncomp=1):
    from vtk.util.numpy_support import numpy_to_vtk
    values = np.ascontiguousarray(values)
    if ncomp > 1:
        values = values.reshape(-1, ncomp)         # numpy_to_vtk reads (tuples, components)
    arr = numpy_to_vtk(values, deep=True)
    arr.SetName(name)
    return arr


def _configure(writer, mode, compress, appended_base64):
    """``mode``: "ascii" | "binary" | "appended"; ``compress``: zlib or none."""
    if hasattr(writer, "SetDataMode"):
        {"ascii": writer.SetDataModeToAscii, "binary": writer.SetDataModeToBinary,
         "appended": writer.SetDataModeToAppended}[mode]()
        if compress:
            writer.SetCompressorTypeToZLib()
        else:
            writer.SetCompressorTypeToNone()
        writer.SetEncodeAppendedData(bool(appended_base64))
    elif mode == "ascii":
        writer.SetFileTypeToASCII()
    else:
        writer.SetFileTypeToBinary()


def _write(writer, path, data, mode, compress, appended_base64):
    writer.SetFileName(str(path))
    writer.SetInputData(data)
    _configure(writer, mode, compress, appended_base64)
    assert writer.Write() == 1
    return Path(path)


def write_rectilinear(path, x, y, z, cell=None, point=None, vectors=None, mode="binary",
                      compress=False, appended_base64=False, legacy=False, title="test",
                      time=None):
    """A rectilinear grid. ``x``, ``y``, ``z`` are POINT coordinates; ``cell``
    and ``point`` map a name to an array of shape (nz, ny, nx) (cells: one less
    than the points per axis); ``vectors`` maps a name to (nz, ny, nx, 3) cell
    data. ``time`` is written as the field array ``TIME``, as PLUTO does."""
    v = _vtk()
    grid = v.vtkRectilinearGrid()
    grid.SetDimensions(len(x), len(y), len(z))
    grid.SetXCoordinates(_array("x", np.asarray(x, np.float64)))
    grid.SetYCoordinates(_array("y", np.asarray(y, np.float64)))
    grid.SetZCoordinates(_array("z", np.asarray(z, np.float64)))
    for name, a in (cell or {}).items():
        grid.GetCellData().AddArray(_array(name, np.asarray(a).ravel()))
    for name, a in (point or {}).items():
        grid.GetPointData().AddArray(_array(name, np.asarray(a).ravel()))
    for name, a in (vectors or {}).items():
        grid.GetCellData().AddArray(_array(name, np.asarray(a).reshape(-1, 3), 3))
    if time is not None:
        grid.GetFieldData().AddArray(_array("TIME", np.array([time], np.float64)))
    if legacy:
        w = v.vtkRectilinearGridWriter()
        w.SetHeader(title)
    else:
        w = v.vtkXMLRectilinearGridWriter()
    return _write(w, path, grid, mode, compress, appended_base64)


def write_image(path, dims, origin=(0, 0, 0), spacing=(1, 1, 1), cell=None, point=None,
                mode="binary", compress=False, appended_base64=False, legacy=False):
    v = _vtk()
    img = v.vtkImageData()
    img.SetDimensions(*dims)
    img.SetOrigin(*origin)
    img.SetSpacing(*spacing)
    for name, a in (cell or {}).items():
        img.GetCellData().AddArray(_array(name, np.asarray(a).ravel()))
    for name, a in (point or {}).items():
        img.GetPointData().AddArray(_array(name, np.asarray(a).ravel()))
    w = v.vtkStructuredPointsWriter() if legacy else v.vtkXMLImageDataWriter()
    return _write(w, path, img, mode, compress, appended_base64)


def write_structured(path, points, dims, cell=None, mode="binary", compress=False,
                     appended_base64=False, legacy=False):
    """``points``: (nz, ny, nx, 3) positions; ``dims`` (nx, ny, nz) points."""
    v = _vtk()
    grid = v.vtkStructuredGrid()
    grid.SetDimensions(*dims)
    pts = v.vtkPoints()
    pts.SetData(_array("pts", np.asarray(points, np.float64).reshape(-1, 3), 3))
    grid.SetPoints(pts)
    for name, a in (cell or {}).items():
        grid.GetCellData().AddArray(_array(name, np.asarray(a).ravel()))
    w = v.vtkStructuredGridWriter() if legacy else v.vtkXMLStructuredGridWriter()
    return _write(w, path, grid, mode, compress, appended_base64)


def write_polydata(path, xyz, point=None, mode="binary", compress=False,
                   appended_base64=False, legacy=False, unstructured=False):
    """Vertices at ``xyz`` (n, 3) with point arrays ``point`` (n,) or (n, k)."""
    if unstructured and not legacy and mode == "ascii":
        # VTK's ASCII XML writer segfaults on an unstructured grid's cell arrays
        # (vtkXMLWriter::WriteAsciiData); never call it. Write the text by hand.
        raise ValueError("an ASCII .vtu is not written with VTK's writer: it crashes")
    v = _vtk()
    n = len(xyz)
    pts = v.vtkPoints()
    pts.SetData(_array("pts", np.asarray(xyz, np.float32).reshape(-1, 3), 3))
    ds = v.vtkUnstructuredGrid() if unstructured else v.vtkPolyData()
    ds.SetPoints(pts)
    cells = v.vtkCellArray()
    for i in range(n):
        cells.InsertNextCell(1)
        cells.InsertCellPoint(i)
    if unstructured:
        ds.SetCells(v.VTK_VERTEX, cells)
    else:
        ds.SetVerts(cells)
    for name, a in (point or {}).items():
        a = np.asarray(a)
        ds.GetPointData().AddArray(_array(name, a, a.shape[1] if a.ndim > 1 else 1))
    if legacy:
        w = v.vtkUnstructuredGridWriter() if unstructured else v.vtkPolyDataWriter()
    else:
        w = v.vtkXMLUnstructuredGridWriter() if unstructured else v.vtkXMLPolyDataWriter()
    return _write(w, path, ds, mode, compress, appended_base64)


if __name__ == "__main__":
    target = Path(sys.argv[1] if len(sys.argv) > 1 else "vtk-demo")
    target.mkdir(parents=True, exist_ok=True)
    nx, ny, nz = 24, 20, 16
    x = np.cumsum(np.r_[0, np.linspace(0.5, 2.0, nx)])        # a stretched axis
    y = np.linspace(0, 1, ny + 1)
    z = np.linspace(0, 1, nz + 1)
    zz, yy, xx = np.meshgrid(0.5 * (z[1:] + z[:-1]), 0.5 * (y[1:] + y[:-1]),
                             0.5 * (x[1:] + x[:-1]), indexing="ij")
    rho = (1 + np.exp(-((xx - xx.mean()) ** 2 + (yy - 0.5) ** 2 + (zz - 0.5) ** 2) * 4)).astype(np.float32)
    vel = np.stack([xx * 0, yy - 0.5, 0.5 - zz], axis=-1).astype(np.float32)
    out = write_rectilinear(target / "data.0000.vtk", x, y, z, cell={"rho": rho, "prs": rho ** 1.4},
                            vectors={"vel": vel}, legacy=True, title="PLUTO 4.4 VTK Data",
                            time=0.25)
    print("wrote", out)
