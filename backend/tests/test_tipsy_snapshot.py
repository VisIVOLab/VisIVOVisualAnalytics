"""Tipsy/ChaNGa snapshots read in place (issue #553). The files are written by
tests/tipsy_fixtures.py from the format's description, in both byte orders, with
and without the padded header, with double positions, and with ChaNGa auxiliary
arrays in binary and ASCII; the values read are the values written."""
from __future__ import annotations

import numpy as np
import pytest

from app import tipsy_snapshot as ts
from app.classify import classify_path
from app.physical_units import scales
from app.point_table import (COMPONENT_FORMATS, component_format, has_component,
                             open_point_table, particle_components, particle_dataset_path,
                             particle_frame, particle_metadata, split_component)
from app.product_cache import file_identity
from tests.tipsy_fixtures import (DARK, GAS, STAR, make_particles, write_aux_ascii,
                                  write_aux_binary, write_tipsy)

NG, ND, NS = 20, 50, 10


@pytest.fixture
def parts():
    return (make_particles(NG, GAS, 1), make_particles(ND, DARK, 2), make_particles(NS, STAR, 3))


def _snap(tmp_path, parts, name="run.000100", **kwargs):
    return str(write_tipsy(tmp_path / name, *parts, **kwargs))


# ── the file ─────────────────────────────────────────────────────────────────

@pytest.mark.parametrize("order", [">", "<"])
@pytest.mark.parametrize("padded", [True, False])
@pytest.mark.parametrize("double_pos,double_vel,layout", [
    (False, False, "float"), (True, False, "double positions"),
    (True, True, "double positions and velocities")])
def test_every_byte_order_header_and_layout_reads_back(tmp_path, parts, order, padded,
                                                       double_pos, double_vel, layout):
    path = _snap(tmp_path, parts, order=order, padded=padded, double_pos=double_pos,
                 double_vel=double_vel, time=0.25)
    h = ts.detect(path)
    assert (h.order, h.padded, h.layout, h.time) == (order, padded, layout, 0.25)
    assert h.counts == {"gas": NG, "dark": ND, "star": NS}
    for slug, cols in zip(ts.SLUGS, parts):
        c = ts.resolve(ts.tipsy_ref(path, slug))
        assert c.num_rows == len(next(iter(cols.values())))
        for name, values in cols.items():
            # the file holds float32 (a double for the positions asked for)
            tol = 0 if (double_pos and name in "xyz") or (double_vel and name[0] == "v") else 1e-6
            np.testing.assert_allclose(c.column(name), values, rtol=tol, atol=tol)
            assert c.column_dtype(name).byteorder in ("=", "|")


def test_a_row_selection_reads_only_those_rows(tmp_path, parts):
    path = _snap(tmp_path, parts)
    c = ts.resolve(ts.tipsy_ref(path, "dark"))
    rows = np.array([3, 40, 7])
    np.testing.assert_allclose(c.take("mass", rows), parts[1]["mass"][rows], rtol=1e-6)
    assert float(c.take("x", 5)) == pytest.approx(parts[1]["x"][5], rel=1e-6)
    with pytest.raises(IndexError):
        c.take("x", [ND])
    with pytest.raises(KeyError):
        c.take("rho", [0])                       # a gas field, not a dark one
    # a column is a view of the file's map: nothing is copied for a selection
    assert isinstance(c._values("x").base, np.memmap) or isinstance(c._values("x"), np.memmap)


def test_a_file_is_a_snapshot_by_its_counts_and_its_size_only(tmp_path, parts):
    path = _snap(tmp_path, parts)
    assert ts.is_tipsy(path)
    data = open(path, "rb").read()
    short = tmp_path / "short.000100"
    short.write_bytes(data[:-8])                  # a record cut short
    assert not ts.is_tipsy(short)
    (tmp_path / "text.txt").write_text("a,b\n1,2\n" * 100)
    assert not ts.is_tipsy(tmp_path / "text.txt")
    (tmp_path / "rand.bin").write_bytes(np.random.default_rng(0).bytes(5000))
    assert not ts.is_tipsy(tmp_path / "rand.bin")


