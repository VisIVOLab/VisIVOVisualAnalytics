"""Where a PLUTO output's companion files are (issue #585): a wider automatic
search, a choice kept per run folder, and a single variable opened without its
``dbl.out`` / ``flt.out``."""
from __future__ import annotations

import importlib.util
import shutil
from pathlib import Path

import numpy as np
import pytest

from app import physical_units as pu
from app import pluto_source as ps

_GEN = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"
_spec = importlib.util.spec_from_file_location("generate_demo_data", _GEN)
_mod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_mod)
write_pluto = _mod.write_pluto

SHAPE = (4, 6, 8)      # (nx3, nx2, nx1)
DEFINITIONS = "#define UNIT_DENSITY 1.0e-24\n#define UNIT_LENGTH 3.0857e18\n" \
              "#define UNIT_VELOCITY 1.0e5\n"


def _fields(shape=SHAPE):
    k, j, i = np.meshgrid(*(np.arange(n, dtype=np.float64) for n in shape), indexing="ij")
    return {"rho": 1.0 + i + 10.0 * j + 100.0 * k, "prs": 2.0 + i - j + k}


def _layout(tmp_path, **kw):
    """``run/out`` holds the data; ``grid.out`` and ``dbl.out`` are moved to the
    run folder, ``definitions.h`` is in the sibling ``run/src``."""
    run = tmp_path / "run"
    first = write_pluto(run / "out", _fields(), **kw)
    return run, first


def test_grid_and_out_are_found_in_the_parent_folders(tmp_path):
    run, first = _layout(tmp_path, mode="multiple_files")
    out_name = "dbl.out"
    shutil.move(run / "out" / "grid.out", run / "grid.out")
    shutil.move(run / "out" / out_name, run / out_name)
    assert ps.is_pluto(first)
    var = ps.pluto_variable(first)
    assert var.grid_path == str(run / "grid.out") and var.out_path == str(run / out_name)
    found = ps.find_companions(first)
    assert found["grid"].how == "found" and found["out"].path == run / out_name


def test_grid_two_levels_up_is_the_run_root(tmp_path):
    deep = tmp_path / "run" / "output" / "binary"
    first = write_pluto(deep, _fields())
    for name in ("grid.out", "dbl.out"):
        shutil.move(deep / name, tmp_path / "run" / name)
    assert ps.is_pluto(first)


def test_definitions_are_found_in_a_sibling_folder_and_in_pluto_ini(tmp_path):
    run, first = _layout(tmp_path)
    assert pu.definitions_file(first) is None
    (run / "src").mkdir()
    (run / "src" / "definitions.h").write_text(DEFINITIONS)
    assert pu.definitions_file(first) == run / "src" / "definitions.h"
    assert pu.run_units_from_files(first).density == pytest.approx(1.0e-24)
    # Nearer wins: a pluto.ini in the run folder is nearer than a sibling.
    (run / "pluto.ini").write_text("UNIT_DENSITY 2.0e-24\n")
    (run / "pluto.ini").write_text("#define UNIT_DENSITY 2.0e-24\n")
    assert pu.definitions_file(first) == run / "pluto.ini"
    # A file that sets no UNIT_* is not the run's definitions.
    (run / "pluto.ini").write_text("[Grid]\nX1-grid 1 0.0 10 u 1.0\n")
    assert pu.definitions_file(first) == run / "src" / "definitions.h"


def _far(tmp_path, first):
    """``grid.out`` where no search finds it, the output left without one."""
    far = tmp_path / "elsewhere" / "deep" / "er" / "grid.out"
    far.parent.mkdir(parents=True)
    shutil.move(first.parent / "grid.out", far)
    return far


def test_a_choice_is_kept_per_run_folder(tmp_path):
    run, first = _layout(tmp_path, index=0)
    write_pluto(run / "out", _fields(), index=1, append=True)
    second = run / "out" / "data.0001.dbl"
    far = _far(tmp_path, first)
    assert not ps.is_pluto(first) and "grid.out" in ps.why_not_pluto(first)
    status = ps.companion_status(first)
    assert status["complete"] is False
    assert {r["role"]: r["required"] for r in status["files"]} == \
        {"out": True, "grid": True, "definitions": False}
    assert next(r for r in status["files"] if r["role"] == "out")["how"] == "found"

    kept = ps.remember_companions(first, {"grid": str(far)})
    assert kept == {"grid": str(far.resolve())}
    assert ps.is_pluto(first) and ps.is_pluto(second)      # the next output opens at once
    assert ps.find_companion("grid", second).how == "saved"
    # The choice is the run folder's: another folder is not given it.
    other = write_pluto(tmp_path / "other", _fields())
    (tmp_path / "other" / "grid.out").unlink()
    assert not ps.is_pluto(other)
    # And it is found by a worker that has only the reference.
    ref = ps.pluto_ref(first, "rho")
    assert ps.resolve(ref).grid_path == str(far.resolve())


