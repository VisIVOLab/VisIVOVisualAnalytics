"""VTK files read in place (issue #553). The files are written with the VTK
library's own writers (tests/vtk_fixtures.py), legacy and XML, ASCII, binary and
appended, with and without zlib, and read back through the seams the other
volumes and tables use: the values read are the values written."""
from __future__ import annotations

import base64
import zlib

import numpy as np
import pytest

from tests import vtk_fixtures as vf

pytestmark = pytest.mark.skipif(not vf.available(), reason="the vtk package writes the fixtures")

from app import hdf5_source, vtk_source as vs  # noqa: E402
from app.classify import classify_path  # noqa: E402
from app.physical_units import VALUE, scales  # noqa: E402
from app.point_table import (component_format, open_point_table, particle_dataset_path,  # noqa: E402
                             particle_frame, particle_metadata)
from app.product_cache import file_identity  # noqa: E402
from app.volume_series import volume_series  # noqa: E402
from app.volume_source import (field_dataset_path, field_listing, open_fits, raw_field,  # noqa: E402
                               volume_shape)

NX, NY, NZ = 6, 5, 4
RHO = np.random.default_rng(1).uniform(1, 2, (NZ, NY, NX)).astype(np.float32)
X, Y, Z = np.linspace(0, 6, NX + 1), np.linspace(0, 5, NY + 1), np.linspace(0, 4, NZ + 1)


@pytest.fixture(autouse=True)
def _copies_in_tmp(monkeypatch, tmp_path):
    monkeypatch.setattr(hdf5_source, "copy_dir", lambda: tmp_path / "copies")


def cube(ref) -> np.ndarray:
    raw = raw_field(ref)
    return np.asarray(raw.memmap())


# ── volumes: every way VTK writes a rectilinear grid ─────────────────────────

XML_MODES = [("ascii", False, False), ("binary", False, False), ("binary", True, False),
             ("appended", False, False), ("appended", True, False), ("appended", False, True),
             ("appended", True, True)]


@pytest.mark.parametrize("mode,compress,base64_", XML_MODES)
def test_xml_rectilinear_cell_data_reads_back_in_every_mode(tmp_path, mode, compress, base64_):
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO}, mode=mode,
                                compress=compress, appended_base64=base64_)
    ref = vs.canonical_ref(str(path))
    assert ref == f"{path}::vtk=rho"
    np.testing.assert_array_equal(cube(ref), RHO)
    in_place = mode == "appended" and not compress and not base64_
    assert (raw_field(ref).path == str(path)) is in_place     # only an unpacked run is mapped as it lies


@pytest.mark.parametrize("mode", ["ascii", "binary"])
def test_legacy_rectilinear_reads_back(tmp_path, mode):
    path = vf.write_rectilinear(tmp_path / "g.vtk", X, Y, Z, cell={"rho": RHO, "p": RHO * 2},
                                mode=mode, legacy=True)
    # legacy ASCII is written with six digits
    np.testing.assert_allclose(cube(f"{path}::vtk=p"), RHO * 2,
                               rtol=1e-5 if mode == "ascii" else 1e-6)
    # a binary file is mapped as it lies, big-endian as VTK wrote it
    raw = raw_field(f"{path}::vtk=rho")
    assert (raw.path == str(path)) is (mode == "binary")
    if mode == "binary":
        assert raw.dtype.str == ">f4" and raw.kind == "vtk"


def test_a_file_names_its_first_volume_and_lists_the_rest(tmp_path):
    path = vf.write_rectilinear(tmp_path / "g.vtk", X, Y, Z, cell={"rho": RHO, "p": RHO},
                                vectors={"v": np.stack([RHO, RHO * 2, RHO * 3], -1)}, legacy=True)
    assert vs.canonical_ref(str(path)) == f"{path}::vtk=rho"
    names = [f["name"] for f in field_listing(f"{path}::vtk=p")[0]]
    assert names == ["rho", "p", "v_x", "v_y", "v_z"]
    np.testing.assert_allclose(cube(f"{path}::vtk=v_y"), RHO * 2, rtol=1e-6)   # a component copied
    with pytest.raises(ValueError, match="no volume 'nope'"):
        vs.canonical_ref(f"{path}::vtk=nope")


def test_point_data_has_the_points_of_the_grid_cell_data_its_cells(tmp_path):
    pts = np.random.default_rng(2).normal(size=(NZ + 1, NY + 1, NX + 1)).astype(np.float32)
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"c": RHO}, point={"p": pts})
    assert volume_shape(f"{path}::vtk=c")[0] == (NZ, NY, NX)
    assert volume_shape(f"{path}::vtk=p")[0] == (NZ + 1, NY + 1, NX + 1)
    np.testing.assert_array_equal(cube(f"{path}::vtk=p"), pts)
    fits = open_fits(f"{path}::vtk=p")[0].header
    assert fits["VTKASSO"] == "point" and fits["CRVAL1"] == 0.0 and fits["CDELT1"] == 1.0
    cell = open_fits(f"{path}::vtk=c")[0].header
    assert cell["CRVAL1"] == pytest.approx(0.5)          # the first cell's centre


def test_a_2d_grid_is_an_image_one_plane_deep(tmp_path):
    flat = RHO[:1]
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, np.array([0.0]), cell={"rho": flat})
    assert raw_field(f"{path}::vtk=rho").shape == (1, NY, NX)
    v = classify_path(path)
    assert v["kind"] == "image" and v["opener"] == "dataset"


