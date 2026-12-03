"""The legacy importer's XML table read in place (issue #553): a VOTable whose
rows index the fields of binary files (Species, Arraysize, Field, Precision,
Type, Stride, Offset, Format, href, Endianism, Rank). The index and the data are
written here from that description, with interleaved vectors, offsets, strides,
both byte orders and rows the importer skips."""
from __future__ import annotations

import numpy as np
import pytest

from app import xml_table as xt
from app.classify import classify_path
from app.physical_units import scales
from app.point_table import (COMPONENT_FORMATS, component_format, open_point_table,
                             particle_components, particle_dataset_path, particle_frame,
                             particle_metadata)
from app.product_cache import file_identity

COLUMNS = ["Species", "Arraysize", "Field", "Precision", "Type", "Stride", "Offset", "Format",
           "href", "Endianism", "Rank"]
NG, NM = 30, 4 * 3 * 2


def index(rows, columns=COLUMNS, namespace=""):
    fields = "".join(f'<FIELD name="{c}" datatype="char" arraysize="*"/>' for c in columns)
    trs = "".join("<TR>" + "".join(f"<TD>{v}</TD>" for v in row) + "</TR>" for row in rows)
    return (f'<?xml version="1.0"?>\n<VOTABLE version="1.1"{namespace}><RESOURCE><TABLE>{fields}'
            f"<DATA><TABLEDATA>{trs}</TABLEDATA></DATA></TABLE></RESOURCE></VOTABLE>")


@pytest.fixture
def run(tmp_path):
    """gas: 30 points, ``pos`` interleaved x y z float32 little-endian after a
    16-byte preamble; ``mass`` float64 big-endian with a 4-byte gap after each
    value; ``id`` int32. mesh: a 4x3x2 field of float32."""
    rng = np.random.default_rng(7)
    data = {"pos": rng.normal(size=(NG, 3)).astype("<f4"), "mass": rng.uniform(1, 2, NG),
            "id": np.arange(NG, dtype="<i4"), "rho": rng.uniform(size=NM).astype("<f4")}
    with open(tmp_path / "gas.bin", "wb") as fh:
        fh.write(b"PREAMBLE-16-BYTE")
        fh.write(data["pos"].tobytes())                      # offset 16, stride 8 per component
    with open(tmp_path / "mass.bin", "wb") as fh:
        for m in data["mass"]:
            fh.write(np.array([m], dtype=">f8").tobytes() + b"\xde\xad\xbe\xef")   # stride 4
    (tmp_path / "id.bin").write_bytes(data["id"].tobytes())
    (tmp_path / "mesh.bin").write_bytes(data["rho"].tobytes())
    rows = [("gas", NG, "pos", 4, "float", 8, 16, "binary", "gas.bin", "little", 3),
            ("gas", NG, "mass", 8, "double", 4, 0, "binary", "mass.bin", "big", 1),
            ("gas", NG, "id", 4, "int", 0, 0, "binary", "id.bin", "l", 1),
            ("mesh", "4 3 2", "rho", 4, "Float", 0, 0, "binary", "mesh.bin", "little", 1)]
    path = tmp_path / "run.xml"
    path.write_text(index(rows))
    return path, data


def test_the_fields_of_a_species_are_its_columns_read_where_they_lie(run):
    path, data = run
    gas = xt.resolve(xt.xml_ref(path, "gas"))
    assert gas.names == ["pos__1", "pos__2", "pos__3", "mass", "id"] and gas.num_rows == NG
    for k in range(3):                                       # interleaved components
        np.testing.assert_array_equal(gas.column(f"pos__{k + 1}"), data["pos"][:, k])
    np.testing.assert_array_equal(gas.column("mass"), data["mass"])    # big endian, gapped
    np.testing.assert_array_equal(gas.column("id"), data["id"])
    assert gas.column_dtype("mass") == np.float64 and gas.column_dtype("mass").byteorder in "=|"
    np.testing.assert_array_equal(gas.take("mass", [5, 2]), data["mass"][[5, 2]])
    with pytest.raises(IndexError):
        gas.take("id", [NG])
    mesh = xt.resolve(xt.xml_ref(path, "mesh"))
    assert mesh.num_rows == NM and mesh.dims == (4, 3, 2)
    d = mesh.describe()
    assert d["arraysize"] == [4, 3, 2] and "mesh points" in d["geometry"] and d["format"] == "xmltable"
    np.testing.assert_array_equal(mesh.column("rho"), data["rho"])


