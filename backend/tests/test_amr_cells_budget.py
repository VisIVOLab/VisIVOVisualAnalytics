"""The gas cells keep what they read within a budget (issue #617): a column
that does not fit is read for the rows asked, in one streamed pass that holds a
block at a time, as the HDF5 table source does; the values are the same as
when the column is kept whole."""
from __future__ import annotations

import numpy as np
import pytest

from app import ramses_output as ro
from app.amr_cells import AmrCells
from app.amr_source import AmrHierarchy, LeafBlock

from . import _ramses_writer as W

BLOCK = 1000


class _Mesh(AmrHierarchy):
    """``n`` leaves in blocks of ``BLOCK`` whose values follow from the row:
    centre (r, 2r, 3r) / n scale, level r % 5 + 1, density 1 + r, vx -r."""
    code = "synthetic"

    def __init__(self, n):
        self.n = n
        self.passes = 0
        self.blocks = 0
        self.bad_field = False

    extent = (1.0, 1.0, 1.0)
    levels = (1,)
    fields = ("density", "vx")

    def leaf_counts(self):
        return {1: self.n}

    def leaf_blocks(self, fields=(), levels=None, lo=None, hi=None, max_block=1 << 20):
        self.passes += 1
        for a in range(0, self.n, BLOCK):
            r = np.arange(a, min(self.n, a + BLOCK), dtype=np.float64)
            self.blocks += 1
            centre = np.stack([r, 2 * r, 3 * r], axis=1) / self.n
            # One level per block, so that the level is not a function of the row alone.
            lv = a // BLOCK % 5 + 1
            values = {"density": 1.0 + r, "vx": -r}
            yield LeafBlock(lv, 2.0 ** -lv, centre, {f: values[f] for f in fields})

    def scales(self):
        return {}

    def describe(self):
        return {}


def _cells(n, monkeypatch, mb):
    monkeypatch.setenv("VISIVO_GADGET_CACHE_MB", mb)
    mesh = _Mesh(n)
    return AmrCells(mesh, mesh, "", False), mesh