def test_image_data_places_the_cells_by_origin_and_spacing(tmp_path):
    for legacy, name in ((False, "i.vti"), (True, "i.vtk")):
        path = vf.write_image(tmp_path / name, (NX + 1, NY + 1, NZ + 1), origin=(10, 20, 30),
                              spacing=(0.5, 2.0, 4.0), cell={"rho": RHO}, legacy=legacy)
        ref = vs.canonical_ref(str(path))
        np.testing.assert_array_equal(cube(ref), RHO)
        h = open_fits(ref)[0].header
        assert (h["CRVAL1"], h["CDELT1"]) == (pytest.approx(10.25), pytest.approx(0.5))
        assert (h["CRVAL2"], h["CDELT2"]) == (pytest.approx(21.0), pytest.approx(2.0))
        assert (h["CRVAL3"], h["CDELT3"]) == (pytest.approx(32.0), pytest.approx(4.0))
        assert "VTKRSMP" not in h and h["VTKTYPE"] == "image"


def test_an_extent_that_does_not_start_at_zero_moves_the_origin(tmp_path):
    path = vf.write_image(tmp_path / "i.vti", (3, 3, 3), origin=(0, 0, 0), spacing=(1, 1, 1),
                          cell={"rho": RHO[:2, :2, :2]})
    text = path.read_text(errors="ignore").replace('WholeExtent="0 2 0 2 0 2"',
                                                   'WholeExtent="4 6 0 2 0 2"')
    text = text.replace('Extent="0 2 0 2 0 2"', 'Extent="4 6 0 2 0 2"')
    moved = tmp_path / "moved.vti"
    moved.write_bytes(text.encode("latin-1"))
    assert open_fits(vs.canonical_ref(str(moved)))[0].header["CRVAL1"] == pytest.approx(4.5)


# ── a stretched axis is resampled ────────────────────────────────────────────

def stretched():
    x = np.cumsum(np.r_[0.0, np.linspace(0.5, 2.0, NX)])
    centres = 0.5 * (x[1:] + x[:-1])
    ramp = np.broadcast_to(centres.astype(np.float32) * 3.0 + 1.0, (NZ, NY, NX)).copy()
    return x, centres, ramp


def test_a_non_uniform_axis_is_resampled_linearly_onto_a_uniform_one(tmp_path):
    x, centres, ramp = stretched()
    path = vf.write_rectilinear(tmp_path / "s.vtk", x, Y, Z, cell={"rho": ramp}, legacy=True)
    ref = f"{path}::vtk=rho"
    h = open_fits(ref)[0].header
    assert h["VTKRSMP"] == "x" and h["NAXIS1"] == NX
    assert h["CRVAL1"] == pytest.approx(centres[0])
    assert h["CDELT1"] == pytest.approx((centres[-1] - centres[0]) / (NX - 1))
    out = cube(ref)
    assert out.shape == (NZ, NY, NX)
    # linear data is reproduced exactly by linear interpolation at the new samples
    u = h["CRVAL1"] + h["CDELT1"] * np.arange(NX)
    np.testing.assert_allclose(out[0, 0], u * 3.0 + 1.0, rtol=1e-5)
    assert classify_path(path)["detail"].count("resampled") == 1
    assert raw_field(ref).path != str(path)                 # a copy, not the file


def test_a_decreasing_stretched_axis_is_resampled_in_its_own_direction(tmp_path):
    x = np.array([10.0, 6.0, 3.0, 1.0, 0.0])                  # decreasing, stretched
    centres = 0.5 * (x[1:] + x[:-1])
    ramp = np.broadcast_to((centres * 2.0 + 1.0).astype(np.float32), (NZ, NY, 4)).copy()
    path = vf.write_rectilinear(tmp_path / "d.vtk", x, Y, Z, cell={"rho": ramp}, legacy=True)
    ref = f"{path}::vtk=rho"
    h = open_fits(ref)[0].header
    assert h["CRVAL1"] == pytest.approx(centres[0]) and h["CDELT1"] < 0
    u = h["CRVAL1"] + h["CDELT1"] * np.arange(4)
    np.testing.assert_allclose(cube(ref)[0, 0], u * 2.0 + 1.0, rtol=1e-5)


def test_coordinates_that_neither_rise_nor_fall_are_refused(tmp_path):
    x = np.array([0.0, 1.0, 3.0, 2.0, 5.0])
    path = vf.write_rectilinear(tmp_path / "m.vtk", x, Y, Z,
                                cell={"rho": np.ones((NZ, NY, 4), np.float32)}, legacy=True)
    v = classify_path(path)
    assert v["opener"] == "unsupported" or "increasing or decreasing" in v["detail"]
    with pytest.raises(ValueError, match="increasing or decreasing"):
        raw_field(f"{path}::vtk=rho")


def test_an_ascii_integer_array_is_not_rounded_through_a_float(tmp_path):
    big = 9007199254740993                                      # 2**53 + 1
    text = (f'<VTKFile type="ImageData" byte_order="LittleEndian"><ImageData '
            f'WholeExtent="0 1 0 1 0 1"><Piece Extent="0 1 0 1 0 1"><PointData>'
            f'<DataArray type="Int64" Name="id" format="ascii">{big} 1 2 3 4 5 6 7</DataArray>'
            f'</PointData></Piece></ImageData></VTKFile>')
    path = tmp_path / "ids.vti"
    path.write_text(text)
    assert int(vs.open_file(path).arrays[0].values[0]) == big
    legacy = tmp_path / "ids.vtk"
    legacy.write_text("# vtk DataFile Version 3.0\nids\nASCII\nDATASET STRUCTURED_POINTS\n"
                      "DIMENSIONS 2 2 2\nORIGIN 0 0 0\nSPACING 1 1 1\nPOINT_DATA 8\n"
                      f"SCALARS id long 1\nLOOKUP_TABLE default\n{big} 1 2 3 4 5 6 7\n")
    assert int(vs.open_file(legacy).arrays[0].values[0]) == big


