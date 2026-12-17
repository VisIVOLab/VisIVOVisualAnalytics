"""Figures of the VR refinement-tier validation (epic #897), from the raw
numbers and images ``vr_refinement_tiers.py run`` left in ``validation/out/local``.

    python validation/figure_vr_refinement_tiers.py [--out validation/out/local] \\
        [--labels multiscale,hidisc,large,hcg44] [--montage multiscale:close-up_crop]

Drawn at the journal's double-column print width (7 in), fonts at their final
size: ``vr_refinement_tiers_montage.pdf`` (the inset's rectangle of the left eye:
reference, whole level, blocks, ray-traced inset) and
``vr_refinement_tiers_bars.pdf`` (PSNR inside the rectangle per condition and the
times to the tier-1 and tier-2 frames), and with ``--differences`` the paper's
figure ``vr_refinement_tiers_differences.pdf``: one row per case, the reference
and each tier's difference from it.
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
    r = _left_rect(raw, pname)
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


def _left_rect(raw: dict, pname: str) -> dict:
    """The inset's rectangle of the left eye for a pose of the run."""
    from app.render_session import _stereo as S  # noqa: PLC0415
    from app.render_session import _stereo_inset as I  # noqa: PLC0415
    size = raw["eye_px"]
    p = S.parse_pose(M.headset_pose(1, size, **T.POSES[pname]["pose"]))
    return dict(zip("xywh", I.inset_rects(p.eyes, size, size, raw["inset_deg"])[0]))


#: Largest difference shown, in 8-bit levels; larger ones saturate the colour map.
DIFF_MAX = 32


def differences(out: Path, cases: list[tuple[str, ...]]) -> Path:
    """One row per ``(label, tag[, name])`` (``name``: the cube's name in the
    paper, the label if left out): inside the inset's rectangle of the left
    eye, the level-0 reference and the absolute difference from it (largest
    over the colour channels) of the whole level, the tier-1 blocks and the
    tier-2 inset as the page shows it over tier 1, each with the PSNR of that
    left-eye patch (the run's ``rect_psnr`` is the mean of both eyes). The
    colour images of the tiers look alike at print size; the differences show
    where each tier corrects."""
    cols = [("whole", "whole level"), ("blocks", "tier 1: blocks"), ("composite", "tier 2: inset, as shown")]
    side = (WIDTH - 0.55) / 4
    fig, axes = plt.subplots(len(cases), 4, figsize=(WIDTH, len(cases) * (side + 0.32)),
                             squeeze=False, constrained_layout=True)
    for i, (label, tag, *name) in enumerate(cases):
        raw = json.loads((out / label / "raw.json").read_text())
        img = out / label / "img"
        pname, view = tag.rsplit("_", 1)
        r = _left_rect(raw, pname)
        name = name[0] if name else label

        def patch(key):
            im = np.asarray(Image.open(img / f"{tag}_{key}.png").convert("RGB"))
            return M.crop_rect(M.split_eyes(im)[0], r).astype(np.float32)

        ref = patch("ref")
        nx, ny, nz = raw["shape_xyz"]
        a = axes[i, 0]
        a.imshow(ref.astype(np.uint8), interpolation="nearest")
        a.set_title("level-0 reference", fontsize=6)
        a.set_ylabel(f"{name}, {nx}\u00d7{ny}\u00d7{nz}\n{pname}, {'crop' if view == 'crop' else 'whole volume'}", fontsize=6)
        for j, (key, title) in enumerate(cols, start=1):
            a = axes[i, j]
            if not (img / f"{tag}_{key}.png").exists():      # e.g. no tier-2 frame in this case
                a.set_title(title, fontsize=6)
                a.text(0.5, 0.5, "not drawn", ha="center", va="center", fontsize=6, transform=a.transAxes)
                continue
            frame = patch(key)
            im = a.imshow(np.abs(frame - ref).max(axis=2), cmap="magma", vmin=0, vmax=DIFF_MAX,
                          interpolation="nearest")
            a.set_title(f"{title}\n{M.psnr(frame, ref):.1f} dB", fontsize=6)
        for a in axes[i]:
            a.set_xticks([])
            a.set_yticks([])
        cb = fig.colorbar(plt.cm.ScalarMappable(plt.Normalize(0, DIFF_MAX), "magma"), ax=axes[i, 1:].tolist(),
                          location="right", shrink=0.9, pad=0.01, aspect=25)
        cb.ax.tick_params(labelsize=5, width=0.4, length=2)
        cb.set_label("|difference| (8-bit levels)", fontsize=5)
    path = out / "vr_refinement_tiers_differences.pdf"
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
    ap.add_argument("--differences", default="", metavar="LABEL:TAG[:NAME],...",
                    help="draw only the difference figure for these cases, e.g. hidisc:close-up_crop:Thin disc,hcg44:close-up_full:HCG 44")
    a = ap.parse_args()
    out = Path(a.out)
    if a.differences:
        print(differences(out, [tuple(c.split(":")) for c in a.differences.split(",")]))
        return 0
    print(bars(out, a.labels.split(",")))
    for m in filter(None, a.montage.split(",")):
        label, tag = m.split(":")
        print(montage(out, label, tag))
    return 0


if __name__ == "__main__":
    sys.exit(main())
