"""Regressions found reviewing the #553 readers: a companion file the data roots
do not allow, a rewrite that keeps size and mtime, a species left in memory, a
point and a cell array of one name, and an ASCII order beyond 2**53."""
from __future__ import annotations

import os

import numpy as np

from app import tipsy_snapshot as ts
from app import vtk_source as vs
from app import xml_table as xt
from app.product_cache import file_identity
from tests.test_xml_table import index
from tests.tipsy_fixtures import GAS, make_particles, write_tipsy

ASCII_VTK = ("# vtk DataFile Version 3.0\nexample\nASCII\nDATASET STRUCTURED_POINTS\n"
             "DIMENSIONS 2 2 2\nPOINT_DATA 8\nSCALARS rho float\nLOOKUP_TABLE default\n"
             "{point}\nCELL_DATA 1\nSCALARS rho float\nLOOKUP_TABLE default\n9\n")


def test_a_vtk_out_that_leads_elsewhere_is_not_the_runs_companion(tmp_path):
    inside, outside = tmp_path / "run", tmp_path / "private"
    inside.mkdir()
    outside.mkdir()
    (outside / "vtk.out").write_text("0 123.5 0.1 1 single_file big rho\n")
    (inside / "vtk.out").symlink_to(outside / "vtk.out")
    assert vs._vtk_out(inside / "data.0000.vtk") is None
    (inside / "vtk.out").unlink()
    (inside / "vtk.out").write_text("0 1.0 0.1 1 single_file big rho\n")
    assert vs._vtk_out(inside / "data.0000.vtk") is not None


def test_a_rewrite_that_keeps_size_and_mtime_is_read_again(tmp_path):
    p = tmp_path / "a.vtk"
    p.write_text(ASCII_VTK.format(point="1 1 1 1 1 1 1 1"))
    st = p.stat()
    before = file_identity(str(p) + "::vtk=rho")
    assert vs.open_file(p).arrays[0].values.tolist() == [1.0] * 8
    p.write_text(ASCII_VTK.format(point="2 2 2 2 2 2 2 2"))
    os.utime(p, ns=(st.st_atime_ns, st.st_mtime_ns))
    assert file_identity(str(p) + "::vtk=rho") != before
    assert vs.open_file(p).arrays[0].values.tolist() == [2.0] * 8


def test_a_point_and_a_cell_array_of_one_name_have_their_own_fields(tmp_path):
    p = tmp_path / "a.vtk"
    p.write_text(ASCII_VTK.format(point="1 1 1 1 1 1 1 1"))
    names = [f.name for f in vs.fields(vs.open_file(p))]
    assert names == ["rho", "rho_cell"]
    assert vs._find(vs.open_file(p), "rho_cell")[0].assoc == "cell"


def test_closing_the_last_dataset_of_an_xml_table_frees_every_species(tmp_path):
    from app.sessions import release_particle_cache
    (tmp_path / "d.bin").write_bytes(np.arange(4, dtype="<f4").tobytes())
    xml = tmp_path / "s.xml"
    xml.write_text(index([(s, 4, "x", 4, "float", 0, 0, "binary", "d.bin", "little", 1)
                          for s in ("gas", "star")]))
    gas, star = (xt.resolve(xt.xml_ref(xml, s)) for s in ("gas", "star"))
    gas.column("x")
    star.column("x")
    assert gas._maps and star._maps
    ge, se = ({"path": xt.xml_ref(xml, s), "format": "xmltable"} for s in ("gas", "star"))
    release_particle_cache(ge, [se])            # another species still open: kept
    assert gas._maps and star._maps
    release_particle_cache(se, [])              # the last one: all go
    assert not gas._maps and not star._maps


def test_an_ascii_particle_order_stays_exact_beyond_two_to_the_53(tmp_path):
    snap = write_tipsy(tmp_path / "snap", gas=make_particles(2, GAS, 1))
    with open(str(snap) + ".iord", "w") as fh:
        fh.write("2\n9007199254740993\n9007199254740994\n")
    c = ts.resolve(ts.tipsy_ref(snap, "gas"))
    assert c.column_dtype("iord") == np.dtype("i8")
    assert [int(x) for x in c.column("iord")] == [9007199254740993, 9007199254740994]


def test_a_generated_field_name_never_collides_with_a_real_one(tmp_path):
    p = tmp_path / "a.vtk"
    p.write_text("# vtk DataFile Version 3.0\nexample\nASCII\nDATASET STRUCTURED_POINTS\n"
                 "DIMENSIONS 2 2 2\nPOINT_DATA 8\n"
                 + "".join(f"SCALARS {n} float\nLOOKUP_TABLE default\n1 1 1 1 1 1 1 1\n"
                           for n in ("rho", "rho_cell"))
                 + "CELL_DATA 1\nSCALARS rho float\nLOOKUP_TABLE default\n9\n")
    fields = vs.fields(vs.open_file(p))
    names = [f.name for f in fields]
    assert len(set(names)) == 3 and names[:2] == ["rho", "rho_cell"]
    assert fields[2].assoc == "cell" and vs._find(vs.open_file(p), names[2])[0].assoc == "cell"