def test_closing_a_volume_dataset_releases_what_its_file_kept_decoded(tmp_path):
    from app.sessions import release_particle_cache
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO}, mode="ascii")
    ref = f"{path}::vtk=rho"
    vs.open_file(path)
    assert any(k[0] == str(path) for k in vs._FILES)
    release_particle_cache({"path": ref, "kind": "cube"}, [{"path": ref, "kind": "cube"}])
    assert any(k[0] == str(path) for k in vs._FILES)          # another window still reads it
    # a dataset whose path only begins like the file's does not keep it
    release_particle_cache({"path": ref, "kind": "cube"},
                           [{"path": str(path) + ".csv", "format": "csv"}])
    assert not any(k[0] == str(path) for k in vs._FILES)
    vs.open_file(path)
    entry = {"path": ref, "kind": "cube"}
    release_particle_cache(entry, [entry])
    assert not any(k[0] == str(path) for k in vs._FILES)


def test_a_uniform_axis_written_in_float32_is_left_alone(tmp_path):
    x = (np.arange(NX + 1) * 0.1 + 1000.0).astype(np.float32)        # float32 noise at 1e-4 of a cell
    path = vf.write_rectilinear(tmp_path / "u.vtk", x.astype(np.float64), Y, Z,
                                cell={"rho": RHO}, legacy=True)
    assert "VTKRSMP" not in open_fits(f"{path}::vtk=rho")[0].header
    assert raw_field(f"{path}::vtk=rho").path == str(path)


def test_resampling_streams_planes_and_matches_the_whole_array_formula(tmp_path):
    # a stretched axis on x and on z, a vector component: the cube is built a plane at a time
    x = np.cumsum(np.r_[0.0, np.linspace(0.5, 2.0, NX)])
    z = np.cumsum(np.r_[0.0, np.linspace(0.3, 1.5, NZ)])
    vec = np.stack([RHO, RHO * 2, RHO * 3], -1)
    path = vf.write_rectilinear(tmp_path / "s.vtr", x, Y, z, vectors={"v": vec})
    out = cube(f"{path}::vtk=v_z")
    cx, cz = 0.5 * (x[1:] + x[:-1]), 0.5 * (z[1:] + z[:-1])
    ux, uz = np.linspace(cx[0], cx[-1], NX), np.linspace(cz[0], cz[-1], NZ)
    want = np.empty_like(out)
    for k, zk in enumerate(uz):
        for j in range(NY):
            plane = [np.interp(ux, cx, (RHO * 3)[i, j]) for i in range(NZ)]
            want[k, j] = [np.interp(zk, cz, [p[m] for p in plane]) for m in range(NX)]
    np.testing.assert_allclose(out, want, rtol=1e-5)


# ── structured grids ─────────────────────────────────────────────────────────

def polar_points():
    r = np.linspace(1, 2, NX + 1)
    ph = np.linspace(0, np.pi, NY + 1)
    zz = np.linspace(0, 1, NZ + 1)
    pts = np.empty((NZ + 1, NY + 1, NX + 1, 3))
    for k in range(NZ + 1):
        for j in range(NY + 1):
            pts[k, j] = np.stack([r * np.cos(ph[j]), r * np.sin(ph[j]), np.full(NX + 1, zz[k])], -1)
    return pts


@pytest.mark.parametrize("legacy", [False, True])
def test_a_structured_grid_is_a_cube_on_its_cell_indices(tmp_path, legacy):
    path = vf.write_structured(tmp_path / ("s.vtk" if legacy else "s.vts"), polar_points(),
                               (NX + 1, NY + 1, NZ + 1), cell={"rho": RHO}, legacy=legacy)
    ref = vs.canonical_ref(str(path))
    np.testing.assert_array_equal(cube(ref), RHO)
    h = open_fits(ref)[0].header
    assert h["VTKGRD"] == "INDEX" and (h["CRVAL1"], h["CDELT1"]) == (1.0, 1.0)
    assert "cell index" in h["CNAME1"]
    assert "axes count cells" in classify_path(path)["detail"]


# ── points ───────────────────────────────────────────────────────────────────

XYZ = np.random.default_rng(4).normal(size=(40, 3)).astype(np.float32)
MASS = np.random.default_rng(5).uniform(1, 2, 40).astype(np.float32)
VEL = np.random.default_rng(6).normal(size=(40, 3)).astype(np.float32)


@pytest.mark.parametrize("unstructured", [False, True])
@pytest.mark.parametrize("legacy,mode,compress,base64_", [
    (True, "binary", False, False), (True, "ascii", False, False),
    (False, "ascii", False, False), (False, "binary", True, False),
    (False, "appended", False, False), (False, "appended", True, True)])
def test_polydata_and_unstructured_points_are_a_table(tmp_path, unstructured, legacy, mode,
                                                      compress, base64_):
    if unstructured and not legacy and mode == "ascii":
        pytest.skip("VTK's own ASCII XML writer crashes on an unstructured grid's cell types; "
                    "the ascii form is written by hand in the test below")
    suffix =".vtk" if legacy else (".vtu" if unstructured else ".vtp")
    path = vf.write_polydata(tmp_path / f"p{suffix}", XYZ, point={"mass": MASS, "vel": VEL},
                             mode=mode, compress=compress, appended_base64=base64_,
                             legacy=legacy, unstructured=unstructured)
    ref = particle_dataset_path(str(path))
    assert ref == (f"{path}::vtk-points=points", "vtk") and component_format(ref[0]) == "vtk"
    table = open_point_table(ref[0])
    assert table.num_rows == 40
    assert table.names == ["x", "y", "z", "mass", "vel_x", "vel_y", "vel_z"]
    tol = 1e-5 if mode == "ascii" else 0
    for k, name in enumerate("xyz"):
        np.testing.assert_allclose(table.columns[name][:], XYZ[:, k], rtol=tol, atol=tol)
    np.testing.assert_allclose(table.columns["mass"][:], MASS, rtol=tol, atol=tol)
    np.testing.assert_allclose(table.columns["vel_y"][np.array([3, 9])], VEL[[3, 9], 1],
                               rtol=tol, atol=tol)
    frame = particle_frame(ref[0])
    assert len(frame) == 40 and "mass" in frame.columns
    assert particle_metadata(ref[0])["snapshot"]["dataset"] == vs.open_file(path).dataset
    assert scales(ref[0]) == {}


