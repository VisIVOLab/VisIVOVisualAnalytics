"""validation/vr_measure_report.py on a fixture record (issue #224). The
fixture (tests/vr/measure_fixture.jsonl) was built with the page's own
recorder; measure.test.mjs checks that its frame figures are FrameStats'.
The pooled figures here are worked out by hand from its raw values."""
from __future__ import annotations

import csv
import importlib.util
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
FIXTURE = Path(__file__).resolve().parent / "vr" / "measure_fixture.jsonl"


def _report():
    spec = importlib.util.spec_from_file_location("vr_measure_report", REPO / "validation" / "vr_measure_report.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def test_definitions_are_the_pages() -> None:
    R = _report()
    # FrameStats.stats: sorted[floor(q (n - 1))]; Rolling.quantile: sorted[min(n - 1, floor(q n))].
    assert R.frame_stats([1, 2, 3, 4])["p50"] == 2 and R.frame_stats([1, 2, 3, 4])["p95"] == 3
    assert R.rolling_quantile([1, 2, 3, 4], 0.5) == 3 and R.rolling_quantile([1, 2, 3, 4], 0.95) == 4
    assert R.frame_stats([0, 1000, 5]) == {"n": 1, "mean": 5, "p50": 5, "p95": 5}     # FrameStats keeps 0 < v < 1000
    assert R.missed_pct([10, 21, 22], 72) == pytest.approx(200 / 3)
    assert R.missed_pct([10, 21], 0) is None


def test_the_fixture_gives_the_tables_worked_out_by_hand(tmp_path) -> None:
    R = _report()
    assert R.main([str(FIXTURE), "--out", str(tmp_path)]) == 0
    rows = {(r["condition"], r["phase"]): r for r in csv.DictReader(open(tmp_path / "per_phase.csv"))}
    # The lead-in is left out; local/still pools 3 samples, 24 intervals.
    assert set(rows) == {("local", "still"), ("jpeg", "still"), ("session:local", "-")}
    loc = rows[("local", "still")]
    assert loc["samples"] == "3" and loc["frames"] == "24"
    assert float(loc["frame_mean_ms"]) == pytest.approx(363.7 / 24, abs=0.005)
    assert float(loc["frame_p50_ms"]) == 13.9 and float(loc["frame_p95_ms"]) == 14.0
    assert float(loc["missed_pct"]) == pytest.approx(100 * 2 / 24, abs=0.005)      # 30 and 28 ms > 1.5 × 13.89
    assert float(loc["fps"]) == pytest.approx(1000 / (363.7 / 24), abs=0.005)
    assert loc["held_equal"] == "yes"
    jp = rows[("jpeg", "still")]
    assert jp["pose_frame_n"] == "9" and float(jp["pose_frame_p50_ms"]) == 110 and float(jp["pose_frame_p95_ms"]) == 200
    assert jp["stop_first_n"] == "2" and float(jp["stop_first_p50_ms"]) == 170
    assert jp["stop_full_n"] == "1" and float(jp["stop_full_p50_ms"]) == 210
    assert float(jp["via_jpeg_pct"]) == 100
    assert jp["held_equal"] == "no: look"            # the fixture's last jpeg sample has another look
    md = (tmp_path / "report.md").read_text()
    assert "Loads: 1 (failed 0), p50 2400 ms" in md and "Pairing link: down 1, up 1" in md
    assert (tmp_path / "frame_time.png").stat().st_size > 5000


def test_a_gap_told_between_samples_marks_the_phase_not_held() -> None:
    R = _report()
    p = {"condition": "webrtc", "phase": "still", "part": "measure"}
    rec = {"id": "x", "samples": [{"k": "s", "proto": p, "iv": [14] * 72, "frames": {"n": 72, "target_hz": 72},
                                   "refine": {"via": "webrtc"}}],
           "events": [{"k": "e", "name": "condition-degraded", "proto": p, "data": p}]}
    assert R.summarise(rec)[0]["held_equal"] == "no: transport"
    rec["events"] = []
    assert R.summarise(rec)[0]["held_equal"] == "yes"


def _gpu_record(tmp_path: Path) -> Path:
    """A record with the page's GPU figures (issue #894): a capacity of 20 MB
    held throughout, an overlay added then removed, a transient peak between
    two samples (seen only in gpu.peak)."""
    import json
    lines = [{"k": "h", "format": "visivo-vr-measure/1", "record": "20261213-100000-0000abcd", "started": "2026-12-13T10:00:00Z"}]
    states = [
        ({"volume": 20_000_000, "mask": 4_000_000, "ui": 1_000_000}, 25_000_000),
        ({"volume": 20_000_000, "mask": 4_000_000, "overlay": 3_000_000, "ui": 1_000_000}, 40_000_000),
        ({"volume": 20_000_000, "mask": 4_000_000, "ui": 1_500_000}, 40_000_000),
    ]
    for i, (kinds, peak) in enumerate(states):
        lines.append({"k": "s", "t": 1000.0 * (i + 1), "dur": 1000.0, "iv": [14] * 70, "frames": {"n": 70, "target_hz": 0},
                      "gpu": {"bytes": sum(kinds.values()), "peak": peak, "page_peak": 50_000_000, "kinds": kinds,
                              "objects": 40, "resets": 0}})
    p = tmp_path / "vr-measure-20261213-100000-0000abcd.jsonl"
    p.write_text("\n".join(json.dumps(x) for x in lines) + "\n")
    return p


def test_gpu_bytes_by_kind_and_the_peak(tmp_path) -> None:
    R = _report()
    rec = R.read_record(_gpu_record(tmp_path))
    g = R.record_gpu(rec)
    assert g["samples"] == 3
    assert g["peak"] == 40_000_000                  # the transient, not the sampled maximum (28 MB)
    assert g["bytes_max"] == 28_000_000 and g["bytes_min"] == 25_000_000 and g["last_bytes"] == 25_500_000
    assert g["kinds_max"] == {"volume": 20_000_000, "mask": 4_000_000, "ui": 1_500_000, "overlay": 3_000_000}
    assert g["kinds_last"] == {"volume": 20_000_000, "mask": 4_000_000, "ui": 1_500_000}
    row = R.summarise(rec)[0]
    assert row["gpu_bytes_max"] == 28_000_000 and row["gpu_peak_bytes"] == 40_000_000
    out = tmp_path / "out"
    assert R.main([str(tmp_path / "vr-measure-20261213-100000-0000abcd.jsonl"), "--out", str(out), "--no-plot"]) == 0
    rows = list(csv.DictReader(open(out / "gpu_by_kind.csv")))
    by = {r["kind"]: r for r in rows}
    assert by["overlay"]["last_bytes"] == "0" and by["overlay"]["max_bytes"] == "3000000"
    assert by["total"]["peak_bytes"] == "40000000" and by["total"]["last_bytes"] == "25500000"
    md = (out / "report.md").read_text()
    assert "GPU memory (the page's own textures and buffers, 3 samples): peak 40.0 MB" in md
    assert "volume 20.0 MB (20.0 MB)" in md and "overlay 3.0 MB (0.0 MB)" in md


def test_a_record_without_gpu_figures_still_reports(tmp_path) -> None:
    R = _report()
    rec = R.read_record(FIXTURE)
    assert R.record_gpu(rec) is None
    assert all(r["gpu_bytes_max"] is None and r["gpu_peak_bytes"] is None for r in R.summarise(rec))
    assert R.main([str(FIXTURE), "--out", str(tmp_path), "--no-plot"]) == 0
    assert "GPU memory: not in this record" in (tmp_path / "report.md").read_text()
    assert list(csv.DictReader(open(tmp_path / "gpu_by_kind.csv"))) == []


def _phase_record(header_gpu=None, resets=(0, 0, 0, 0), events=(), windows=False) -> dict:
    """Two phases in one record: phase A reaches 90 MB between its samples,
    phase B holds 30 MB with a 35 MB transient between its samples; gpu.peak
    is the record's running maximum, so B's samples still carry A's 90 MB.
    With `windows`, each sample carries gpu.window_peak (the page's since
    #894's review); without, the record is an older one."""
    a = {"condition": "local", "phase": "move", "part": "measure"}
    b = {"condition": "local", "phase": "still", "part": "measure"}
    lead = {"condition": "local", "phase": "still", "part": "lead-in"}
    seq = [(a, 40_000_000, 90_000_000, 90_000_000), (a, 50_000_000, 90_000_000, 50_000_000),
           (lead, 30_000_000, 90_000_000, 50_000_000), (b, 30_000_000, 90_000_000, 30_000_000),
           (b, 30_000_000, 90_000_000, 35_000_000)]
    samples = []
    for i, (p, by, pk, win) in enumerate(seq):
        g = {"bytes": by, "peak": pk, "page_peak": pk, "kinds": {"volume": by}, "objects": 3,
             "resets": resets[min(i, len(resets) - 1)]}
        if windows:
            g["window_peak"] = win
        samples.append({"k": "s", "t": 1000.0 * (i + 1), "dur": 1000.0, "proto": p, "iv": [14] * 70,
                        "frames": {"n": 70, "target_hz": 0}, "gpu": g})
    return {"id": "r", "header": {"gpu": header_gpu} if header_gpu else {}, "samples": samples, "events": list(events)}


def test_each_phase_reports_its_own_gpu_peak() -> None:
    R = _report()
    rows = {r["phase"]: r for r in R.summarise(_phase_record({"bytes": 20_000_000, "resets": 0}, windows=True))}
    assert rows["move"]["gpu_peak_bytes"] == 90_000_000 and rows["move"]["gpu_peak_from"] == "window"
    assert rows["still"]["gpu_peak_bytes"] == 35_000_000     # B's own transient, exact; A's 90 MB not in it
    # An older record (no window_peak): a lower bound, still without A's peak.
    rows = {r["phase"]: r for r in R.summarise(_phase_record({"bytes": 20_000_000, "resets": 0}))}
    assert rows["move"]["gpu_peak_bytes"] == 90_000_000      # reached in A's first window
    assert rows["still"]["gpu_peak_bytes"] == 30_000_000     # A's peak does not leak into B (B's 35 MB unseen)
    assert rows["still"]["gpu_peak_from"] == "lower bound"
    assert rows["still"]["gpu_bytes_max"] == 30_000_000
    assert R.record_gpu(_phase_record())["peak"] == 90_000_000   # the record's own, kept apart
    # Without the header's start, the first window's rise still counts.
    rows = {r["phase"]: r for r in R.summarise(_phase_record())}
    assert rows["move"]["gpu_peak_bytes"] == 90_000_000 and rows["still"]["gpu_peak_bytes"] == 30_000_000


def test_a_transient_rise_in_a_later_phase_is_its_own() -> None:
    R = _report()
    rec = _phase_record({"bytes": 20_000_000, "resets": 0})
    rec["samples"][4]["gpu"]["peak"] = 120_000_000           # B rose past A between its two samples
    rows = {r["phase"]: r for r in R.summarise(rec)}
    assert rows["move"]["gpu_peak_bytes"] == 90_000_000 and rows["still"]["gpu_peak_bytes"] == 120_000_000


def test_context_losses_are_the_records_own() -> None:
    R = _report()
    # Two losses before the record (page counter 2 at its start), one within it.
    assert R.record_gpu(_phase_record({"bytes": 0, "resets": 2}, resets=(2, 2, 3)))["context_losses"] == 1
    # A loss before the first sample but after the start is seen through the header.
    assert R.record_gpu(_phase_record({"bytes": 0, "resets": 2}, resets=(3,)))["context_losses"] == 1
    # Older records without the header's count: last less first.
    assert R.record_gpu(_phase_record(None, resets=(5, 5, 6, 7)))["context_losses"] == 2


def test_a_refused_allocation_is_flagged(tmp_path) -> None:
    R = _report()
    ev = {"k": "e", "t": 1500.0, "name": "gpu-alloc-failed", "data": {"kind": "volume", "bytes": 404_750_336, "dims": [512, 512, 512]}}
    g = R.record_gpu(_phase_record({"bytes": 0, "resets": 0}, events=[ev]))
    assert g["alloc_failed"] == 1 and g["alloc_failed_max_bytes"] == 404_750_336
    assert R.record_gpu(_phase_record())["alloc_failed"] == 0