def test_a_family_with_no_particles_is_not_offered(tmp_path, parts):
    path = _snap(tmp_path, (None, parts[1], None))
    assert [c["name"] for c in ts.components(path)] == ["dark matter"]
    assert has_component(path, "::tipsy-family=dark")
    assert not has_component(path, "::tipsy-family=gas")
    with pytest.raises(ValueError):
        ts.resolve(ts.tipsy_ref(path, "gas"))
    assert ts.tipsy_dataset_path(path) == (ts.tipsy_ref(path, "dark"), "tipsy")


# ── ChaNGa arrays ────────────────────────────────────────────────────────────

def test_auxiliary_arrays_are_columns_of_their_family(tmp_path, parts):
    path = _snap(tmp_path, parts)
    n = NG + ND + NS
    write_aux_binary(path + ".iord", np.arange(n) + 1000, dtype="i4")
    write_aux_binary(path + ".massform", np.linspace(1, 2, n))
    write_aux_ascii(path + ".HI", np.linspace(0, 1, n))
    write_aux_ascii(path + ".igasorder", np.arange(n))
    (tmp_path / "run.000100.param").write_text("dDelta = 0.01\nbDoublePos = 0\n")
    (tmp_path / "run.000100.log").write_text("# not an array\n" * 50)
    snap = ts.open_snapshot(path)
    assert sorted(snap.aux) == ["HI", "igasorder", "iord", "massform"]
    dark = ts.resolve(ts.tipsy_ref(path, "dark"))
    assert dark.names[-4:] == ["HI", "igasorder", "iord", "massform"]
    np.testing.assert_array_equal(dark.column("iord"), np.arange(NG, NG + ND) + 1000)
    assert dark.column_dtype("iord").kind == "i"              # a particle order is an integer
    np.testing.assert_allclose(dark.column("massform"), np.linspace(1, 2, NG + ND + NS)[NG:NG + ND],
                               rtol=1e-6)
    star = ts.resolve(ts.tipsy_ref(path, "star"))
    np.testing.assert_allclose(star.column("HI"), np.linspace(0, 1, n)[NG + ND:], rtol=1e-8)
    np.testing.assert_array_equal(star.column("igasorder"), np.arange(NG + ND, n))


def test_an_array_of_another_snapshot_or_size_is_not_taken(tmp_path, parts):
    path = _snap(tmp_path, parts)
    write_aux_binary(path + ".wrong", np.arange(7))            # not this snapshot's count
    (tmp_path / "run.000100.notes").write_text("hello\n" * 80)
    write_aux_binary(path + ".double", np.linspace(0, 1, NG + ND + NS), dtype="f8")
    assert sorted(ts.open_snapshot(path).aux) == ["double"]
    assert ts.resolve(ts.tipsy_ref(path, "gas")).column("double").dtype == np.float64


def test_an_array_changed_beside_the_file_is_another_source(tmp_path, parts):
    path = _snap(tmp_path, parts)
    n = NG + ND + NS
    ref = ts.tipsy_ref(path, "gas")
    before = file_identity(ref)
    write_aux_binary(path + ".iord", np.arange(n), dtype="i4")
    assert file_identity(ref) != before
    assert "iord" in ts.resolve(ref).names


def test_a_closed_dataset_drops_the_parsed_arrays(tmp_path, parts):
    path = _snap(tmp_path, parts)
    write_aux_ascii(path + ".HI", np.linspace(0, 1, NG + ND + NS))
    ref = ts.tipsy_ref(path, "gas")
    ts.resolve(ref).column("HI")
    snap = ts.open_snapshot(path)
    assert snap._ascii
    assert ts.release(ref) > 0 and not snap._ascii
    ts.resolve(ref).column("HI")                  # still readable: parsed again


# ── the seam ─────────────────────────────────────────────────────────────────

def test_it_is_a_component_of_the_particle_seam(tmp_path, parts):
    path = _snap(tmp_path, parts)
    assert "tipsy" in COMPONENT_FORMATS
    ref = ts.tipsy_ref(path, "star")
    assert component_format(ref) == "tipsy" and split_component(ref) == (path, "::tipsy-family=star")
    found = particle_dataset_path(path)
    assert found == (ts.tipsy_ref(path, "gas"), "tipsy")
    assert particle_dataset_path(ref) == (ref, "tipsy")
    assert [c["num_rows"] for c in particle_components(ref)] == [NG, ND, NS]
    table = open_point_table(ref)
    assert table.num_rows == NS and table.names[:4] == ["mass", "x", "y", "z"]
    frame = particle_frame(ref)
    assert len(frame) == NS and "tform" in frame.columns
    meta = particle_metadata(ref)
    assert meta["snapshot"]["format"] == "tipsy" and meta["component"]["family"] == "star"
    assert scales(ref) == {}                       # the file states no unit
    assert particle_dataset_path(ts.tipsy_ref(path, "gas") + "x") is None   # no such family