def test_an_ascii_xml_unstructured_grid_written_by_hand(tmp_path):
    rows = "\n".join(f"{x:.7g} {y:.7g} {z:.7g}" for x, y, z in XYZ[:5])
    masses = " ".join(f"{m:.7g}" for m in MASS[:5])
    text = f"""<?xml version="1.0"?>
<VTKFile type="UnstructuredGrid" version="1.0" byte_order="LittleEndian">
 <UnstructuredGrid><Piece NumberOfPoints="5" NumberOfCells="0">
  <PointData><DataArray type="Float32" Name="mass" format="ascii">{masses}</DataArray></PointData>
  <Points><DataArray type="Float32" NumberOfComponents="3" format="ascii">{rows}</DataArray></Points>
  <Cells><DataArray type="Int64" Name="connectivity" format="ascii"></DataArray>
   <DataArray type="Int64" Name="offsets" format="ascii"></DataArray>
   <DataArray type="UInt8" Name="types" format="ascii"></DataArray></Cells>
 </Piece></UnstructuredGrid></VTKFile>"""
    path = tmp_path / "hand.vtu"
    path.write_text(text)
    table = open_point_table(vs.table_dataset_path(str(path)))
    assert table.names == ["x", "y", "z", "mass"] and table.num_rows == 5
    np.testing.assert_allclose(table.columns["z"][:], XYZ[:5, 2], rtol=1e-6)
    np.testing.assert_allclose(table.columns["mass"][:], MASS[:5], rtol=1e-6)


def test_a_binary_table_is_mapped_where_it_lies_and_a_closed_one_frees_what_it_decoded(tmp_path):
    big = np.random.default_rng(1).normal(size=(5000, 3)).astype(np.float32)
    legacy = vf.write_polydata(tmp_path / "b.vtk", big, point={"m": big[:, 0]}, legacy=True)
    assert vs.open_file(legacy).points.in_place
    zipped = vf.write_polydata(tmp_path / "z.vtp", big, point={"m": big[:, 0]}, compress=True)
    ref = vs.points_ref(zipped)
    vs.resolve(ref).column("x")                    # decoded once
    freed = vs.release(ref)
    assert freed >= big.nbytes                    # the points array, measured
    assert vs.release(ref) == 0
    np.testing.assert_array_equal(vs.resolve(ref).column("y"), big[:, 1])   # read again after


def test_the_cells_of_a_mesh_are_not_columns_unless_there_is_a_value_per_point(tmp_path):
    import vtk
    from vtk.util.numpy_support import numpy_to_vtk
    grid = vtk.vtkUnstructuredGrid()
    pts = vtk.vtkPoints()
    pts.SetData(numpy_to_vtk(np.array([[0, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 1]], np.float32)))
    grid.SetPoints(pts)
    grid.InsertNextCell(vtk.VTK_TETRA, 4, [0, 1, 2, 3])
    for name, count, owner in (("c", 1, grid.GetCellData()), ("p", 4, grid.GetPointData())):
        a = numpy_to_vtk(np.arange(count, dtype=np.float32))
        a.SetName(name)
        owner.AddArray(a)
    w = vtk.vtkXMLUnstructuredGridWriter()
    w.SetFileName(str(tmp_path / "m.vtu"))
    w.SetInputData(grid)
    w.Write()
    assert vs.resolve(vs.points_ref(tmp_path / "m.vtu")).names == ["x", "y", "z", "p"]


def test_a_grid_is_not_points_and_polydata_is_not_a_volume(tmp_path):
    grid = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO})
    poly = vf.write_polydata(tmp_path / "p.vtp", XYZ)
    assert vs.table_dataset_path(str(grid)) is None and particle_dataset_path(str(grid)) is None
    assert vs.canonical_ref(str(poly), "volume") is None
    assert vs.canonical_ref(str(poly)) == vs.points_ref(poly)
    with pytest.raises(ValueError):
        vs.canonical_ref(f"{poly}::vtk=rho")


# ── what a file that is not read says ────────────────────────────────────────

def test_a_compressor_that_is_not_read_is_named(tmp_path):
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO}, mode="appended")
    text = path.read_bytes().replace(b'<VTKFile ', b'<VTKFile compressor="vtkLZ4DataCompressor" ', 1)
    path.write_bytes(text)
    v = classify_path(path)
    assert v["opener"] == "unsupported" and "LZ4" in v["detail"]


def test_a_truncated_legacy_file_is_refused_not_mapped_short(tmp_path):
    path = vf.write_rectilinear(tmp_path / "g.vtk", X, Y, Z, cell={"rho": RHO}, legacy=True)
    path.write_bytes(path.read_bytes()[:-40])
    v = classify_path(path)
    assert v["opener"] == "unsupported" and "truncated" in v["detail"]


def test_a_text_file_is_not_vtk(tmp_path):
    (tmp_path / "x.csv").write_text("a,b\n1,2\n")
    (tmp_path / "x.vtk").write_text("not a vtk file\n")
    assert vs.looks_vtk(tmp_path / "x.vtk") and not vs.looks_vtk(tmp_path / "x.csv")
    assert classify_path(tmp_path / "x.vtk")["opener"] == "unsupported"
    assert classify_path(tmp_path / "x.csv")["opener"] == "catalogue"


# ── identity, pyramid ────────────────────────────────────────────────────────

def test_the_identity_is_the_file_version_and_the_reference(tmp_path):
    path = vf.write_rectilinear(tmp_path / "g.vtk", X, Y, Z, cell={"rho": RHO, "p": RHO}, legacy=True)
    a, b = file_identity(f"{path}::vtk=rho"), file_identity(f"{path}::vtk=p")
    assert a and a != b
    vf.write_rectilinear(path, X, Y, Z, cell={"rho": RHO * 2, "p": RHO}, legacy=True)
    assert file_identity(f"{path}::vtk=rho") != a