def test_a_column_is_a_strided_view_of_the_map_not_a_copy(run):
    path, _ = run
    gas = xt.resolve(xt.xml_ref(path, "gas"))
    view = gas._view(gas._by["pos__2"])
    assert view.strides == (12,) and view.base is not None and not view.flags.owndata


def test_it_is_a_component_of_the_particle_seam(run):
    path, data = run
    assert "xmltable" in COMPONENT_FORMATS
    found = particle_dataset_path(str(path))
    assert found == (xt.xml_ref(path, "gas"), "xmltable")
    ref = xt.xml_ref(path, "mesh")
    assert component_format(ref) == "xmltable"
    assert particle_dataset_path(ref) == (ref, "xmltable")
    assert [(c["name"], c["num_rows"]) for c in particle_components(ref)] == [("gas", NG),
                                                                              ("mesh", NM)]
    table = open_point_table(xt.xml_ref(path, "gas"))
    assert table.num_rows == NG and table.names[0] == "pos__1"
    frame = particle_frame(xt.xml_ref(path, "gas"))
    assert len(frame) == NG and frame["id"].tolist() == list(range(NG))
    assert particle_metadata(ref)["snapshot"]["species"] == "mesh"
    assert scales(ref) == {}
    assert xt.has_family(path, "mesh") and not xt.has_family(path, "dark")
    with pytest.raises(ValueError, match="no species 'dark'"):
        particle_dataset_path(xt.xml_ref(path, "dark"))


def test_classify_tells_the_index_from_an_ordinary_votable(run, tmp_path):
    path, _ = run
    v = classify_path(path)
    assert (v["kind"], v["opener"], v["confident"]) == ("particles", "catalogue", True)
    assert v["open_path"] == xt.xml_ref(path, "gas")
    assert [c["name"] for c in v["components"]] == ["gas", "mesh"]
    plain = tmp_path / "plain.vot"
    plain.write_text(index([("a", "b")], columns=["x", "y"]))
    assert classify_path(plain)["detail"] == "VOTable."
    assert not xt.is_table_file(plain) and xt.is_table_file(path)
    # a namespaced VOTable is read all the same
    spaced = tmp_path / "spaced.xml"
    spaced.write_text(path.read_text().replace(
        "<VOTABLE version=\"1.1\">", '<VOTABLE version="1.1" xmlns="http://www.ivoa.net/xml/VOTable/v1.3">'))
    assert xt.resolve(xt.xml_ref(spaced, "gas")).num_rows == NG


def test_an_index_with_a_byte_order_mark_is_still_one(run):
    path, _ = run
    marked = path.parent / "marked.xml"
    marked.write_bytes(b"\xef\xbb\xbf" + path.read_bytes())
    assert xt.is_table_file(marked) and xt.resolve(xt.xml_ref(marked, "gas")).num_rows == NG


def test_rows_the_importer_skips_are_listed_and_the_rest_read(tmp_path):
    (tmp_path / "d.bin").write_bytes(np.arange(10, dtype="<f4").tobytes())
    rows = [("s", 10, "ok", 4, "float", 0, 0, "binary", "d.bin", "l", 1),
            ("s", 10, "wide", 8, "float", 0, 0, "binary", "d.bin", "l", 1),     # 8 bytes is no float
            ("s", 10, "ld", 16, "long double", 0, 0, "binary", "d.bin", "l", 1),
            ("s", "2 2 2 2", "four", 4, "float", 0, 0, "binary", "d.bin", "l", 1),
            ("s", 10, "far", 4, "float", 0, 0, "binary", "http://example.org/x.bin", "l", 1),
            ("s", 10, "odd", 4, "complex", 0, 0, "binary", "d.bin", "l", 1)]
    path = tmp_path / "skip.xml"
    path.write_text(index(rows))
    species = xt.resolve(xt.xml_ref(path, "s"))
    assert species.names == ["ok"]
    skipped = " | ".join(species.describe()["skipped"])
    for reason in ("8 bytes is not the size of a float", "long double", "not one to three",
                   "remote", "complex"):
        assert reason in skipped
    assert classify_path(path)["detail"].endswith("5 row(s) skipped.")