def test_a_file_outside_the_data_roots_is_refused_with_its_arrays(tmp_path, parts):
    path = _snap(tmp_path, parts)
    write_aux_binary(path + ".iord", np.arange(NG + ND + NS), dtype="i4")
    inside = str(tmp_path / "run.000100")
    with pytest.raises(PermissionError, match="iord"):
        ts.tipsy_dataset_path(path, lambda p: p == inside)
    assert ts.tipsy_dataset_path(path, lambda p: True) is not None


def test_classify_names_the_snapshot_and_its_families(tmp_path, parts):
    path = _snap(tmp_path, parts)
    write_aux_binary(path + ".iord", np.arange(NG + ND + NS), dtype="i4")
    v = classify_path(path)
    assert (v["kind"], v["opener"], v["confident"]) == ("particles", "catalogue", True)
    assert v["open_path"] == ts.tipsy_ref(path, "gas")
    assert [c["name"] for c in v["components"]] == ["gas", "dark matter", "stars"]
    assert "iord" in v["detail"] and "big endian" in v["detail"]
    # another file is never taken for one
    other = tmp_path / "x.dat"
    other.write_bytes(b"\0" * 4096)
    assert classify_path(other)["kind"] != "particles"


# ── routes ───────────────────────────────────────────────────────────────────

async def _post(client, headers, route, body):
    return (await client.post(route, json=body, headers=headers)).json()


@pytest.mark.asyncio
async def test_a_family_opens_through_the_particle_routes(client, auth_headers, tmp_path, parts):
    path = _snap(tmp_path, parts)
    write_aux_binary(path + ".iord", np.arange(NG + ND + NS), dtype="i4")
    v = await _post(client, auth_headers, "/v1/files/classify", {"path": path})
    assert v["valid"] and v["opener"] == "catalogue" and len(v["components"]) == 3
    again = await _post(client, auth_headers, "/v1/files/classify",
                        {"path": ts.tipsy_ref(path, "dark")})
    assert again["valid"] and again["open_path"] == ts.tipsy_ref(path, "dark")
    cat = await _post(client, auth_headers, "/v1/catalogue/open", {"path": path, "format": "csv"})
    assert cat["valid"], cat["error"]
    assert (cat["format"], cat["num_rows"]) == ("tipsy", NG)
    assert [c["name"] for c in cat["components"]] == ["gas", "dark matter", "stars"]
    assert "rho" in [f["name"] for f in cat["fields"]]
    dark = await _post(client, auth_headers, "/v1/catalogue/open",
                       {"path": ts.tipsy_ref(path, "dark"), "format": "tipsy"})
    assert dark["valid"] and dark["num_rows"] == ND
    headers = {**auth_headers, "X-Visivo-Session": dark["session_id"]}
    info = await _post(client, headers, "/v1/points/info", {"dataset_id": dark["dataset_id"]})
    assert info["valid"] and info["num_rows"] == ND
    s = await client.post("/v1/points/sample_bin", headers=headers,
                          json={"dataset_id": dark["dataset_id"], "max_points": 30, "x": "x",
                                "y": "y", "z": "z", "color_field": "mass"})
    assert s.status_code == 200 and len(s.content) > 0
    closed = await client.delete(f"/v1/datasets/{dark['dataset_id']}", headers=headers)
    assert closed.json()["closed"]


def test_a_stray_file_beside_the_snapshot_outside_the_roots_does_not_block_it(tmp_path, parts):
    path = _snap(tmp_path, parts)
    inside = str(tmp_path / "run.000100")
    (tmp_path / "run.000100.log").write_text("a note about the run, not an array\n")
    (tmp_path / "run.000100.tiny").write_bytes(b"ab")
    assert ts.tipsy_dataset_path(path, lambda p: p == inside) is not None
    # an array of the snapshot that is not allowed still stops it
    write_aux_binary(path + ".iord", np.arange(NG + ND + NS), dtype="i4")
    with pytest.raises(PermissionError, match="iord"):
        ts.tipsy_dataset_path(path, lambda p: p == inside)
