"""Sum and percentiles of a selection (issue #414), and the copilot's
catalogue_summary of the rows a window selected."""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pandas as pd
import pytest


def _streamed(values, percentiles, field_range=None, pieces=7, progress=None):
    """The accumulator over ``values`` cut in uneven chunks."""
    from app.routers.catalogue import _diagnostic_accumulate

    values = np.asarray(values, dtype=np.float64)
    cuts = np.linspace(0, len(values), pieces + 1).astype(int)

    def chunks():
        for a, b in zip(cuts[:-1], cuts[1:]):
            yield values[a:b], None

    return _diagnostic_accumulate(chunks, field_range, 16, False, percentiles=percentiles,
                                  progress=progress)


def _asked(result):
    return {p["percentile"]: p["value"] for p in result["percentiles"]}


def test_sum_is_the_total_of_the_finite_values_and_no_percentile_is_not_asked():
    result = _streamed([1.0, 2.0, 3.0, 4.0, np.nan], [])
    assert result["sum"] == pytest.approx(10.0)
    assert result["percentiles"] == []


@pytest.mark.parametrize("scale", ["linear", "log"])
def test_percentiles_match_numpy_whatever_the_chunking(scale):
    rng = np.random.default_rng(414)
    values = rng.normal(5.0, 2.0, 200_000)
    if scale == "log":
        values = 10.0 ** rng.uniform(-8, 12, 200_000)   # 20 decades: gas to stars
    asked = [1.0, 16.0, 50.0, 84.0, 99.0]
    got = _asked(_streamed(values, asked))
    ordered = np.sort(values)
    for p in asked:
        # A percentile read from the cumulative counts may differ from numpy's
        # interpolation by the gap between neighbouring values: it lies among them.
        k = int(p / 100.0 * len(values))
        assert ordered[k - 2] <= got[p] <= ordered[k + 2], (scale, p)


def test_percentiles_ignore_nonfinite_values_and_a_constant_column():
    got = _asked(_streamed([np.nan, np.inf, 3.0, 3.0, 3.0], [10.0, 50.0, 90.0], pieces=2))
    assert got == {10.0: 3.0, 50.0: 3.0, 90.0: 3.0}


def test_percentiles_with_a_given_histogram_range_and_monotonic_progress():
    values = np.arange(1.0, 1001.0)
    seen = []
    result = _streamed(values, [50.0], field_range=(0.0, 2000.0), progress=seen.append)
    assert _asked(result)[50.0] == pytest.approx(500.0, abs=0.01)
    assert sum(result["counts"]) == 1000       # the histogram is still made
    assert seen and max(seen) == 1.0 and seen == sorted(seen)


def _entry(frame):
    return {"kind": "catalogue", "format": "csv", "dataframe": frame,
            "fields": [{"name": name, "type": "float" if frame[name].dtype.kind == "f" else "string"}
                       for name in frame.columns]}


def test_the_diagnostics_request_refuses_percentiles_outside_the_open_interval():
    from app.routers.catalogue import _run_diagnostics
    from app.schemas import CatalogueDiagnosticsRequest

    entry = _entry(pd.DataFrame({"m": [1.0, 2.0, 3.0, 4.0]}))
    ok = _run_diagnostics(entry, CatalogueDiagnosticsRequest(
        dataset_id="d", field="m", percentiles=[50.0]))
    assert ok.sum == pytest.approx(10.0)
    assert ok.percentiles[0].percentile == 50.0
    assert 2.0 <= ok.percentiles[0].value <= 3.0
    for bad in ([0.0], [100.0], [float("nan")]):
        with pytest.raises(ValueError, match="between 0 and 100"):
            _run_diagnostics(entry, CatalogueDiagnosticsRequest(
                dataset_id="d", field="m", percentiles=bad))


# ── The copilot's catalogue_summary of the window's selection ────────────────

def _context(filters):
    rng = np.random.default_rng(3)
    frame = pd.DataFrame({"x": rng.uniform(0, 10, 1000), "y": rng.uniform(0, 10, 1000),
                          "z": rng.uniform(0, 10, 1000), "m": rng.uniform(1.0, 2.0, 1000)})
    entry = _entry(frame)
    entry["_selection_filters"] = filters
    return entry, frame


def _sphere():
    from app.schemas import TabularFilter, TabularSphere
    return TabularFilter(op="inside", name="core", sphere=TabularSphere(
        fields=["x", "y", "z"], center=[5.0, 5.0, 5.0], radius=3.0))


DEMO_TABLE = Path.home() / "Downloads" / "DemoData" / "snap_comaII_z0.tbl"