def test_a_choice_can_be_edited_and_forgotten(tmp_path):
    run, first = _layout(tmp_path)
    far = _far(tmp_path, first)
    ps.remember_companions(first, {"grid": str(far)})
    better = tmp_path / "better.out"
    shutil.copy(far, better)
    ps.remember_companions(first, {"grid": str(better)})
    assert ps.resolve(ps.pluto_ref(first, "rho")).grid_path == str(better.resolve())
    ps.remember_companions(first, {"grid": ""})           # one role forgotten
    assert not ps.is_pluto(first)
    ps.remember_companions(first, {"grid": str(far), "definitions": None})
    ps.remember_companions(first, {}, forget=True)        # everything forgotten
    assert not ps.is_pluto(first)


def test_a_grid_that_does_not_match_the_data_is_refused_and_not_kept(tmp_path):
    run, first = _layout(tmp_path)
    wrong = write_pluto(tmp_path / "wrong", _fields((4, 6, 10)))
    far = _far(tmp_path, first)
    with pytest.raises(ValueError, match="bytes"):
        ps.remember_companions(first, {"grid": str(wrong.parent / "grid.out")})
    assert not ps.is_pluto(first)
    assert ps.companion_status(first)["files"][1]["path"] == ""
    ps.remember_companions(first, {"grid": str(far)})
    assert ps.is_pluto(first)


def test_a_choice_that_is_not_a_file_of_its_kind_is_refused(tmp_path):
    run, first = _layout(tmp_path)
    junk = tmp_path / "junk.txt"
    junk.write_text("not a grid\n")
    with pytest.raises(ValueError, match="grid.out"):
        ps.remember_companions(first, {"grid": str(junk)})
    with pytest.raises(ValueError, match="not a file"):
        ps.remember_companions(first, {"grid": str(tmp_path / "missing")})
    with pytest.raises(ValueError, match="UNIT_"):
        ps.remember_companions(first, {"definitions": str(junk)})
    other_out = write_pluto(tmp_path / "o2", _fields(), index=5)
    with pytest.raises(ValueError, match="does not list output 0"):
        ps.remember_companions(first, {"out": str(other_out.parent / "dbl.out")})


def test_the_data_roots_apply_to_the_search_and_to_a_choice(tmp_path):
    run, first = _layout(tmp_path)
    far = _far(tmp_path, first)
    allowed = lambda p: str(p).startswith(str(run.resolve()))      # noqa: E731
    with pytest.raises(ValueError, match="not a file this backend can read"):
        ps.remember_companions(first, {"grid": str(far)}, allowed=allowed)
    assert not ps.is_pluto(first)
    # A companion outside the roots found by the search is not used either.
    shutil.copy(far, tmp_path / "grid.out")
    assert ps.find_companion("grid", first).path == tmp_path / "grid.out"
    assert ps.find_companion("grid", first, allowed=allowed).path is None


# ── A single variable without its dbl.out ───────────────────────────────────

@pytest.mark.parametrize("precision", ["dbl", "flt"])
@pytest.mark.parametrize("endian", ["little", "big"])
def test_a_single_variable_opens_without_its_out(tmp_path, precision, endian):
    run, first = _layout(tmp_path, mode="multiple_files", precision=precision, endian=endian)
    (run / "out" / f"{precision}.out").unlink()
    data = run / "out" / f"rho.0000.{precision}"
    assert ps.is_pluto(data)
    var = ps.resolve(data)
    assert (var.name, var.record.mode, var.record.deduced, var.record.endian) == \
        ("rho", "multiple_files", True, endian)
    assert var.shape == SHAPE
    want = _fields()["rho"].astype(np.float64 if precision == "dbl" else np.float32)
    np.testing.assert_array_equal(ps.pluto_field(data), want)
    assert [f["name"] for f in ps.pluto_fields(data)] == ["rho"]
    status = ps.companion_status(data)
    assert status["complete"] and status["deduced"]
    assert [r["required"] for r in status["files"]] == [False, True, False]
    header = ps.pluto_fits_header(var)
    assert "PLUTOTIM" not in header and header["PLUTOVAR"] == "rho"


def test_a_single_variable_of_the_wrong_size_is_refused_clearly(tmp_path):
    run, first = _layout(tmp_path, mode="multiple_files")
    (run / "out" / "dbl.out").unlink()
    data = run / "out" / "rho.0000.dbl"
    data.write_bytes(data.read_bytes()[:-8])
    why = ps.why_not_pluto(data)
    assert "holds" in why and "grid.out describes 192 cells" in why
    with pytest.raises(ValueError, match="describes 192 cells"):
        ps.pluto_variable(data)
    # Single precision under a .dbl name: the sizes say so.
    np.zeros(SHAPE, dtype="<f4").tofile(data)
    assert "float32" in ps.why_not_pluto(data)
    # Several variables in one file cannot be told apart without the .out.
    single = write_pluto(tmp_path / "s", _fields())
    (tmp_path / "s" / "dbl.out").unlink()
    assert "dbl.out" in ps.why_not_pluto(single)
    assert not ps.is_pluto(single)
    status = ps.companion_status(single)
    assert status["complete"] is False
    assert next(r for r in status["files"] if r["role"] == "out")["required"] is True