def test_a_file_too_short_for_its_layout_is_refused_not_mapped_short(tmp_path):
    (tmp_path / "d.bin").write_bytes(np.arange(10, dtype="<f4").tobytes())
    path = tmp_path / "short.xml"
    path.write_text(index([("s", 12, "x", 4, "float", 0, 0, "binary", "d.bin", "l", 1)]))
    v = classify_path(path)
    assert v["opener"] == "unsupported" and "too short" in v["detail"]
    nothing = tmp_path / "none.xml"
    nothing.write_text(index([("s", 10, "x", 4, "float", 0, 0, "binary", "http://h/x", "l", 1)]))
    assert "lists no field" in classify_path(nothing)["detail"]


def test_fields_of_one_species_with_different_sizes_are_refused(tmp_path):
    (tmp_path / "d.bin").write_bytes(np.arange(20, dtype="<f4").tobytes())
    path = tmp_path / "mixed.xml"
    path.write_text(index([("s", 10, "a", 4, "float", 0, 0, "binary", "d.bin", "l", 1),
                           ("s", 20, "b", 4, "float", 0, 0, "binary", "d.bin", "l", 1)]))
    with pytest.raises(ValueError, match="different Arraysize"):
        xt.open_index(path)


def test_the_data_files_pass_the_data_roots_before_they_are_mapped(run):
    path, _ = run
    inside = {str(path), str(path.parent / "gas.bin"), str(path.parent / "id.bin")}
    with pytest.raises(PermissionError, match="mass.bin"):
        xt.table_dataset_path(str(path), lambda p: p in inside)
    assert xt.table_dataset_path(str(path), lambda p: True) == xt.xml_ref(path, "gas")


def test_a_changed_data_file_is_another_source(run):
    path, data = run
    ref = xt.xml_ref(path, "gas")
    before = file_identity(ref)
    assert before and before != file_identity(xt.xml_ref(path, "mesh"))
    (path.parent / "id.bin").write_bytes((data["id"] + 1).astype("<i4").tobytes())
    assert file_identity(ref) != before
    np.testing.assert_array_equal(xt.resolve(ref).column("id"), data["id"] + 1)


@pytest.mark.asyncio
async def test_a_species_opens_through_the_particle_routes(client, auth_headers, run):
    path, data = run
    v = (await client.post("/v1/files/classify", json={"path": str(path)},
                           headers=auth_headers)).json()
    assert v["valid"] and v["opener"] == "catalogue" and len(v["components"]) == 2
    cat = (await client.post("/v1/catalogue/open", json={"path": str(path), "format": "votable"},
                             headers=auth_headers)).json()
    assert cat["valid"], cat["error"]
    assert (cat["format"], cat["num_rows"]) == ("xmltable", NG)
    headers = {**auth_headers, "X-Visivo-Session": cat["session_id"]}
    info = (await client.post("/v1/points/info", json={"dataset_id": cat["dataset_id"]},
                              headers=headers)).json()
    assert info["valid"] and info["num_rows"] == NG
    s = await client.post("/v1/points/sample_bin", headers=headers,
                          json={"dataset_id": cat["dataset_id"], "max_points": 20, "x": "pos__1",
                                "y": "pos__2", "z": "pos__3", "color_field": "mass"})
    assert s.status_code == 200 and len(s.content) > 0
    mesh = (await client.post("/v1/catalogue/open",
                              json={"path": xt.xml_ref(path, "mesh"), "format": "xmltable"},
                              headers=auth_headers)).json()
    assert mesh["valid"] and mesh["num_rows"] == NM
    closed = await client.delete(f"/v1/datasets/{cat['dataset_id']}", headers=headers)
    assert closed.json()["closed"]


def test_a_rank_that_would_build_a_million_columns_is_a_skipped_row(tmp_path):
    (tmp_path / "d.bin").write_bytes(np.arange(10 * xt.MAX_RANK, dtype="<f4").tobytes())
    rows = [("s", 10, "ok", 4, "float", 0, 0, "binary", "d.bin", "l", 1),
            ("s", 10, "vast", 4, "float", 0, 0, "binary", "d.bin", "l", 10**9),
            ("s", 10, "edge", 4, "float", 0, 0, "binary", "d.bin", "l", xt.MAX_RANK + 1),
            ("s", 10, "most", 4, "float", 0, 0, "binary", "d.bin", "l", xt.MAX_RANK)]
    path = tmp_path / "rank.xml"
    path.write_text(index(rows))
    species = xt.resolve(xt.xml_ref(path, "s"))
    assert species.names[0] == "ok" and len(species.names) == 1 + xt.MAX_RANK
    skipped = " | ".join(species.describe()["skipped"])
    assert skipped.count("a rank outside") == 2 and "vast" in skipped and "edge" in skipped