@pytest.mark.skipif(not DEMO_TABLE.exists(), reason="the demo particle table is not on this machine")
def test_percentiles_of_a_real_particle_table_agree_with_numpy():
    """A few million rows through the same code path as a window's selection
    (a local check on the demo IPAC table: nothing of it is kept here)."""
    from app.dependencies import _catalogue_load_dataframe
    from app.routers.catalogue import _run_diagnostics
    from app.schemas import CatalogueDiagnosticsRequest

    frame = _catalogue_load_dataframe(DEMO_TABLE, "ipac")
    numeric = [c for c in frame.columns if pd.api.types.is_float_dtype(frame[c])]
    assert numeric
    entry = _entry(frame)
    for name in numeric[:3]:
        values = frame[name].to_numpy(dtype=np.float64)
        values = values[np.isfinite(values)]
        got = _run_diagnostics(entry, CatalogueDiagnosticsRequest(
            dataset_id="d", field=name, percentiles=[16.0, 50.0, 84.0]))
        ordered_lo, ordered_hi = np.percentile(values, [49.99, 50.01])
        assert ordered_lo <= got.percentiles[1].value <= ordered_hi, name
        assert got.sum == pytest.approx(values.sum(dtype=np.float64), rel=1e-9), name


def test_catalogue_summary_describes_the_rows_of_the_windows_selection():
    from app.assistant.tools import _catalogue_summary

    entry, frame = _context([_sphere()])
    out = _catalogue_summary(None, {"field": "m"}, entry)
    d2 = ((frame[["x", "y", "z"]] - 5.0) ** 2).sum(axis=1)
    inside = frame[d2 <= 9.0]["m"].to_numpy()
    sel = out["selection"]
    assert out["num_rows"] == 1000                 # the table stays the whole table
    assert sel["selected_rows"] == len(inside) < 1000
    assert sel["sum"] == pytest.approx(inside.sum())
    assert sel["mean"] == pytest.approx(inside.mean())
    assert sel["percentiles"]["p50"] == pytest.approx(np.median(inside), abs=0.01)
    assert set(sel["percentiles"]) == {"p1", "p16", "p50", "p84", "p99"}
    assert "core" in sel["filters"][0]


def test_catalogue_summary_counts_the_selection_without_a_field_and_refuses_a_bad_one():
    from app.assistant.tools import _catalogue_summary

    entry, _ = _context([_sphere()])
    counted = _catalogue_summary(None, {}, entry)["selection"]
    assert counted["selected_rows"] > 0 and "percentiles" not in counted
    wrong = _catalogue_summary(None, {"field": "nope"}, entry)["selection"]
    assert "not a numeric column" in wrong["error"]


def test_an_empty_selection_is_a_count_of_zero_not_an_error():
    from app.assistant.tools import _catalogue_summary
    from app.schemas import TabularFilter, TabularSphere

    entry, _ = _context([TabularFilter(op="inside", sphere=TabularSphere(
        fields=["x", "y", "z"], center=[100.0, 100.0, 100.0], radius=1.0))])
    sel = _catalogue_summary(None, {"field": "m"}, entry)["selection"]
    assert sel["selected_rows"] == 0 and sel["finite_rows"] == 0 and "error" not in sel
    assert _catalogue_summary(None, {}, entry)["selection"]["selected_rows"] == 0


def test_a_field_past_max_columns_is_still_described():
    from app.assistant.tools import _catalogue_summary

    entry, _ = _context([_sphere()])
    out = _catalogue_summary(None, {"field": "m", "max_columns": 1}, entry)
    assert out["columns_truncated"] is True
    assert out["selection"]["field"] == "m" and out["selection"]["selected_rows"] > 0


def test_catalogue_summary_without_filters_has_no_selection_block():
    from app.assistant.tools import _catalogue_summary

    entry, _ = _context([])
    out = _catalogue_summary(None, {"field": "m"}, entry)
    assert "selection" not in out and "columns_scope" not in out


def test_the_assistant_router_gives_the_tools_a_copy_with_the_filters():
    from app.routers.assistant import AssistantQueryRequest, _with_selection

    entry = {"kind": "catalogue"}
    plain = AssistantQueryRequest(question="q")
    assert _with_selection(entry, plain) is entry
    asked = AssistantQueryRequest(question="q", filters=[_sphere()])
    seen = _with_selection(entry, asked)
    assert seen is not entry and "_selection_filters" not in entry
    assert seen["_selection_filters"][0].name == "core"


def test_the_engine_resolves_the_active_dataset_to_the_entry_with_the_filters():
    from types import SimpleNamespace
    from app.routers.assistant import AssistantQueryRequest, _datasets_seen, _with_selection

    entry = {"kind": "catalogue"}
    session = SimpleNamespace(datasets={"d1": entry, "d2": {"kind": "cube"}})
    asked = AssistantQueryRequest(question="q", dataset_id="d1", filters=[_sphere()])
    seen = _datasets_seen(session, asked, _with_selection(entry, asked))
    assert "_selection_filters" in seen["d1"] and seen["d2"] is session.datasets["d2"]
    plain = AssistantQueryRequest(question="q", dataset_id="d1")
    assert _datasets_seen(session, plain, entry)["d1"] is entry