def test_a_field_that_reads_as_numbers_in_both_orders_is_not_guessed(tmp_path):
    run, first = _layout(tmp_path, mode="multiple_files", precision="flt", endian="big")
    (run / "out" / "flt.out").unlink()
    data = run / "out" / "rho.0000.flt"
    np.full(SHAPE, 0.1, dtype=">f4").tofile(data)     # 0.1 byte-swapped is -4.3e8
    assert "either byte order" in ps.why_not_pluto(data) and "flt.out" in ps.why_not_pluto(data)
    assert not ps.is_pluto(data)
    # A field of zeros is the same in both and opens.
    np.zeros(SHAPE, dtype=">f4").tofile(data)
    assert ps.is_pluto(data)


def test_a_symlinked_companion_outside_the_roots_is_not_replaced_by_a_farther_one(tmp_path):
    """Every process resolves the same file: the nearest one, refused if it is out."""
    run, first = _layout(tmp_path)
    outside = tmp_path / "outside-grid.out"
    shutil.move(first.parent / "grid.out", outside)
    shutil.copy(outside, run / "grid.out")              # an allowed one, farther
    (first.parent / "grid.out").symlink_to(outside)     # the nearest, outside the roots
    allowed = lambda p: str(Path(p).resolve()).startswith(str(run.resolve()))      # noqa: E731
    assert ps.find_companion("grid", first, allowed=allowed).path is None
    assert ps.pluto_dataset_path(first, allowed=allowed) is None
    # Without the check (a worker) the same file is the one found.
    assert ps.find_companion("grid", first).path == first.parent / "grid.out"


def test_a_definitions_file_outside_the_roots_is_never_opened(tmp_path, monkeypatch):
    run, first = _layout(tmp_path)
    outside = tmp_path / "outside.h"
    outside.write_text(DEFINITIONS)
    (first.parent / "definitions.h").symlink_to(outside)       # the nearest, a link out
    (run / "src").mkdir()
    (run / "src" / "definitions.h").write_text(DEFINITIONS)    # allowed, but farther
    allowed = lambda p: str(Path(p).resolve()).startswith(str(run.resolve()))      # noqa: E731
    opened = []
    real = ps._usable_definitions
    monkeypatch.setattr(ps, "_usable_definitions", lambda p: opened.append(p) or real(p))
    assert ps.find_companion("definitions", first, allowed=allowed).path is None
    assert ps.companion_status(first, allowed=allowed)["files"][2]["path"] == ""
    assert opened == []                                        # refused before any read
    # With no check (a worker) the same nearest file is the one found.
    assert ps.find_companion("definitions", first).path == first.parent / "definitions.h"


def test_bytes_that_are_numbers_in_neither_order_are_refused(tmp_path):
    run, first = _layout(tmp_path, mode="multiple_files")
    (run / "out" / "dbl.out").unlink()
    data = run / "out" / "rho.0000.dbl"
    data.write_bytes(b"\xff" * data.stat().st_size)      # NaNs either way
    assert "either byte order" in ps.why_not_pluto(data)


def test_choosing_a_grid_for_a_single_variable_checks_its_size(tmp_path):
    run, first = _layout(tmp_path, mode="multiple_files")
    (run / "out" / "dbl.out").unlink()
    wrong = write_pluto(tmp_path / "wrong", _fields((4, 6, 10)))
    with pytest.raises(ValueError, match="holds"):
        ps.remember_companions(run / "out" / "rho.0000.dbl",
                               {"grid": str(wrong.parent / "grid.out")})


# ── Routes ───────────────────────────────────────────────────────────────────

@pytest.mark.asyncio
async def test_classify_asks_for_the_files_and_opens_after_the_choice(client, auth_headers,
                                                                     tmp_path):
    run, first = _layout(tmp_path, mode="multiple_files")
    data = run / "out" / "rho.0000.dbl"
    far = _far(tmp_path, first)
    verdict = (await client.post("/v1/files/classify", json={"path": str(data)},
                                 headers=auth_headers)).json()
    assert verdict["valid"] and verdict["opener"] == "unsupported"
    assert verdict["pluto_companions"]["complete"] is False
    assert "grid.out" in verdict["pluto_companions"]["reason"]

    verdict = (await client.post("/v1/files/classify", headers=auth_headers, json={
        "path": str(data), "pluto_companions": {"grid": str(far)}})).json()
    assert verdict["opener"] == "dataset" and verdict["pluto_companions"] is None
    opened = (await client.post("/v1/datasets/open", json={"path": verdict["open_path"]},
                                headers=auth_headers)).json()
    assert opened["valid"], opened["error"]
    # The run's next variable needs no asking.
    prs = run / "out" / "prs.0000.dbl"
    verdict = (await client.post("/v1/files/classify", json={"path": str(prs)},
                                 headers=auth_headers)).json()
    assert verdict["opener"] == "dataset"