def _expected(n):
    r = np.arange(n, dtype=np.float64)
    level = (np.arange(n) // BLOCK % 5 + 1).astype(np.int16)
    return {"x": r / n, "y": 2 * r / n, "z": 3 * r / n, "level": level,
            "dx": 2.0 ** -level.astype(np.float64), "density": 1.0 + r, "vx": -r}


@pytest.mark.parametrize("rows", [
    [0, 5, 4999], [4999, 3, 3, 1200, 0], [7], np.arange(0, 5000, 97)])
def test_a_column_that_does_not_fit_is_gathered_at_the_rows_asked(monkeypatch, rows):
    n = 5000
    exp = _expected(n)
    kept, _ = _cells(n, monkeypatch, "512")          # everything fits: whole columns
    gathered, mesh = _cells(n, monkeypatch, "0")     # nothing fits: gathered
    rows = np.asarray(rows)
    for name in ("x", "y", "z", "level", "dx", "density", "vx", "mass"):
        want = kept.take(name, rows)
        np.testing.assert_array_equal(gathered.take(name, rows), want)
        if name != "mass":
            np.testing.assert_array_equal(want, exp[name][rows])
    assert gathered.take("density", 4999) == 5000.0                 # a scalar row
    assert mesh.passes > 0 and gathered._kept == {} and gathered._kept_bytes == 0
    np.testing.assert_array_equal(gathered.column("vx"), exp["vx"])
    np.testing.assert_array_equal(gathered.column("mass"),
                                  exp["density"] * exp["dx"] ** 3)


def test_a_sample_reads_the_mesh_once_for_the_geometry_and_the_level(monkeypatch):
    n = 200_000
    cells, mesh = _cells(n, monkeypatch, "1")         # too small for a column, room for a sample
    assert cells._whole("x") is None
    rows = np.arange(0, n, 5000)
    for name in ("x", "y", "z", "level", "dx"):
        cells.take(name, rows)
    assert mesh.passes == 1                           # x y z level came together
    cells.take("density", rows)
    cells.take("mass", rows)
    assert mesh.passes == 2                           # the field, with the level; mass reuses both
    cells.take("density", rows)
    assert mesh.passes == 2                           # the gathered rows are kept
    assert cells.kept_bytes() < 1 << 20 and cells._kept == {}


def test_the_pass_stops_at_the_last_row_asked(monkeypatch):
    cells, mesh = _cells(50_000, monkeypatch, "0")
    cells.take("x", np.arange(0, 100))                # all in the first block
    assert mesh.blocks == 1


def test_what_is_kept_never_exceeds_the_budget(monkeypatch):
    n = 20_000
    # Room for the geometry and level (26 bytes a cell) and nothing else.
    cells, mesh = _cells(n, monkeypatch, str(26 * n / (1 << 20) + 1e-6))
    rows = np.arange(0, n, 7)
    cells.take("x", rows)
    assert cells._kept_bytes == 26 * n and set(cells._kept) == {"x", "y", "z", "level"}
    before = mesh.passes
    cells.take("y", rows)
    assert mesh.passes == before                       # geometry is whole in memory
    np.testing.assert_array_equal(cells.take("density", rows), _expected(n)["density"][rows])
    assert "density" not in cells._kept                # it did not fit: gathered
    assert cells.kept_bytes() <= cells._budget
    for k in range(40):                                # many different samples
        cells.take("vx", np.arange(k, n, 11 + k))
        assert cells.kept_bytes() <= cells._budget
    assert len(cells._samples) <= 8
    freed = cells.release()
    assert freed > 0 and cells.kept_bytes() == 0
    np.testing.assert_array_equal(cells.take("x", rows), _expected(n)["x"][rows])


def test_most_of_a_column_is_read_once_and_not_kept_when_it_does_not_fit(monkeypatch):
    n = 8000
    cells, mesh = _cells(n, monkeypatch, "0")
    rows = np.arange(0, n, 2)
    np.testing.assert_array_equal(cells.take("vx", rows), _expected(n)["vx"][rows])
    assert cells.kept_bytes() == 0 and mesh.passes == 1


def test_a_row_outside_the_mesh_or_an_unknown_column_is_refused(monkeypatch):
    cells, _ = _cells(100, monkeypatch, "0")
    with pytest.raises(IndexError):
        cells.take("x", [100])
    with pytest.raises(KeyError):
        cells.take("temperature", [0])
    with pytest.raises(KeyError):
        cells.column("temperature")


def test_a_mesh_that_gives_fewer_cells_than_counted_is_reported(monkeypatch):
    cells, mesh = _cells(100, monkeypatch, "0")
    mesh.n = 50                                         # the mesh shrank under its count
    with pytest.raises(ValueError, match="were counted"):
        cells.take("x", [99])


def test_a_native_ramses_output_gives_the_same_cells_with_no_budget(tmp_path, monkeypatch):
    directory, _ = W.write_output(tmp_path, particles=None)
    whole = ro.open_output(directory).cells()
    monkeypatch.setenv("VISIVO_GADGET_CACHE_MB", "0")
    small = AmrCells(whole.hierarchy, whole.output, whole.reference, True)
    rows = np.array([21, 0, 7, 7, 13])
    for name in whole.names:
        np.testing.assert_array_equal(small.take(name, rows), whole.take(name, rows))
    assert small._kept_bytes == 0


def test_gathered_rows_give_way_to_a_column_that_fits(monkeypatch):
    n = 200_000
    cells, mesh = _cells(n, monkeypatch, "1")
    rows = np.arange(0, n, 20)
    cells.take("vx", rows)                           # 1.6 MB column: gathered, rows cached
    assert cells._sample_bytes > 0 and cells._kept == {}
    cells._budget = 8 * n + 50_000                   # the column fits alone, not with the rows
    np.testing.assert_array_equal(cells.take("vx", rows), _expected(n)["vx"][rows])
    assert "vx" in cells._kept and cells._samples == {}
    assert cells.kept_bytes() <= cells._budget


def test_no_rows_read_nothing(monkeypatch):
    cells, mesh = _cells(1000, monkeypatch, "0")
    assert cells.take("x", np.empty(0, dtype=np.int64)).size == 0
    assert cells.take("level", []).dtype == np.int16 and mesh.passes == 0


@pytest.mark.parametrize("mode", ["take", "column"])
def test_an_uncached_read_does_not_depend_on_what_another_thread_cached(mode):
    """Between the budget check and the uncached read another request may
    release the cache and fill the geometry: the read still returns its own
    geometry (it used to raise KeyError('x'))."""
    import threading
    mesh = _Mesh(1000)
    cells = AmrCells(mesh, mesh, "", False)
    cells._budget = 26 * mesh.n
    cells.take("density", [0])                  # what is kept leaves no room for the geometry
    original = cells._whole
    refused, resume, errors = threading.Event(), threading.Event(), []

    def paused_whole(name):
        result = original(name)
        if name == "x" and result is None and threading.current_thread().name == "reader":
            refused.set()
            assert resume.wait(5)
        return result

    cells._whole = paused_whole
    expected = _expected(mesh.n)["x"]

    def read():
        try:
            got = cells.take("x", np.arange(400)) if mode == "take" else cells.column("x")
            np.testing.assert_array_equal(got, expected[:400] if mode == "take" else expected)
        except Exception as exc:   # noqa: BLE001
            errors.append(exc)

    reader = threading.Thread(target=read, name="reader")
    reader.start()
    assert refused.wait(5)
    cells.release()
    cells.take("x", [0])                        # another request caches the geometry
    resume.set()
    reader.join(5)
    assert errors == []