def test_the_pyramid_and_readers_take_it_as_the_same_cube_as_fits(tmp_path, monkeypatch):
    from astropy.io import fits

    from app.brick_pyramid import BrickPyramid, StalePyramid, build_pyramid, default_pyramid_path
    from app.compute.moment import _mapped_cube
    from app.volume_source import field_file

    monkeypatch.setenv("VISIVO_PYRAMID_DIR", str(tmp_path / "pyr"))
    big = np.random.default_rng(5).normal(size=(12, 18, 20)).astype(np.float32)
    path = vf.write_rectilinear(tmp_path / "big.vtk", np.arange(21.0), np.arange(19.0),
                                np.arange(13.0), cell={"rho": big, "p": big}, legacy=True)
    ref, other = f"{path}::vtk=rho", f"{path}::vtk=p"
    assert default_pyramid_path(ref, 0) != default_pyramid_path(other, 0)
    cube_fits = tmp_path / "cube.fits"
    fits.PrimaryHDU(big).writeto(cube_fits)
    a = build_pyramid(ref, tmp_path / "v.pyr.h5", hdu=0, brick=8)
    b = build_pyramid(cube_fits, tmp_path / "f.pyr.h5", brick=8)
    with BrickPyramid(a, source=ref) as pa, BrickPyramid(b, source=cube_fits) as pb:
        assert pa.levels == pb.levels
        for k in range(pa.levels):
            np.testing.assert_array_equal(pa._h5[f"level{k}/data"][...], pb._h5[f"level{k}/data"][...])
    st = __import__("pathlib").Path(field_file(ref)).stat()
    np.testing.assert_array_equal(_mapped_cube(ref, 0, (st.st_size, st.st_mtime_ns)), big)
    vf.write_rectilinear(path, np.arange(21.0), np.arange(19.0), np.arange(13.0),
                         cell={"rho": big * 2, "p": big}, legacy=True)
    with pytest.raises(StalePyramid):
        BrickPyramid(a, source=ref)


# ── PLUTO ────────────────────────────────────────────────────────────────────

def pluto_run(tmp_path, count=3, title="PLUTO 4.4 VTK Data", fields=True):
    run = tmp_path / "run"
    (run / "out").mkdir(parents=True)
    (run / "definitions.h").write_text("#define UNIT_DENSITY 1.67e-24\n#define UNIT_LENGTH 3.0e18\n"
                                       "#define UNIT_VELOCITY 1.0e5\n")
    lines = []
    for n in range(count):
        vf.write_rectilinear(run / "out" / f"data.{n:04d}.vtk", X, Y, Z,
                             cell={"rho": RHO * (n + 1), "prs": RHO},
                             vectors={"vel": np.stack([RHO, RHO, RHO], -1)}, legacy=True,
                             title=title, time=0.5 * n if fields else None)
        lines.append(f"{n} {0.5 * n + 100} 0.01 {n * 10} single_file big rho prs vel")
    (run / "out" / "vtk.out").write_text("\n".join(lines) + "\n")
    return run / "out"


def test_a_pluto_vtk_is_a_simulation_volume_with_the_runs_units(tmp_path):
    out = pluto_run(tmp_path)
    ref = vs.canonical_ref(str(out / "data.0001.vtk"))
    assert ref.endswith("::vtk=rho")                        # the density first
    np.testing.assert_array_equal(cube(ref), RHO * 2)
    h = open_fits(ref)[0].header
    assert (h["PLUTONUM"], h["PLUTOTIM"], h["PLUTOVAR"]) == (1, 0.5, "rho")
    s = scales(ref)
    assert s[VALUE]["factor"] == pytest.approx(1.67e-24) and s[VALUE]["unit"] == "g/cm^3"
    assert s["x"]["factor"] == pytest.approx(3.0e18)
    assert "a PLUTO output, number 1" in classify_path(out / "data.0001.vtk")["detail"]


def test_the_time_comes_from_the_file_then_from_vtk_out(tmp_path):
    out = pluto_run(tmp_path, fields=False)
    h = open_fits(f"{out / 'data.0002.vtk'}::vtk=rho")[0].header
    assert h["PLUTOTIM"] == 101.0                           # the run's vtk.out, output 2
    assert vs.output_number(out / "data.0002.vtk") == 2 and vs.output_number(out / "x.vtk") is None


def test_the_outputs_of_a_pluto_run_are_a_series_with_their_times(tmp_path):
    out = pluto_run(tmp_path, count=4)
    series = volume_series(f"{out / 'data.0002.vtk'}::vtk=prs")
    assert series["kind"] == "pluto" and series["numbers"] == [0, 1, 2, 3]
    assert series["times"] == [0.0, 0.5, 1.0, 1.5] and series["index"] == 2
    assert all(p.endswith("::vtk=prs") for p in series["paths"])
    assert volume_series(f"{out / 'data.0002.vtk'}::vtk=prs", lambda p: "0003" not in p)["numbers"] == [0, 1, 2]


def test_a_structured_pluto_grid_has_no_physical_coordinates(tmp_path):
    run = tmp_path / "polar"
    run.mkdir()
    (run / "definitions.h").write_text("#define UNIT_LENGTH 3.0e18\n#define UNIT_DENSITY 1e-24\n")
    (run / "vtk.out").write_text("0 0.0 0.01 0 single_file big rho\n")   # what makes it PLUTO's
    path = vf.write_structured(run / "data.0000.vtk", polar_points(), (NX + 1, NY + 1, NZ + 1),
                               cell={"rho": RHO}, legacy=True)
    s = scales(f"{path}::vtk=rho")
    assert s[VALUE]["unit"] == "g/cm^3" and "x" not in s     # cell indices carry no length


