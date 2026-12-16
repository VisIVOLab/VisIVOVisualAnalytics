"""The depth layouts of validation/vr_refinement_tiers.py --encodings (issue
#953): every layout deflates to samples the page's JS decodes bit for bit, and a
lossy one is off by at most half its bin."""
from __future__ import annotations

import importlib.util
import json
import shutil
import subprocess
import sys
import zlib
from pathlib import Path

import numpy as np
import pytest

REPO = Path(__file__).resolve().parents[2]


def _tiers():
    sys.path.insert(0, str(REPO / "validation"))
    spec = importlib.util.spec_from_file_location("vr_refinement_tiers", REPO / "validation" / "vr_refinement_tiers.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _dist(h: int, w: int, seed: int = 953) -> np.ndarray:
    rng = np.random.default_rng(seed)
    d = (1.0 + np.cumsum(rng.normal(0, 0.002, (h, w)), axis=1)).astype(np.float32)
    d[rng.random((h, w)) < 0.3] = np.inf
    return d


def test_a_lossy_depth_stays_inside_its_bin_and_keeps_no_sample() -> None:
    from app.render_session import _stereo as S
    T = _tiers()
    q, _, _ = S.quantise_depth(_dist(40, 50))
    for bits in (2, 4, 6):
        c = T.coarse_depth(q, bits).astype(np.int32)
        assert (c[q == 0] == 0).all() and (c[q > 0] >= 1).all() and c.max() <= 65535
        assert np.abs(c - q.astype(np.int32))[q > 0].max() <= 1 << (bits - 1)
    full = np.full((3, 3), 65535, "<u2")
    assert (T.coarse_depth(full, 6) == 65504).all()          # the middle of the last bin, not 65536


@pytest.mark.skipif(shutil.which("node") is None, reason="node is not installed")
@pytest.mark.parametrize("shape", [(1, 1), (1, 7), (5, 1), (33, 61), (64, 128)])
def test_every_layout_is_decoded_bit_for_bit_by_the_pages_javascript(tmp_path, shape) -> None:
    from app.render_session import _stereo as S
    T = _tiers()
    h, w = shape
    manifest = []
    for tag, dist in ((f"rand-{h}x{w}", _dist(h, w)),
                      (f"empty-{h}x{w}", np.full(shape, np.inf, np.float32)),
                      (f"full-{h}x{w}", np.full(shape, 2.5, np.float32))):
        T.depth_rows(dist, tag, tmp_path, manifest, 1024, 0.001)
    mf = tmp_path / "manifest.json"
    mf.write_text(json.dumps(manifest))
    out = json.loads(subprocess.run(["node", str(REPO / "validation" / "vr_depth_decode_bench.mjs"), str(mf)],
                                    capture_output=True, text=True, check=True).stdout)
    assert out, "no result"
    for tag, variants in out.items():
        assert set(variants) == set(T.DEPTH_VARIANTS)
        assert all(v["identical"] for v in variants.values()), tag
    # The plain layout is the payload the backend sends today.
    d = _dist(h, w)
    q, _, _ = S.quantise_depth(d)
    assert T.depth_layout(q, "raw") == q.tobytes() == zlib.decompress(S.encode_depth(d)[0])
