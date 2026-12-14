"""Figures of the VR refinement-tier validation (epic #897), from the raw
numbers and images ``vr_refinement_tiers.py run`` left in ``validation/out/local``.

    python validation/figure_vr_refinement_tiers.py [--out validation/out/local] \\
        [--labels multiscale,hidisc,large,hcg44] [--montage multiscale:close-up_crop]

Drawn at the journal's double-column print width (7 in), fonts at their final
size: ``vr_refinement_tiers_montage.pdf`` (the inset's rectangle of the left eye:
reference, whole level, blocks, ray-traced inset) and
``vr_refinement_tiers_bars.pdf`` (PSNR inside the rectangle per condition and the
times to the tier-1 and tier-2 frames).
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import vr_refinement_tiers as T  # noqa: E402
import vr_tiers_metrics as M  # noqa: E402

WIDTH = 7.0
# Okabe-Ito: whole level, blocks, ray-traced inset.
COLOURS = {"whole": "#0072B2", "blocks": "#E69F00", "inset": "#009E73"}
plt.rcParams.update({"font.size": 7, "axes.labelsize": 7, "axes.titlesize": 7, "xtick.labelsize": 6,
                     "ytick.labelsize": 6, "legend.fontsize": 6, "axes.linewidth": 0.5, "pdf.fonttype": 42})


def montage(out: Path, label: str, tag: str) -> Path:
    raw = json.loads((out / label / "raw.json").read_text())
    img = out / label / "img"
    pname, view = tag.rsplit("_", 1)
    rec = next(r for r in raw["records"] if r["pose"] == pname and r["crop"] == (view == "crop"))
    size = raw["eye_px"]
    from app.render_session import _stereo as S  # noqa: PLC0415
    from app.render_session import _stereo_inset as I  # noqa: PLC0415
    p = S.parse_pose(M.headset_pose(1, size, **T.POSES[pname]["pose"]))
    r = dict(zip("xywh", I.inset_rects(p.eyes, size, size, raw["inset_deg"])[0]))
    names = [("ref", "level-0 reference"), ("whole", f"whole level {rec['whole']['level_range'][0]}"),
             ("blocks", f"blocks, level {'-'.join(str(x) for x in dict.fromkeys(rec['blocks']['level_range']))}"),
             ("inset", "ray-traced inset")]
    fig, axes = plt.subplots(1, 4, figsize=(WIDTH, WIDTH / 4 + 0.25), constrained_layout=True)
    for ax, (key, title) in zip(axes, names):
        im = np.asarray(Image.open(img / f"{tag}_{key}.png"))
        if key == "inset":
            patch = im[:r["h"], :r["w"]]
        else:
            patch = M.crop_rect(M.split_eyes(im)[0], r)
        m = rec["metrics"].get("inset_alone" if key == "inset" else key)
        ax.imshow(patch, interpolation="nearest")
        ax.set_xticks([])
        ax.set_yticks([])
        ax.set_title(title + (f"\n{m['rect_psnr']:.1f} dB" if m else ""), fontsize=6)
    path = out / f"vr_refinement_tiers_montage_{label}_{tag}.pdf"
    fig.savefig(path, dpi=300)
    plt.close(fig)
    return path


def bars(out: Path, labels: list[str]) -> Path:
    raws = [json.loads((out / l / "raw.json").read_text()) for l in labels]
    fig, axes = plt.subplots(2, len(raws), figsize=(WIDTH, 3.4), constrained_layout=True, squeeze=False)
    for j, raw in enumerate(raws):
        recs = raw["records"]
        x = np.arange(len(recs))
        top, bottom = axes[0, j], axes[1, j]
        w = 0.27
        for k, (key, name) in enumerate((("whole", "whole level"), ("blocks", "blocks"), ("inset_composite", "inset (as shown)"))):
            vals = [r["metrics"][key]["rect_psnr"] if key in r["metrics"] else np.nan for r in recs]
            top.bar(x + (k - 1) * w, vals, w, color=COLOURS[key.split("_")[0]], label=name, linewidth=0)
        lo = np.nanmin([r["metrics"]["whole"]["rect_psnr"] for r in recs])
        top.set_ylim(max(0, lo - 6), np.nanmax([r["metrics"]["floor"]["rect_psnr"] for r in recs]) + 5)
        top.set_title(f"{raw['label']}  {raw['shape_xyz'][0]}x{raw['shape_xyz'][1]}x{raw['shape_xyz'][2]}", fontsize=7)
        if j == 0:
            top.set_ylabel("PSNR in the inset rectangle (dB)")
            top.legend(frameon=False, loc="upper left", ncol=3, handlelength=1, columnspacing=0.8)
        top.set_xticks([])
        for k, (vals, name, c) in enumerate((
                ([r["blocks"]["t_settled_ms"] for r in recs], "tier 1 settled", COLOURS["blocks"]),
                ([np.nan if r["still_to_inset_ms"] is None else r["still_to_inset_ms"] for r in recs], "still to inset (600 ms dwell included)", COLOURS["inset"]))):
            bottom.bar(x + (k - 0.5) * 0.4, vals, 0.4, color=c, label=name, linewidth=0)
        bottom.set_yscale("log")
        bottom.set_xticks(x)
        short = {"centre": "ctr", "off-centre": "off", "close-up": "cls"}
        bottom.set_xticklabels([f"{short[r['pose']]}\n{'crop' if r['crop'] else 'full'}" for r in recs], fontsize=5)
        bottom.set_ylim(None, bottom.get_ylim()[1] * 4)
        if j == 0:
            bottom.set_ylabel("time from the still pose (ms)")
            bottom.legend(frameon=False, loc="upper left", handlelength=1, fontsize=5, ncol=1)
    path = out / "vr_refinement_tiers_bars.pdf"
    fig.savefig(path, dpi=300)
    plt.close(fig)
    return path


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=str(HERE / "out" / "local"))
    ap.add_argument("--labels", default="multiscale,hidisc,large,hcg44")
    ap.add_argument("--montage", default="multiscale:close-up_crop")
    a = ap.parse_args()
    out = Path(a.out)
    print(bars(out, a.labels.split(",")))
    for m in filter(None, a.montage.split(",")):
        label, tag = m.split(":")
        print(montage(out, label, tag))
    return 0


if __name__ == "__main__":
    sys.exit(main())