def test_a_vtk_that_is_not_pluto_has_the_numbered_series_of_any_volume(tmp_path):
    for n in (1, 2, 3):
        vf.write_rectilinear(tmp_path / f"snap_{n:03d}.vtk", X, Y, Z, cell={"rho": RHO}, legacy=True)
    series = volume_series(f"{tmp_path / 'snap_002.vtk'}::vtk=rho")
    assert series["kind"] == "files" and series["numbers"] == [1, 2, 3] and series["index"] == 1
    assert not vs.is_pluto(vs.open_file(tmp_path / "snap_002.vtk"))
    assert scales(f"{tmp_path / 'snap_002.vtk'}::vtk=rho") == {}


# ── routes ───────────────────────────────────────────────────────────────────

async def _post(client, headers, route, body):
    return (await client.post(route, json=body, headers=headers)).json()


@pytest.mark.asyncio
async def test_a_pluto_vtk_opens_slices_and_steps(client, auth_headers, tmp_path):
    out = pluto_run(tmp_path)
    path = str(out / "data.0001.vtk")
    v = await _post(client, auth_headers, "/v1/files/classify", {"path": path})
    assert v["valid"] and (v["kind"], v["opener"]) == ("cube", "dataset")
    body = await _post(client, auth_headers, "/v1/datasets/open", {"path": path})
    assert body["valid"], body["error"]
    assert body["kind"] == "cube" and body["field_name"] == "rho" and body["simulation_volume"]
    assert [f["name"] for f in body["fields"]][:2] == ["rho", "prs"]
    headers = {**auth_headers, "X-Visivo-Session": body["session_id"]}
    sl = await _post(client, headers, "/v1/cube/slice",
                     {"dataset_id": body["dataset_id"], "axis": "z", "index": 1})
    assert sl["valid"], sl["error"]
    raw = base64.b64decode(sl["data_base64"])
    if sl.get("compression") == "qt-zlib":
        raw = zlib.decompress(raw[4:])
    plane = np.frombuffer(raw, dtype=np.float32).reshape(sl["height"], sl["width"])
    np.testing.assert_allclose(plane, (RHO * 2)[1], rtol=1e-6)
    ref = await _post(client, auth_headers, "/v1/files/classify", {"path": f"{path}::vtk=prs"})
    assert ref["valid"] and ref["kind"] == "cube"
    again = await _post(client, auth_headers, "/v1/datasets/open", {"path": f"{path}::vtk=prs"})
    assert again["valid"] and again["field_name"] == "prs"
    refused = await _post(client, auth_headers, "/v1/datasets/open",
                          {"path": path, "byte_order": "big"})
    assert not refused["valid"] and "byte_order" in refused["error"]


@pytest.mark.asyncio
async def test_points_open_through_the_particle_routes(client, auth_headers, tmp_path):
    path = vf.write_polydata(tmp_path / "p.vtp", XYZ, point={"mass": MASS})
    v = await _post(client, auth_headers, "/v1/files/classify", {"path": str(path)})
    assert (v["kind"], v["opener"]) == ("particles", "catalogue")
    assert v["open_path"] == f"{path}::vtk-points=points"
    cat = await _post(client, auth_headers, "/v1/catalogue/open",
                      {"path": str(path), "format": "csv"})
    assert cat["valid"], cat["error"]
    assert (cat["format"], cat["num_rows"]) == ("vtk", 40)
    headers = {**auth_headers, "X-Visivo-Session": cat["session_id"]}
    info = await _post(client, headers, "/v1/points/info", {"dataset_id": cat["dataset_id"]})
    assert info["valid"] and info["num_rows"] == 40
    s = await client.post("/v1/points/sample_bin", headers=headers,
                          json={"dataset_id": cat["dataset_id"], "max_points": 20, "x": "x",
                                "y": "y", "z": "z", "color_field": "mass"})
    assert s.status_code == 200 and len(s.content) > 0
    closed = await client.delete(f"/v1/datasets/{cat['dataset_id']}", headers=headers)
    assert closed.json()["closed"]
    grid = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO})
    refused = await _post(client, auth_headers, "/v1/catalogue/open",
                          {"path": str(grid), "format": "csv"})
    assert not refused["valid"]


def test_the_preview_says_what_the_file_holds(tmp_path):
    from app.file_preview import preview_path
    path = vf.write_rectilinear(tmp_path / "g.vtk", X, Y, Z, cell={"rho": RHO}, legacy=True,
                                title="PLUTO 4.4 VTK Data", time=2.5)
    p = preview_path(path)
    assert p["format"] == "VTK legacy rectilinear grid" and "cell data: rho" in p["text"]
    assert "field: TIME = 2.5" in p["text"] and "title: PLUTO 4.4 VTK Data" in p["text"]
    xml = vf.write_polydata(tmp_path / "p.vtp", XYZ, point={"mass": MASS})
    assert preview_path(xml)["format"] == "VTK xml polydata"


# ── hostile files (review of #727) ───────────────────────────────────────────

def _appended_vti(path, dims, body: bytes, compressed=True, point=True):
    """A one-array ImageData whose appended data is ``body``, byte for byte: the
    headers a real writer would have written are the test's to write wrong."""
    nx, ny, nz = dims
    comp = ' compressor="vtkZLibDataCompressor"' if compressed else ""
    extent = f"0 {nx - 1} 0 {ny - 1} 0 {nz - 1}"
    where, other = ("PointData", "CellData") if point else ("CellData", "PointData")
    head = (f'<?xml version="1.0"?>\n<VTKFile type="ImageData" version="1.0" '
            f'byte_order="LittleEndian" header_type="UInt32"{comp}>\n'
            f'<ImageData WholeExtent="{extent}" Origin="0 0 0" Spacing="1 1 1">'
            f'<Piece Extent="{extent}"><{where}><DataArray type="Float32" Name="rho" '
            f'format="appended" offset="0"/></{where}><{other}/></Piece></ImageData>\n'
            '<AppendedData encoding="raw">\n_')
    path.write_bytes(head.encode() + body + b"\n</AppendedData>\n</VTKFile>\n")
    return path


