"""validation/vr_tiers_metrics.py: the pose, the inset composite and the metrics
of the refinement-tier validation (epic #897)."""
from __future__ import annotations

import importlib.util
import math
from pathlib import Path

import numpy as np
import pytest

REPO = Path(__file__).resolve().parents[2]


def _m():
    spec = importlib.util.spec_from_file_location("vr_tiers_metrics", REPO / "validation" / "vr_tiers_metrics.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def test_the_pose_is_one_the_backend_parses() -> None:
    pytest.importorskip("vtk")
    from app.render_session import _stereo as S
    M = _m()
    p = S.parse_pose(M.headset_pose(3, 128, side=0.6, dist=0.5, offset=(-0.1, 0.0),
                                    depth={"scale": 1}, inset={"angle_deg": 36}))
    assert (p.pose_id, p.width, p.height) == (3, 128, 128) and p.inset == 36.0
    assert p.model[0, 3] == pytest.approx(-0.1) and p.model[2, 3] == pytest.approx(-0.5)
    assert p.model[0, 0] == pytest.approx(0.6)
    assert p.eyes[0].view[0, 3] == pytest.approx(M.IPD / 2)


def test_a_yawed_pose_turns_the_cube_about_its_vertical_axis() -> None:
    pytest.importorskip("vtk")
    from app.render_session import _stereo as S
    M = _m()
    p = S.parse_pose(M.headset_pose(1, 64, side=0.5, dist=1.0, yaw_deg=90.0))
    assert p.model[:3, :3] @ np.array([1.0, 0, 0]) == pytest.approx([0, 0, -0.5], abs=1e-9)
    assert p.model[:3, 3] == pytest.approx([0, 0, -1.0])


def test_the_feather_is_zero_at_the_edge_and_one_inside() -> None:
    M = _m()
    a = M.feather_alpha(100, 80, 0.15)
    assert a.shape == (80, 100)
    assert a[40, 50] == 1.0 and a[0, 0] < 0.01 and a[0, 50] < 0.05
    # rises monotonically from the left edge to the middle, symmetric
    row = a[40]
    assert (np.diff(row[:50]) >= -1e-12).all() and np.allclose(row, row[::-1])
    # the feather reaches 15 % of the shorter side (12 px here)
    assert a[40, 13] == 1.0 and a[40, 6] < 1.0


def test_the_composite_replaces_the_rectangle_and_leaves_the_rest() -> None:
    M = _m()
    base = np.full((40, 80, 3), 100, np.uint8)             # two eyes of 40 x 40
    inset = np.full((20, 40, 3), 200, np.uint8)            # two insets of 20 x 20
    rects = [{"x": 10, "y": 10, "w": 20, "h": 20}, {"x": 5, "y": 15, "w": 20, "h": 20}]
    out = M.composite_inset(base, inset, rects, 0.15)
    assert out[20, 20, 0] == pytest.approx(200)            # left eye, centre of the rectangle
    assert out[20, 40 + 15, 0] == pytest.approx(200)       # right eye
    assert out[0, 0, 0] == 100 and out[39, 79, 0] == 100   # outside
    assert 100 < out[10, 10, 0] < 200                      # on the feathered corner
    zero = M.composite_inset(base, inset, rects, 0.0 + 1e-9)
    assert zero[10, 10, 0] == pytest.approx(200, abs=1)    # no feather: hard edge


def test_psnr_and_ssim_of_known_images() -> None:
    M = _m()
    a = np.random.default_rng(0).integers(0, 256, (64, 64, 3)).astype(np.uint8)
    assert M.psnr(a, a) == math.inf and M.ssim(a, a) == pytest.approx(1.0)
    b = np.clip(a.astype(int) + 10, 0, 255)
    mse = ((a.astype(float) - b) ** 2).mean()
    assert M.psnr(a, b) == pytest.approx(10 * math.log10(255.0 ** 2 / mse))
    mask = np.zeros((64, 64), bool)
    mask[:32] = True
    assert M.psnr(a, b, mask) == pytest.approx(M.psnr(a[:32], b[:32]))
    assert M.ssim(a, b) < 1.0


def test_lit_mask_and_per_eye_rectangles() -> None:
    M = _m()
    img = np.zeros((20, 40, 3), np.uint8)
    img[5:8, 3:6] = 200                                    # left eye
    img[10:12, 30:33] = 200                                # right eye
    assert M.lit_mask(img).sum() == 9 + 6
    rects = [{"x": 0, "y": 0, "w": 10, "h": 10}, {"x": 0, "y": 0, "w": 10, "h": 10}]
    other = img.copy()
    other[5:8, 3:6] = 0                                    # left eye lost its blob
    # right eye's rectangle (rows 0..10, columns 0..10 of the eye) holds no blob: identical
    v = M.per_eye(M.psnr, img, other, rects)
    assert v > 0
    # An eye with no error is inf, and the mean of the two is inf (not the other eye's value).
    assert math.isinf(M.per_eye(M.psnr, img, img, rects)) and math.isinf(M.per_eye(M.psnr, img, other))
    same_right = img.copy()
    same_right[:, :20] = 0
    assert math.isinf(M.per_eye(M.psnr, img, same_right))
    left = M.crop_rect(M.split_eyes(img)[0], rects[0])
    assert left.shape == (10, 10, 3)


def test_depth_error_in_voxels_and_missing_samples() -> None:
    M = _m()
    ref = np.array([[1.0, 1.0, np.nan], [2.0, np.nan, 3.0]])
    got = np.array([[1.002, 1.0, 5.0], [np.nan, 4.0, 3.001]])
    e = M.depth_error(got, ref, voxel_m=0.001)
    assert e["n"] == 3
    assert e["median_vox"] == pytest.approx(1.0)            # |0.002|, 0, |0.001| -> median 1 voxel
    assert e["missing"] == pytest.approx(1 / 4)             # ref has 4 samples, got lacks (1,0)
    assert e["extra"] == pytest.approx(2 / 5)               # got has 5 samples; 5.0 and 4.0 are not in ref
    nothing = M.depth_error(np.full((2, 3), np.nan), ref, 0.001)
    assert math.isnan(nothing["median_vox"]) and nothing["missing"] == 1.0


def test_summaries_and_cells() -> None:
    M = _m()
    s = M.summarise([10.0, None, 30.0, 20.0])
    assert s == {"median": 20.0, "min": 10.0, "max": 30.0, "n": 3}
    assert M.summarise([])["median"] is None
    assert [M.fmt(x) for x in (None, math.nan, math.inf, 3, 2.345)] == ["-", "-", "inf", "3", "2.3"]


def _driver():
    spec = importlib.util.spec_from_file_location("vr_refinement_tiers", REPO / "validation" / "vr_refinement_tiers.py")
    mod = importlib.util.module_from_spec(spec)
    import sys
    sys.modules.setdefault("vr_tiers_metrics", _m())
    spec.loader.exec_module(mod)
    return mod


def _fake_raw(tier2: bool = True) -> dict:
    t1 = {"frames": 2, "t_first_ms": 100.0, "t_settled_ms": 300.0, "level_range_first": [1, 1], "blocks_first": 1,
          "level_range": [0, 1], "blocks": 8, "bytes_read": 2 * 2 ** 20, "frame_kb": 120.0, "bytes_sent_total": 1,
          "refining_at_end": False, "tier": 1, "renderer": "gpu"}
    m = {"frame_psnr": 40.0, "frame_ssim": 0.99, "lit_psnr": 35.0, "lit_fraction": 0.1, "rect_psnr": 38.0,
         "rect_ssim": 0.97, "depth_rect": {"median_vox": 0.5, "p95_vox": 2.0, "missing": 0.0, "extra": 0.0, "n": 4000}}
    rec = {"pose": "centre", "crop": False, "whole": t1, "blocks": t1, "whole_revisit": t1, "blocks_revisit": t1,
           "inset_first": {"tier": 2, "ms": 900.0, "level": 0, "region_ms": 800.0, "march_ms": [50, 50], "frame_kb": 60.0,
                           "unavailable": None, "region_bytes": 4 * 2 ** 20, "cached": False, "bytes_read": 4 * 2 ** 20},
           "inset_again": {"tier": 2, "ms": 90.0, "level": 0, "region_ms": 0.0, "march_ms": [50, 50], "frame_kb": 60.0,
                           "unavailable": None, "region_bytes": 4 * 2 ** 20, "cached": True, "bytes_read": 0},
           "still_to_inset_ms": 1500.0, "metrics": {"floor": m, "whole": m, "blocks": m}}
    if tier2:
        rec["metrics"]["inset_alone"] = m
        rec["metrics"]["inset_composite"] = m
    return {"label": "fake", "cube": "fake.fits", "shape_xyz": [8, 8, 8], "eye_px": 64, "threshold": 0.1, "vmax": 1.0,
            "env": ["VISIVO_XR_MAX_BLOCKS=16"], "budget_mib": 1, "inset_deg": 36.0, "records": [rec],
            "machine": {"cpu": "cpu", "cores": 2, "ram_gib": 8, "system": "x"}}


def test_the_report_has_a_row_per_condition_and_survives_an_unavailable_inset(tmp_path) -> None:
    T = _driver()
    rows = T.rows_of(_fake_raw())
    assert [r["cond"] for r in rows] == ["0", "1", "2", "4", "4"]
    blocks = rows[2]
    assert blocks["levels"] == "0-1" and blocks["blocks"] == 8 and blocks["bytes_read_mb"] == pytest.approx(2.0)
    assert rows[3]["bytes_read_mb"] == pytest.approx(4.0)
    assert rows[1]["depth_note"] == "" and rows[1]["depth_n"] == 4000
    assert blocks["t_revisit_ms"] == 300.0 and rows[3]["t_inset_ms"] == 900.0 and rows[3]["t_inset_again_ms"] == 90.0
    assert [r["cond"] for r in T.rows_of(_fake_raw(tier2=False))] == ["0", "1", "2"]
    out = tmp_path / "local" / "fake"
    out.mkdir(parents=True)
    import json
    (out / "raw.json").write_text(json.dumps(_fake_raw()))
    T.SUMMARY = tmp_path
    T.report(tmp_path / "local")
    text = (tmp_path / "vr_refinement_tiers.md").read_text()
    assert "## fake: 8 x 8 x 8" in text and "VISIVO_XR_MAX_BLOCKS=16" in text and "inset composited" in text
    assert (tmp_path / "vr_refinement_tiers.csv").read_text().count("\n") == 6


def test_inset_record_reads_the_backends_header_fields_and_a_kept_region_reads_nothing() -> None:
    T = _driver()
    import types
    def frame(cached):
        return types.SimpleNamespace(
            ms=30.0, nbytes=2048, header={"tier": 2}, depth_share=0.7, depth_unavailable=None, lit_share=0.1,
            volume={"level": 0, "bytes": 3 * 2 ** 20, "cached": cached, "read_ms": 0.0 if cached else 9.0,
                    "region_ms": 12.0, "march_ms": [1.0, 2.0]})
    assert T.inset_record(frame(False))["bytes_read"] == 3 * 2 ** 20
    assert T.inset_record(frame(True))["bytes_read"] == 0
    assert T.inset_record(types.SimpleNamespace(ms=1.0, nbytes=1, header={"tier": 1}, volume={}, depth_share=None,
                                                  depth_unavailable="not requested", lit_share=0.0))["bytes_read"] is None


def test_settle_gives_up_instead_of_calling_a_refining_frame_settled() -> None:
    import asyncio
    import types
    T = _driver()

    class Fake:
        name = "fake"

        async def ask(self, *a, **k):
            return types.SimpleNamespace(volume={"refining": True})

    with pytest.raises(RuntimeError, match="still refining"):
        asyncio.run(T.Driver.settle(Fake(), {}, limit=3))


def test_the_feather_is_the_pages_and_the_backends() -> None:
    """The composite's feather is the one the backend puts in the header and the
    page's shader falls back to; at known points it is the shader's smoothstep."""
    import re
    M = _m()
    js = (REPO / "backend" / "app" / "static" / "vr" / "js" / "refine-gl.js").read_text()
    fallback = float(re.search(r"header\.inset && header\.inset\.feather\) \|\| ([0-9.]+)", js).group(1))
    py = (REPO / "backend" / "app" / "render_session" / "_stereo_inset.py").read_text()
    header = float(re.search(r"^INSET_FEATHER = ([0-9.]+)", py, re.M).group(1))
    assert fallback == header == 0.15
    # A 200 x 100 rectangle: the feather is 15 % of the shorter side (100 px) = 15 px on each edge.
    a = M.feather_alpha(200, 100, header)
    ex = lambda i: min(i + 0.5, 200 - i - 0.5) / 15.0           # noqa: E731
    ey = lambda j: min(j + 0.5, 100 - j - 0.5) / 15.0           # noqa: E731
    for i, j in ((0, 50), (3, 50), (7, 50), (14, 50), (100, 0), (100, 5), (100, 50), (2, 2)):
        t = min(1.0, min(ex(i), ey(j)))
        assert a[j, i] == pytest.approx(t * t * (3 - 2 * t))
    assert a[50, 100] == 1.0


def test_depth_with_too_few_samples_or_mostly_missing_is_no_depth() -> None:
    T = _driver()
    ok = T.depth_cells({"median_vox": 0.5, "p95_vox": 2.0, "missing": 0.1, "extra": 0.0, "n": 5000})
    assert ok["depth_note"] == "" and ok["depth_med_vox"] == 0.5 and ok["depth_n"] == 5000
    assert T.depth_cells({"median_vox": 0.2, "p95_vox": 0.2, "missing": 0.1, "extra": 0, "n": 12})["depth_note"] == "no depth"
    assert T.depth_cells({"median_vox": 0.2, "p95_vox": 0.2, "missing": 0.9, "extra": 0, "n": 9000})["depth_note"] == "no depth"
    assert T.depth_cells({"median_vox": None, "p95_vox": None, "missing": 1.0, "extra": None, "n": 0})["depth_note"] == "no depth"
    assert T.depth_cells(None)["depth_note"] == ""                   # nothing was compared


def test_the_headline_gives_every_cell_its_own_baseline_and_counts_the_served_insets(tmp_path) -> None:
    import json
    T = _driver()
    full, crop = _fake_raw(), _fake_raw()
    crop["records"][0]["crop"] = True
    crop["records"][0]["metrics"]["whole"] = {**crop["records"][0]["metrics"]["whole"], "rect_psnr": 30.0}
    crop["records"][0]["inset_first"] = {**crop["records"][0]["inset_first"], "tier": 1, "unavailable": "MIP is not ray-traced"}
    raw = _fake_raw()
    raw["records"] = full["records"] + crop["records"]
    raw["env"] = []
    raw["eye_px"] = 1024
    lines = "\n".join(T.headline([raw]))
    assert "| fake | full | 38.0 | 38.0 | 38.0 | 38.0 | 38.0 | 1/1 / 1/1 |" in lines
    assert "| fake | crop | 30.0 | 38.0 | 38.0 | 38.0 | 38.0 | 0/1 / 1/1 |" in lines
    out = tmp_path / "local" / "fake"
    out.mkdir(parents=True)
    (out / "raw.json").write_text(json.dumps(raw))
    T.SUMMARY = tmp_path
    T.report(tmp_path / "local")
    assert "MIP is not ray-traced" in (tmp_path / "vr_refinement_tiers.md").read_text()


def test_a_pose_whose_inset_failed_does_not_move_the_baselines_of_the_others() -> None:
    import json
    T = _driver()
    raw = _fake_raw()
    good = raw["records"][0]
    bad = json.loads(json.dumps(good))
    bad["metrics"].pop("inset_alone")
    bad["metrics"].pop("inset_composite")
    bad["inset_first"]["tier"] = 1
    bad["inset_first"]["unavailable"] = "MIP is not ray-traced"
    for k in ("whole", "blocks", "floor"):
        bad["metrics"][k] = {**bad["metrics"][k], "rect_psnr": 10.0}
    raw["records"] = [bad, good, good]
    raw["env"], raw["eye_px"] = [], 1024
    line = [row for row in T.headline([raw]) if row.startswith("| fake | full")][0]
    assert line == "| fake | full | 38.0 | 38.0 | 38.0 | 38.0 | 38.0 | 2/3 / 3/3 |", line