@pytest.mark.asyncio
async def test_open_takes_the_files_and_says_what_is_missing(client, auth_headers, tmp_path):
    run, first = _layout(tmp_path, mode="multiple_files")
    data = run / "out" / "rho.0000.dbl"
    far = _far(tmp_path, first)
    body = (await client.post("/v1/datasets/open", json={"path": str(data)},
                              headers=auth_headers)).json()
    assert body["valid"] is False and "grid.out" in body["error"]
    body = (await client.post("/v1/datasets/open", headers=auth_headers, json={
        "path": str(data), "pluto_companions": {"grid": str(tmp_path / "nothing")}})).json()
    assert body["valid"] is False and "not a file" in body["error"]
    body = (await client.post("/v1/datasets/open", headers=auth_headers, json={
        "path": str(data), "pluto_companions": {"grid": str(far)}})).json()
    assert body["valid"], body["error"]
    assert [f["name"] for f in body["fields"]] == ["rho", "prs"]


@pytest.mark.asyncio
async def test_the_companions_route_reports_keeps_and_forgets(client, auth_headers, tmp_path,
                                                             monkeypatch):
    run, first = _layout(tmp_path)
    far = _far(tmp_path, first)
    url = "/v1/simulations/pluto/companions"
    body = (await client.post(url, json={"path": str(first)}, headers=auth_headers)).json()
    assert body["valid"] and body["status"]["complete"] is False
    rows = {r["role"]: r for r in body["status"]["files"]}
    assert rows["out"]["how"] == "found" and rows["grid"]["path"] == ""

    # A reference reaches the same run folder; a refused path keeps nothing.
    ref = ps.pluto_ref(first, "rho")
    monkeypatch.setenv("VISIVO_DATA_ROOTS", str(run))
    body = (await client.post(url, headers=auth_headers, json={
        "path": ref, "choice": {"grid": str(far)}})).json()
    assert body["valid"] is False and "not a file" in body["error"]
    monkeypatch.delenv("VISIVO_DATA_ROOTS")
    body = (await client.post(url, headers=auth_headers, json={
        "path": ref, "choice": {"grid": str(far)}})).json()
    assert body["valid"] and body["status"]["complete"]
    rows = {r["role"]: r for r in body["status"]["files"]}
    assert rows["grid"]["how"] == "saved" and rows["grid"]["path"] == str(far.resolve())

    body = (await client.post(url, headers=auth_headers, json={
        "path": str(first), "choice": {"forget": True}})).json()
    assert body["valid"] and body["status"]["complete"] is False

    body = (await client.post(url, headers=auth_headers, json={
        "path": str(tmp_path / "far-away" / "x.fits")})).json()
    assert body["valid"] is False


_PAU = Path("/Users/fvitello/Downloads/DemoData/Pau/test_sims_visivo")


@pytest.mark.skipif(not (_PAU / "data.0061.dbl").is_file(), reason="PLUTO demo data absent")
def test_a_real_density_file_opens_alone_with_the_values_the_full_output_gives(tmp_path):
    """rho cut out of a real single_file output, with only its grid beside it."""
    full = ps.pluto_variable(_PAU / "data.0061.dbl", "rho")
    alone = tmp_path / "rho.0061.dbl"
    with open(_PAU / "data.0061.dbl", "rb") as src, open(alone, "wb") as dst:
        dst.write(src.read(int(np.prod(full.shape)) * 8))
    shutil.copy(_PAU / "grid.out", tmp_path / "grid.out")
    var = ps.pluto_variable(alone)
    assert (var.name, var.shape, var.record.deduced) == ("rho", full.shape, True)
    mine, theirs = ps.pluto_field(alone), ps.pluto_field(_PAU / "data.0061.dbl", "rho")
    np.testing.assert_array_equal(mine, theirs)
    assert float(np.min(mine)) > 0 and np.all(np.isfinite(mine))     # a density
    # A file of several variables under a one-variable name is refused.
    other = tmp_path / "x" / "rho.0061.dbl"
    other.parent.mkdir()
    shutil.copy(_PAU / "grid.out", other.parent / "grid.out")
    shutil.copy(_PAU / "data.0061.dbl", other)
    assert "holds" in ps.why_not_pluto(other)