def _block_header(size, last, sizes):
    import struct
    return struct.pack("<3I", len(sizes), size, last) + struct.pack(f"<{len(sizes)}I", *sizes)


def _detail(path) -> str:
    v = classify_path(path)
    assert v["opener"] == "unsupported", v
    return v["detail"]


def test_a_header_that_inflates_to_more_than_the_grid_holds_is_refused_at_parse(tmp_path):
    packed = zlib.compress(bytes(64 << 20))              # 64 MiB of zeros in ~64 KB
    body = _block_header(64 << 20, 0, [len(packed)]) + packed
    path = _appended_vti(tmp_path / "bomb.vti", (4, 4, 4), body)    # the grid holds 256 bytes
    assert path.stat().st_size < 1 << 20
    assert "more than the" in _detail(path)


def test_a_block_that_inflates_beyond_its_declared_size_is_cut_short_and_refused(tmp_path):
    import tracemalloc
    packed = zlib.compress(bytes(64 << 20))
    body = _block_header(256, 0, [len(packed)]) + packed   # honest header, a lying block
    path = _appended_vti(tmp_path / "bomb2.vti", (4, 4, 4), body)
    parsed = vs.open_file(path)                          # the header is within the grid: parses
    tracemalloc.start()
    try:
        with pytest.raises(ValueError, match="could need|does not inflate"):
            parsed.values(parsed.arrays[0])
        peak = tracemalloc.get_traced_memory()[1]
    finally:
        tracemalloc.stop()
    assert peak < 4 << 20                                # never the 64 MiB it holds


def test_a_block_count_that_cannot_be_in_the_file_is_refused_before_it_is_read(tmp_path):
    import struct
    path = _appended_vti(tmp_path / "many.vti", (4, 4, 4), struct.pack("<3I", 2**31 - 1, 8, 0))
    assert "does not fit" in _detail(path)


def test_a_block_cannot_inflate_to_more_than_zlib_can_expand_it(tmp_path):
    packed = zlib.compress(b"x")                         # ~9 bytes
    body = _block_header(4_000_000, 0, [len(packed)]) + packed
    path = _appended_vti(tmp_path / "ratio.vti", (101, 101, 101), body)    # holds 4 MB: header fits
    parsed = vs.open_file(path)
    with pytest.raises(ValueError, match="cannot inflate"):
        parsed.values(parsed.arrays[0])


def test_an_inline_compressed_array_is_bounded_like_an_appended_one(tmp_path):
    import struct
    packed = zlib.compress(bytes(8 << 20))
    head = struct.pack("<3I", 1, 8 << 20, 0) + struct.pack("<1I", len(packed))
    text = (base64.b64encode(head) + base64.b64encode(packed)).decode()
    path = tmp_path / "inline.vti"
    path.write_text(
        '<VTKFile type="ImageData" version="1.0" byte_order="LittleEndian" '
        'header_type="UInt32" compressor="vtkZLibDataCompressor"><ImageData WholeExtent="0 3 0 3 0 3" '
        'Origin="0 0 0" Spacing="1 1 1"><Piece Extent="0 3 0 3 0 3"><PointData>'
        f'<DataArray type="Float32" Name="rho" format="binary">{text}</DataArray></PointData>'
        '</Piece></ImageData></VTKFile>')
    assert "more than the" in _detail(path)


def test_a_decoded_array_that_does_not_fit_in_free_memory_is_refused_not_decoded(tmp_path,
                                                                                monkeypatch):
    from app import node_status
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO}, mode="appended",
                                compress=True)
    ref = vs.canonical_ref(str(path))
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 100)
    with pytest.raises(MemoryError, match="decoded whole"):
        vs.volume_placement(ref)                          # the copy decodes the array
    parsed = vs.open_file(path)
    with pytest.raises(MemoryError):
        parsed.values(parsed.arrays[0])
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 1 << 30)
    np.testing.assert_array_equal(cube(ref), RHO)         # room: read as always


def test_an_uncompressed_appended_array_that_runs_past_the_file_is_refused_at_parse(tmp_path):
    path = vf.write_image(tmp_path / "g.vti", (NX, NY, NZ), point={"rho": RHO}, mode="appended")
    data = path.read_bytes()
    path.write_bytes(data[:len(data) - 200])             # the last array is cut short
    assert "truncated" in _detail(path)


def test_a_zero_component_count_is_a_damaged_file_not_a_crash(tmp_path):
    path = tmp_path / "zero.vtu"
    path.write_text('<VTKFile type="UnstructuredGrid" version="1.0" byte_order="LittleEndian">'
                    '<UnstructuredGrid><Piece NumberOfPoints="2" NumberOfCells="0"><Points>'
                    '<DataArray type="Float32" NumberOfComponents="0" format="ascii">1 2 3 4 5 6'
                    '</DataArray></Points></Piece></UnstructuredGrid></VTKFile>')
    with pytest.raises(ValueError, match="0 components"):
        vs.open_file(path)
    assert "0 components" in _detail(path)


@pytest.mark.parametrize("text", [
    "DATASET STRUCTURED_POINTS\nDIMENSIONS 3\n",                       # a short line
    "DATASET POLYDATA\nPOINTS\n",
    "DATASET POLYDATA\nPOINTS x float\n",
    "DATASET STRUCTURED_POINTS\nDIMENSIONS 2 2 2\nCELL_DATA 8\nSCALARS a float 0\n"
    "LOOKUP_TABLE default\n1\n",
    "DATASET STRUCTURED_POINTS\nDIMENSIONS 2 2 2\nPOINT_DATA -8\nSCALARS a float\n"
    "LOOKUP_TABLE default\n",
])
def test_a_legacy_header_that_does_not_parse_is_a_value_error(tmp_path, text):
    path = tmp_path / "bad.vtk"
    path.write_bytes(("# vtk DataFile Version 3.0\ntitle\nASCII\n" + text).encode())
    with pytest.raises(ValueError):
        vs.open_file(path)


@pytest.mark.parametrize("mode", ["BINARY", "ASCII"])
def test_a_negative_count_in_a_legacy_file_is_refused_not_a_seek_error(tmp_path, mode):
    path = tmp_path / "neg.vtk"
    path.write_bytes((f"# vtk DataFile Version 3.0\ntitle\n{mode}\nDATASET POLYDATA\n"
                      "POINTS -5 float\n").encode() + bytes(64))
    with pytest.raises(ValueError, match="negative|components and"):
        vs.open_file(path)
    assert "not found" not in _detail(path).lower()            # not "file not found"


def test_appended_data_is_found_wherever_it_begins(tmp_path):
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO}, mode="appended")
    data = path.read_bytes()
    cut = data.index(b"<AppendedData")
    padded = tmp_path / "padded.vtr"
    padded.write_bytes(data[:cut] + b"<!--" + b"x" * (3 << 20) + b"-->\n" + data[cut:])
    assert padded.stat().st_size > (3 << 20)
    np.testing.assert_array_equal(cube(vs.canonical_ref(str(padded))), RHO)


@pytest.mark.parametrize("chunk", [7, 13, 64])
def test_the_appended_tag_is_found_across_any_chunk_boundary(tmp_path, monkeypatch, chunk):
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO}, mode="appended")
    monkeypatch.setattr(vs, "CHUNK", chunk)
    np.testing.assert_array_equal(cube(vs.canonical_ref(str(path))), RHO)
    ascii_ = vf.write_rectilinear(tmp_path / "a.vtr", X, Y, Z, cell={"rho": RHO}, mode="ascii")
    np.testing.assert_allclose(cube(vs.canonical_ref(str(ascii_))), RHO, rtol=1e-6)


def test_points_with_two_components_are_refused_not_reshaped_wrong(tmp_path):
    path = tmp_path / "flat.vtp"
    path.write_text('<VTKFile type="PolyData" version="1.0" byte_order="LittleEndian"><PolyData>'
                    '<Piece NumberOfPoints="2" NumberOfVerts="0" NumberOfLines="0" '
                    'NumberOfStrips="0" NumberOfPolys="0"><Points><DataArray type="Float32" '
                    'NumberOfComponents="2" format="ascii">1 2 3 4</DataArray></Points></Piece>'
                    '</PolyData></VTKFile>')
    with pytest.raises(ValueError, match="2 components, not 3"):
        vs.open_file(path)
    assert "not 3" in _detail(path)


def test_a_zero_sized_block_is_refused_not_read_as_unlimited(tmp_path, monkeypatch):
    import tracemalloc
    monkeypatch.setattr(vs, "CHUNK", 1 << 16)             # the 8 MiB read buffer is not the subject
    packed = zlib.compress(bytes(16 << 20))
    body = _block_header(0, 0, [len(packed)]) + packed            # size 0: "no limit" to zlib
    path = _appended_vti(tmp_path / "zero.vti", (4, 4, 4), body)
    tracemalloc.start()
    try:
        assert "not one a writer produces" in _detail(path)
        peak = tracemalloc.get_traced_memory()[1]
    finally:
        tracemalloc.stop()
    assert peak < 4 << 20


def test_an_inline_array_is_not_decoded_when_it_does_not_fit_in_free_memory(tmp_path,
                                                                           monkeypatch):
    import struct
    from app import node_status
    raw = bytes(1 << 20)                                  # 1 MiB: the grid holds it
    packed = zlib.compress(raw)
    head = struct.pack("<3I", 1, len(raw), 0) + struct.pack("<1I", len(packed))
    text = (base64.b64encode(head) + base64.b64encode(packed)).decode()
    path = tmp_path / "inline.vti"
    path.write_text(
        '<VTKFile type="ImageData" version="1.0" byte_order="LittleEndian" '
        'header_type="UInt32" compressor="vtkZLibDataCompressor"><ImageData '
        'WholeExtent="0 63 0 63 0 63" Origin="0 0 0" Spacing="1 1 1"><Piece '
        'Extent="0 63 0 63 0 63"><PointData>'
        f'<DataArray type="Float32" Name="rho" format="binary">{text}</DataArray></PointData>'
        '</Piece></ImageData></VTKFile>')
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 100)
    with pytest.raises(vs.TooLargeToDecode):
        vs.open_file(path)
    assert "decoded whole" in _detail(path)               # a message, not a server error


def test_compressed_coordinates_that_do_not_fit_are_a_readable_verdict(tmp_path, monkeypatch):
    from app import node_status
    path = vf.write_rectilinear(tmp_path / "g.vtr", X, Y, Z, cell={"rho": RHO}, mode="binary",
                                compress=True)
    monkeypatch.setattr(node_status, "available_memory_bytes", lambda: 10)
    assert "decoded whole" in _detail(path)


def test_a_block_that_states_a_huge_compressed_size_is_refused_before_it_is_read(tmp_path,
                                                                                  monkeypatch):
    import tracemalloc
    monkeypatch.setattr(vs, "CHUNK", 1 << 16)
    n = 32 << 20                                          # compressed bytes the header claims
    path = _appended_vti(tmp_path / "sparse.vti", (4, 4, 4), _block_header(256, 0, [n]))
    with open(path, "r+b") as fh:
        fh.truncate(path.stat().st_size + n)              # a sparse file: the bytes exist
    parsed = vs.open_file(path)
    tracemalloc.start()
    try:
        with pytest.raises(ValueError, match="could need"):
            parsed.values(parsed.arrays[0])
        peak = tracemalloc.get_traced_memory()[1]
    finally:
        tracemalloc.stop()
    assert peak < 4 << 20
