"""Quality and cost of the VR refinement tiers against a level-0 reference
(epic #897, phase 3, headless part).

For fixed headset poses of one out-of-core cube, the frames of

  1  whole level          VISIVO_XR_BLOCKS=0 (the old path: one pyramid level)
  2  blocks               view-dependent pyramid blocks, tier 1 (#895)
  3  blocks + crop        the same with the headset's clipping box
  4  ray-traced inset     tier 2 (#896), alone in its rectangle and composited
                          over the tier-1 frame as the page draws it
  1c whole level + crop   (the fair baseline of 3)

are compared with a level-0 reference of the same pose, look and crop: the
backend's own whole-level stereo frame with the GPU budget raised until level 0
fits as one block (so the only difference is the level). Everything is drawn by
the backend's render session (``RenderSessionProcess``, the object the headset's
WebSocket drives) from a pyramid the app's own writer built; this script sends
``xr_pose`` commands as the page does (the same pose again while a frame says
``refining``; the inset after the view has been still) and measures the frames.

    VISIVO_TOKEN=test PYTHONPATH=backend python validation/vr_refinement_tiers.py run \\
        --cube CUBE.fits --label multiscale --threshold 0.1 --vmax 1 --budget-mib 2048 \\
        [--eye 1024] [--pyramid-dir DIR] [--out validation/out/local] [--no-reference]
    python validation/vr_refinement_tiers.py report [--out validation/out/local]

``run`` writes ``OUT/LABEL/raw.json`` (and the images); ``report`` collects the
``raw.json`` of every label into ``validation/out/vr_refinement_tiers.{md,csv}``.
The reference's quality is JPEG 100, the compared frames' the page's 95.

The looks of the inset (issue #939): ``run ... --modes mip,minip,iso,clip`` draws,
instead of the tiers above, the same three poses in each of those looks (the
mapper's maximum and minimum intensity blends, the isosurface at
``--threshold`` (against the cube in core: its level 0; the inset is drawn only
where the cube's surface comes from a coarser proxy, so use a cube over 256^3), a slanted clipping plane through the middle with its section)
by a level-0 GPU reference, the tier-1 blocks frame and the ray-traced inset
over it, and writes ``OUT/LABEL-modes/modes.json`` and a table: the PSNR in the
inset rectangle (tier 1 alone, the composite the page shows, the inset alone)
and the depth error where the look has a depth (MIP and MinIP have none, the
mapper writes none).

``run ... --encodings`` (issue #938) measures the inset's encodings instead: per
pose, the bytes, encode time and PSNR / SSIM in the inset rectangle against the
level-0 frame for JPEG 95 (the old default), WebP at several qualities and
lossless WebP, written to ``OUT/LABEL-encodings/encodings.json``. The same
mode (issue #953) measures the depth payload of the settled tier-1 frame and of
the inset, at depth scale 1 and at the page's 4: bytes and backend encode time of
the current ``u16-zlib`` and of lossless variants (a predictor, byte planes, both),
and the page's own decode time (``vr_depth_decode_bench.mjs``, Node and the same
``refine.js`` the page loads), with the decoded array checked bit for bit.
"""
from __future__ import annotations

import argparse
import asyncio
import contextlib
import csv
import io
import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import vr_tiers_metrics as M  # noqa: E402

DEFAULT_OUT = HERE / "out" / "local"
SUMMARY = HERE / "out"
INSET_DEG = 36.0              # the page's default (refine.js INSET_DEFAULTS)
STILL_DWELL_MS = 600.0        # the page asks for the inset after this much stillness
SIDE_M = 0.6

#: The poses: where the cube is, and the clipping box of the "crop" variant
#: (fractions of the cube along x, y, spectral z).
POSES = {
    "centre": dict(pose=dict(side=SIDE_M, dist=0.55, offset=(0.0, 0.0), yaw_deg=25.0),
                   crop={"min": [0.25, 0.25, 0.25], "max": [0.75, 0.75, 0.75]}),
    "off-centre": dict(pose=dict(side=SIDE_M, dist=0.55, offset=(-0.2, 0.05), yaw_deg=25.0),
                       crop={"min": [0.55, 0.25, 0.25], "max": [1.0, 0.75, 0.75]}),
    "close-up": dict(pose=dict(side=1.0, dist=0.45, offset=(0.0, 0.0), yaw_deg=15.0),
                     crop={"min": [0.35, 0.35, 0.35], "max": [0.6, 0.6, 0.6]}),
}


def machine() -> dict:
    def sysctl(k):
        try:
            return subprocess.run(["sysctl", "-n", k], capture_output=True, text=True).stdout.strip()
        except OSError:
            return ""

    def proc(path, key):          # Linux (a container): /proc/cpuinfo, /proc/meminfo
        try:
            for line in Path(path).read_text().splitlines():
                if line.startswith(key):
                    return line.split(":", 1)[1].strip()
        except OSError:
            pass
        return ""
    ram = int(sysctl("hw.memsize") or 0) or int((proc("/proc/meminfo", "MemTotal") or "0 kB").split()[0]) * 1024
    return {"system": platform.platform(),
            "cpu": sysctl("machdep.cpu.brand_string") or proc("/proc/cpuinfo", "model name") or platform.machine(),
            "cores": os.cpu_count(), "ram_gib": round(ram / 2 ** 30)}


def fits_shape(path: str) -> tuple[int, int, int]:
    from astropy.io import fits
    h = fits.getheader(path)
    return tuple(int(h[f"NAXIS{i}"]) for i in (1, 2, 3))      # x, y, z


def set_env(*, blocks: bool, budget_bytes: int, pyramid_dir: str | None, raytrace_gib: float | None,
            extra: dict | None = None, in_core: bool = False) -> None:
    """What the render child reads when it starts (``extra``: further variables,
    e.g. VISIVO_XR_MAX_BLOCKS, set for this session only)."""
    for k in ("VISIVO_XR_MAX_BLOCKS", "VISIVO_RENDER_OOC_NODE"):
        os.environ.pop(k, None)
    os.environ.update(extra or {})
    # ``in_core``: the whole cube in memory, so an isosurface is made from level 0
    # (out of core it is made from the pyramid's coarse proxy, at any budget).
    os.environ["VISIVO_RENDER_OUT_OF_CORE_BYTES"] = str(1 << 60) if in_core else "1"
    os.environ["VISIVO_RENDER_OOC_BUDGET_BYTES"] = str(int(budget_bytes))
    os.environ["VISIVO_XR_BLOCKS"] = "1" if blocks else "0"
    if pyramid_dir:
        os.environ["VISIVO_PYRAMID_DIR"] = pyramid_dir
    if raytrace_gib:
        os.environ["VISIVO_VR_RAYTRACE_BYTES"] = str(int(raytrace_gib * 2 ** 30))


class Frame:
    """One decoded stereo frame and what it cost."""

    def __init__(self, raw, ms: float):
        from app.render_session import _stereo as S
        if raw.error:
            raise RuntimeError(f"frame error: {raw.error} ({raw.code})")
        self.header = raw.header
        self.ms = ms
        self.nbytes = len(raw.to_bytes())
        self.color_bytes = len(raw.color)
        self.img = np.asarray(Image.open(io.BytesIO(raw.color)).convert("RGB"))
        d = raw.header.get("depth")
        self.depth = S.decode_depth(raw.depth, d["width"], d["height"], d["z_near"], d["z_far"]) if d and raw.depth else None
        self.depth_kb = len(raw.depth) / 1024 if raw.depth else 0.0
        self.volume = raw.header.get("volume") or {}
        # What the header says about the depth, and how much of the picture has a sample.
        self.depth_unavailable = raw.header.get("depth_unavailable")
        self.depth_source = (raw.header.get("depth") or {}).get("source")
        self.depth_share = float(np.isfinite(self.depth).mean()) if self.depth is not None else None
        self.lit_share = float((self.img.max(axis=2) > 6).mean())


class Driver:
    """One render session and the poses sent to it."""

    def __init__(self, name: str, cube: str, env: dict, eye: int):
        self.name, self.cube, self.env, self.eye = name, cube, env, eye
        self.n = 0
        self.session = None

    async def __aenter__(self):
        from app.render_session._process import RenderSessionProcess
        set_env(**self.env)
        self.session = RenderSessionProcess(f"tiers-{self.name}", self.cube)
        await self.session.initialize()
        return self

    async def __aexit__(self, *_):
        await self.session.close()

    async def command(self, c: dict) -> None:
        await self.session.apply_command(c)

    def pose(self, pose_kw: dict, **extra) -> dict:
        self.n += 1
        return M.headset_pose(self.n, self.eye, **pose_kw, depth={"scale": 1}, **extra)

    async def ask(self, pose_kw: dict, **extra) -> Frame:
        cmd = self.pose(pose_kw, **extra)
        t0 = time.perf_counter()
        await self.session.apply_command(cmd)
        raw = await self.session.render_frame()
        return Frame(raw, 1000 * (time.perf_counter() - t0))

    async def settle(self, pose_kw: dict, limit: int = 40, **extra) -> list[Frame]:
        """The page's behaviour at a new still pose: ask again while the frame
        says it is ``refining``."""
        frames = [await self.ask(pose_kw, **extra)]
        while frames[-1].volume.get("refining") and len(frames) < limit:
            frames.append(await self.ask(pose_kw, **extra))
        if frames[-1].volume.get("refining"):
            raise RuntimeError(f"{self.name}: still refining after {limit} frames of the same pose")
        return frames

    async def inset(self, pose_kw: dict, quality: int = 95, fmt: str = "jpeg") -> Frame:
        return await self.ask(pose_kw, quality=quality, frame_color="jpeg",
                              inset={"angle_deg": INSET_DEG, "format": fmt})


def look(threshold: float, vmax: float) -> dict:
    """The look every condition draws with, through the session's own
    ``set_transfer_functions`` (what the VR page sends for a volume): nothing
    below ``threshold``, then a warm colour ramp and an opacity ramp from 0.08
    to 0.8 at ``vmax``. Bright enough that the frame is not mostly background."""
    t, v = threshold, vmax
    return {"type": "set_transfer_functions",
            "color": [[0.0, 0, 0, 0], [t, 0.25, 0.05, 0.0], [t + 0.35 * (v - t), 0.9, 0.4, 0.05], [v, 1.0, 1.0, 0.8]],
            "opacity": [[0.0, 0.0], [t, 0.0], [t * 1.001, 0.08], [v, 0.8]]}


def tier1_record(frames: list[Frame]) -> dict:
    last, first = frames[-1], frames[0]
    return {"frames": len(frames), "t_first_ms": first.ms, "t_settled_ms": sum(f.ms for f in frames),
            "level_range_first": first.volume.get("level_range"), "blocks_first": first.volume.get("blocks"),
            "level_range": last.volume.get("level_range"), "blocks": last.volume.get("blocks"),
            "bytes_read": sum(f.volume.get("bytes_read") or 0 for f in frames),
            "frame_kb": last.nbytes / 1024, "bytes_sent_total": sum(f.nbytes for f in frames),
            "refining_at_end": bool(last.volume.get("refining")), "tier": last.header.get("tier"),
            "renderer": last.volume.get("renderer"), "depth_unavailable": last.depth_unavailable,
            "depth_source": last.depth_source, "depth_share": last.depth_share, "lit_share": last.lit_share}


def inset_record(f: Frame) -> dict:
    v = f.volume
    # The region's size and whether it was read now (a kept region reads nothing).
    return {"tier": f.header.get("tier"), "ms": f.ms, "level": v.get("level"),
            "region_ms": v.get("region_ms"), "read_ms": v.get("read_ms"), "march_ms": v.get("march_ms"),
            "frame_kb": f.nbytes / 1024, "unavailable": f.header.get("inset_unavailable"),
            "region_bytes": v.get("bytes"), "cached": v.get("cached"), "depth_share": f.depth_share,
            "depth_unavailable": f.depth_unavailable, "lit_share": f.lit_share,
            "bytes_read": 0 if v.get("cached") else v.get("bytes")}


def image_metrics(img, ref, rects, depth=None, ref_depth=None, voxel_m=1.0, composed=None) -> dict:
    """PSNR / SSIM of ``img`` against ``ref`` over the whole frame, over the lit
    pixels (either picture off the background, grown 4 px) and inside the inset's
    rectangle, and the depth error inside the rectangle."""
    from scipy import ndimage
    lit = ndimage.binary_dilation(M.lit_mask(img, ref), iterations=4)
    out = {"frame_psnr": M.per_eye(M.psnr, img, ref), "frame_ssim": M.per_eye(M.ssim, img, ref),
           "lit_psnr": M.psnr(img, ref, lit), "lit_fraction": float(lit.mean()),
           "rect_psnr": M.per_eye(M.psnr, img, ref, rects), "rect_ssim": M.per_eye(M.ssim, img, ref, rects)}
    if depth is not None and ref_depth is not None:
        # Both eyes' rectangles pooled: one error, one missing share, one count.
        d = np.concatenate([M.crop_rect(e, r) for e, r in zip(M.split_eyes(depth), rects)], axis=1)
        rd = np.concatenate([M.crop_rect(e, r) for e, r in zip(M.split_eyes(ref_depth), rects)], axis=1)
        out["depth_rect"] = M.depth_error(d, rd, voxel_m)
    return out


def save(path: Path, img) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    Image.fromarray(np.clip(np.rint(img), 0, 255).astype(np.uint8)).save(path)


async def run_dataset(a) -> dict:
    from app.render_session import _stereo as S
    from app.render_session import _stereo_inset as I
    nx, ny, nz = fits_shape(a.cube)
    out_dir = Path(a.out) / a.label
    ref_budget = (nx + 2) * (ny + 2) * (nz + 2) * 4 * 1.02
    budget = a.budget_mib * 2 ** 20
    common = dict(pyramid_dir=a.pyramid_dir, raytrace_gib=a.raytrace_gib)
    tuned = dict(common, extra=dict(kv.split("=", 1) for kv in a.env))
    raw = {"label": a.label, "cube": os.path.basename(a.cube), "shape_xyz": [nx, ny, nz], "eye_px": a.eye,
           "threshold": a.threshold, "vmax": a.vmax, "env": a.env, "budget_mib": a.budget_mib, "machine": machine(), "loadavg": [round(x, 1) for x in os.getloadavg()], "inset_deg": INSET_DEG,
           "records": []}
    ref_env = dict(blocks=False, budget_bytes=ref_budget, **common)
    raw["no_reference"] = a.no_reference
    whole_env = dict(blocks=False, budget_bytes=budget, **tuned)
    blocks_env = dict(blocks=True, budget_bytes=budget, **tuned)
    cube_names = list(POSES)
    # ``--no-reference``: for a cube whose level 0 does not fit one GL texture (a software OpenGL
    # takes about 1.8 GiB, see _ooc.SOFTWARE_GL_BUDGET_BYTES): the times and the inset's own
    # numbers, no image comparison.
    async with (contextlib.nullcontext() if a.no_reference else Driver("ref", a.cube, ref_env, a.eye)) as ref:
        if ref:
            await ref.command(look(a.threshold, a.vmax))
        for pname, crop in [(p, c) for p in POSES for c in (False, True)]:
            spec = POSES[pname]
            pose_kw = spec["pose"]
            box = spec["crop"] if crop else None
            voxel = pose_kw["side"] / max(nx, ny, nz)
            tag = f"{pname}_{'crop' if crop else 'full'}"
            rf = r95 = None
            if ref:
                await ref.command({"type": "set_crop", "box": box})
                rf = (await ref.settle(pose_kw, quality=100))[-1]
                assert rf.volume.get("level_range") == [0, 0], f"reference is not level 0: {rf.volume}"
                save(out_dir / "img" / f"{tag}_ref.png", rf.img)
                # The floor of every comparison below: the same level-0 frame at the page's JPEG 95.
                r95 = (await ref.settle(pose_kw, quality=95))[-1]
            # Fresh whole-level and block sessions for each pose: nothing of an earlier pose
            # in their block caches (the OS cache is warm: the pyramid was just built or read).
            async with Driver("whole", a.cube, whole_env, a.eye) as whole, \
                    Driver("blocks", a.cube, blocks_env, a.eye) as blocks:
                for d in (whole, blocks):
                    await d.command(look(a.threshold, a.vmax))
                    await d.command({"type": "set_crop", "box": box})
                rec = {"pose": pname, "crop": crop,
                       "reference": ({"level_range": rf.volume["level_range"], "ms": rf.ms, "kb": rf.nbytes / 1024}
                                     if rf else None)}
                wf = await whole.settle(pose_kw, quality=95)
                bf = await blocks.settle(pose_kw, quality=95)
                rec["whole"], rec["blocks"] = tier1_record(wf), tier1_record(bf)
                parsed = S.parse_pose(blocks.pose(pose_kw))
                size = a.eye
                rects = [dict(zip("xywh", r)) for r in I.inset_rects(parsed.eyes, size, size, INSET_DEG)]
                i1 = await blocks.inset(pose_kw)
                rec["inset_first"] = inset_record(i1)
                i2 = await blocks.inset(pose_kw)
                rec["inset_again"] = inset_record(i2)
                rec["still_to_inset_ms"] = (max(STILL_DWELL_MS, rec["blocks"]["t_settled_ms"]) + i1.ms
                                            if i1.header.get("tier") == 2 else None)
                # The same pose again after another one: the sessions' block caches warm.
                other = POSES[cube_names[(cube_names.index(pname) + 1) % len(cube_names)]]["pose"]
                await whole.settle(other, quality=95)
                await blocks.settle(other, quality=95)
                rec["whole_revisit"] = tier1_record(await whole.settle(pose_kw, quality=95))
                rec["blocks_revisit"] = tier1_record(await blocks.settle(pose_kw, quality=95))
                hr = i1.header.get("inset", {}).get("eyes")
                rec["rect_matches_header"] = bool(hr) and all(
                    (h["x"], h["y"], h["w"], h["h"]) == (r["x"], r["y"], r["w"], r["h"]) for h, r in zip(hr, rects))
                if i1.header.get("tier") == 2:
                    assert rec["rect_matches_header"], f"inset rectangles differ from the header's: {hr} vs {rects}"
                wl, bl = wf[-1], bf[-1]
                save(out_dir / "img" / f"{tag}_whole.png", wl.img)
                save(out_dir / "img" / f"{tag}_blocks.png", bl.img)
                rec["metrics"] = {}
                if rf is not None:
                    rec["metrics"] = {"floor": image_metrics(r95.img, rf.img, rects, r95.depth, rf.depth, voxel),
                                      "whole": image_metrics(wl.img, rf.img, rects, wl.depth, rf.depth, voxel),
                                      "blocks": image_metrics(bl.img, rf.img, rects, bl.depth, rf.depth, voxel)}
                if i1.header.get("tier") == 2 and rf is None:
                    save(out_dir / "img" / f"{tag}_inset.png", i1.img)
                if i1.header.get("tier") == 2 and rf is not None:
                    # The inset alone against the reference's rectangle, and the page's composite.
                    zero = [dict(x=0, y=0, w=r["w"], h=r["h"]) for r in rects]
                    ref_rect = np.concatenate([M.crop_rect(e, r) for e, r in zip(M.split_eyes(rf.img), rects)], axis=1)
                    ref_dep = np.concatenate([M.crop_rect(e, r) for e, r in zip(M.split_eyes(rf.depth), rects)], axis=1)
                    m = image_metrics(i1.img, ref_rect, zero, i1.depth, ref_dep, voxel)
                    rec["metrics"]["inset_alone"] = {k: v for k, v in m.items() if k not in ("lit_fraction",)}
                    comp = M.composite_inset(bl.img, i1.img, rects, i1.header["inset"]["feather"])
                    rec["metrics"]["inset_composite"] = image_metrics(comp, rf.img, rects)
                    save(out_dir / "img" / f"{tag}_inset.png", i1.img)
                    save(out_dir / "img" / f"{tag}_composite.png", comp)
                psnr = (lambda k: f"{rec['metrics'][k]['frame_psnr']:.1f} dB" if rec["metrics"] else "no reference")
                print(f"[{a.label}] {tag}: whole L{wl.volume.get('level_range')} "
                      f"{psnr('whole')} | blocks L{bl.volume.get('level_range')} "
                      f"x{bl.volume.get('blocks')} {psnr('blocks')}, "
                      f"{rec['blocks']['t_settled_ms']:.0f} ms | inset tier {i1.header.get('tier')} {i1.ms:.0f} ms "
                      f"({rec['inset_again']['ms']:.0f} ms again)", flush=True)
                raw["records"].append(rec)
    raw["loadavg_end"] = [round(x, 1) for x in os.getloadavg()]
    (out_dir).mkdir(parents=True, exist_ok=True)
    (out_dir / "raw.json").write_text(json.dumps(raw, indent=1, default=float))
    return raw


#: The looks the ``--modes`` run measures: the commands that put a session in each.
#: WebP qualities tried against the page's JPEG 95 (``run --encodings``).
WEBP_QUALITIES = (70, 75, 80, 85, 90, 95, 100)


def _encode(fn, *args, repeats: int = 3) -> tuple[bytes, float]:
    """``fn(*args)``'s bytes and its median wall time in ms."""
    times, out = [], b""
    for _ in range(repeats):
        t0 = time.perf_counter()
        out = fn(*args)
        times.append(1000 * (time.perf_counter() - t0))
    return out, float(np.median(times))


#: Depth layouts measured by ``run --encodings`` (issue #953). A name is
#: ``[predictor+]planes[~k]``: the predictor ("left", "up", "med": the median edge
#: predictor of LOCO-I) replaces each sample by its residual, zigzag-mapped so a
#: small step of either sign is a small number; "planes" lays the high bytes of
#: all samples, then the low bytes (deflate sees two smooth runs, not an
#: interleave); "~k" is lossy: the k low bits of each sample replaced by the
#: middle of their bin (a sample is off by at most 2^(k-1) of 65534 levels; "no
#: sample" stays 0), which a page decodes with no change ("raw~k" is u16-zlib).
#: "raw" is the current ``u16-zlib``.
DEPTH_LOSSLESS = ("raw", "planes", "left", "left+planes", "up+planes", "med+planes")
DEPTH_LOSSY_BITS = (2, 4, 6)
DEPTH_VARIANTS = DEPTH_LOSSLESS + tuple(f"{n}~{k}" for k in DEPTH_LOSSY_BITS for n in ("raw", "up+planes"))
#: The head move the reprojection error of a lossy depth is stated for, metres.
REPROJECT_MOVE_M = 0.05


def depth_residual(q: np.ndarray, pred: str) -> np.ndarray:
    """``q`` (uint16, rows top first) minus its prediction, modulo 2^16 and
    zigzag-mapped: the neighbours outside the image count as 0."""
    q32 = q.astype(np.int32)
    a = np.zeros_like(q32)
    a[:, 1:] = q32[:, :-1]
    b = np.zeros_like(q32)
    b[1:] = q32[:-1]
    if pred == "left":
        p = a
    elif pred == "up":
        p = b
    else:                                   # med: median edge detector
        c = np.zeros_like(q32)
        c[1:, 1:] = q32[:-1, :-1]
        lo, hi = np.minimum(a, b), np.maximum(a, b)
        p = np.where(c >= hi, lo, np.where(c <= lo, hi, a + b - c))
    s = ((q32 - p) & 0xFFFF).astype(np.uint16).view(np.int16).astype(np.int32)
    return (((s << 1) ^ (s >> 15)) & 0xFFFF).astype(np.uint16)


def coarse_depth(q: np.ndarray, bits: int) -> np.ndarray:
    """``q`` with its ``bits`` low bits replaced by the middle of their bin
    (samples stay in 1..65535; 0, no sample, stays 0)."""
    if not bits:
        return q
    return np.where(q > 0, ((q >> bits) << bits) + (1 << (bits - 1)), 0).astype("<u2")


def depth_layout(q: np.ndarray, name: str) -> bytes:
    """The bytes deflate is given for ``q`` in the variant ``name``."""
    name, _, bits = name.partition("~")
    q = coarse_depth(q, int(bits or 0))
    head = name.split("+")[0]
    pred, planes = (head if head in ("left", "up", "med") else ""), name.endswith("planes")
    r = depth_residual(q, pred) if pred else q.astype("<u2")
    if not planes:
        return r.astype("<u2").tobytes()
    return np.concatenate([(r >> 8).astype(np.uint8).ravel(), (r & 255).astype(np.uint8).ravel()]).tobytes()


def reprojection_error_px(q: np.ndarray, qc: np.ndarray, z0: float, z1: float, eye_px: int) -> dict:
    """What a coarser depth does to the page's reprojection: a point at depth z
    shifts by f * t / z pixels when the head moves sideways by t (REPROJECT_MOVE_M,
    f = eye_px / 2 for the 90 degree field of view); the error is that shift at
    the sample's depth against at the coarser one. Where there is a sample."""
    hit = q > 0
    if not hit.any():
        return {"p50": 0.0, "p99": 0.0, "p999": 0.0}
    k = (z1 - z0) / 65534
    z = z0 + (q[hit].astype(np.float64) - 1) * k
    zc = z0 + (qc[hit].astype(np.float64) - 1) * k
    f = REPROJECT_MOVE_M * eye_px / 2
    e = np.abs(f / z - f / zc)
    # No maximum: it is one sample a hair from the eye (f / z is unbounded there).
    return {"p50": float(np.median(e)), "p99": float(np.percentile(e, 99)), "p999": float(np.percentile(e, 99.9))}


def depth_rows(dist: np.ndarray, tag: str, corpus: Path, manifest: list, eye_px: int, voxel_m: float) -> list[dict]:
    """One depth image (metres, +inf where no sample, rows top first) in each
    variant: bytes, backend encode time (quantise, lay out, deflate at level 1 as
    the backend does) and, written to ``corpus``, what the page decodes. A lossy
    variant adds its error: in levels, in level-0 voxels, and the reprojection
    error in eye pixels for a head move of ``REPROJECT_MOVE_M``."""
    import zlib
    from app.render_session import _stereo as S
    h, w = dist.shape
    q, z0, z1 = S.quantise_depth(dist)
    entry = {"id": tag, "width": w, "height": h, "variants": {}}
    rows = []
    for name in DEPTH_VARIANTS:
        bits = int(name.partition("~")[2] or 0)
        qc = coarse_depth(q, bits)
        ref = corpus / f"{tag}.{name}.ref"
        ref.write_bytes(qc.tobytes())

        def enc(name=name):
            qq, _, _ = S.quantise_depth(dist)
            return zlib.compress(depth_layout(qq, name), 1)
        data, ms = _encode(enc)
        (corpus / f"{tag}.{name}").write_bytes(data)
        entry["variants"][name] = {"path": str(corpus / f"{tag}.{name}"), "ref": str(ref)}
        row = {"variant": name, "bytes": len(data), "encode_ms": ms}
        if bits:
            row["max_levels"] = 1 << (bits - 1)
            row["max_vox"] = row["max_levels"] * (z1 - z0) / 65534 / voxel_m
            row["reproject_px"] = reprojection_error_px(q, qc, z0, z1, eye_px)
        rows.append(row)
    # Quantisation alone, which every variant pays.
    _, qms = _encode(lambda: S.quantise_depth(dist)[0].tobytes())
    manifest.append(entry)
    return [{**r, "quantise_ms": qms, "tag": tag, "width": w, "height": h, "levels_per_vox": voxel_m / ((z1 - z0) / 65534 or 1.0),
             "no_sample_share": float((q == 0).mean())} for r in rows]


def depth_corpus(frames: dict[str, "Frame"], corpus: Path, manifest: list, eye_px: int, voxel_m: float) -> list[dict]:
    """The depth images of ``frames`` (tier-1 settled frame, inset) at depth scale
    1 and 4 (the page's default), measured by :func:`depth_rows`. Scale 4 is made
    from the frame's decoded scale-1 depth (both eyes reduced side by side, as the
    backend reduces each eye: the same where the width is a multiple of 4)."""
    from app.render_session import _stereo as S
    out = []
    for kind, fr in frames.items():
        if fr.depth is None:
            continue
        full = np.where(np.isfinite(fr.depth), fr.depth, np.inf).astype(np.float32)
        for scale in (1, 4):
            rows = depth_rows(S.nearest_per_block(full, scale), f"{kind}-s{scale}", corpus, manifest, eye_px, voxel_m)
            out += [{**r, "kind": kind, "scale": scale} for r in rows]
    return out


def decode_bench(manifest: list, corpus: Path) -> dict:
    """The page's decode of every depth image written: ``{id: {variant:
    {inflate_ms, unfilter_ms, float_ms, identical}}}`` from Node, importing the
    same ``refine.js`` the page loads."""
    mf = corpus / "manifest.json"
    mf.write_text(json.dumps(manifest))
    done = subprocess.run(["node", str(HERE / "vr_depth_decode_bench.mjs"), str(mf)],
                          capture_output=True, text=True, check=True)
    return json.loads(done.stdout)


def encoding_rows(rgb: np.ndarray, ref_rect: np.ndarray) -> list[dict]:
    """One inset's pixels (the eyes side by side, exact: a lossless frame) in
    each encoding the backend offers: bytes, encode time and the PSNR / SSIM
    against the level-0 reference's rectangle, as the page decodes it (Pillow)."""
    from app.render_session import _stereo as S
    h, w2 = rgb.shape[:2]
    # The backend's buffer: RGBA, rows bottom first.
    rgba = np.ascontiguousarray(np.dstack([rgb, np.full((h, w2), 255, np.uint8)])[::-1])
    zero = [dict(x=0, y=0, w=w2 // 2, h=h)] * 2
    rows = []
    for name, fn, args in ([("jpeg95", S.eyes_jpeg, (rgba, 95))]
                           + [(f"webp{q}", S.eyes_webp, (rgba, q)) for q in WEBP_QUALITIES]
                           + [("webp-lossless", S.eyes_webp, (rgba, 100, True))]):
        data, ms = _encode(fn, *args)
        dec = np.asarray(Image.open(io.BytesIO(data)).convert("RGB"))
        rows.append({"enc": name, "bytes": len(data), "encode_ms": ms,
                     "psnr": M.per_eye(M.psnr, dec, ref_rect, zero), "ssim": M.per_eye(M.ssim, dec, ref_rect, zero)})
    return rows


async def run_encodings(a) -> dict:
    """``run --encodings`` (issue #938): per pose, the ray-traced inset in the
    encodings the page may ask for. The inset is drawn once, as a lossless WebP
    (its pixels exact), and encoded here with the backend's own encoders; each
    is decoded and compared with the level-0 GPU frame's rectangle."""
    from app.render_session import _stereo as S
    from app.render_session import _stereo_inset as I
    nx, ny, nz = fits_shape(a.cube)
    out_dir = Path(a.out) / f"{a.label}-encodings"
    ref_budget = (nx + 2) * (ny + 2) * (nz + 2) * 4 * 1.02
    common = dict(pyramid_dir=a.pyramid_dir, raytrace_gib=a.raytrace_gib)
    raw = {"label": a.label, "cube": os.path.basename(a.cube), "shape_xyz": [nx, ny, nz], "eye_px": a.eye,
           "machine": machine(), "loadavg": [round(x, 1) for x in os.getloadavg()], "records": []}
    # --keep-corpus DIR: DIR/LABEL, so one DIR holds every cube's payloads.
    corpus, manifest = (Path(a.keep_corpus) / a.label if a.keep_corpus else Path(tempfile.mkdtemp(prefix="vr-depth-"))), []
    corpus.mkdir(parents=True, exist_ok=True)
    if not a.keep_corpus:
        import atexit
        atexit.register(shutil.rmtree, corpus, ignore_errors=True)     # also after a failed run
    async with Driver("ref", a.cube, dict(blocks=False, budget_bytes=ref_budget, **common), a.eye) as ref, \
            Driver("blocks", a.cube, dict(blocks=True, budget_bytes=a.budget_mib * 2 ** 20, **common), a.eye) as blocks:
        for d in (ref, blocks):
            await d.command(look(a.threshold, a.vmax))
        for pname, crop in [(p, c) for p in POSES for c in (False, True)]:
            spec = POSES[pname]
            pose_kw = spec["pose"]
            for d in (ref, blocks):
                await d.command({"type": "set_crop", "box": spec["crop"] if crop else None})
            rf = (await ref.settle(pose_kw, quality=100))[-1]
            tier1 = (await blocks.settle(pose_kw, quality=95))[-1]
            parsed = S.parse_pose(blocks.pose(pose_kw))
            rects = [dict(zip("xywh", r)) for r in I.inset_rects(parsed.eyes, a.eye, a.eye, INSET_DEG)]
            ins = await blocks.inset(pose_kw, fmt="webp-lossless")
            tag = f"{pname}_{'crop' if crop else 'full'}"
            if ins.header.get("tier") != 2:
                print(f"[{a.label}] {tag}: no inset ({ins.header.get('inset_unavailable')})", flush=True)
                continue
            ref_rect = np.concatenate([M.crop_rect(e, r) for e, r in zip(M.split_eyes(rf.img), rects)], axis=1)
            rec = {"pose": pname, "crop": crop, "inset_px": [rects[0]["w"], rects[0]["h"]],
                   "march_ms": ins.volume.get("march_ms"), "backend_ms": ins.ms,
                   "wire_lossless_kb": ins.nbytes / 1024,
                   "depth_kb": (ins.nbytes - ins.color_bytes) / 1024,
                   "tier1_depth_kb": tier1.depth_kb, "tier1_depth_source": tier1.depth_source,
                   "depth": depth_corpus({f"tier1-{tag}": tier1, f"inset-{tag}": ins}, corpus, manifest, a.eye, spec["pose"]["side"] / max(nx, ny, nz))}
            if not a.depth_only:
                rec["encodings"] = encoding_rows(np.asarray(ins.img, np.uint8), ref_rect)
            raw["records"].append(rec)
            print(f"[{a.label}] {tag}: " + ", ".join(
                f"{e['enc']} {e['bytes'] / 1024:.0f} KB {e['psnr']:.1f} dB {e['encode_ms']:.0f} ms" for e in rec.get("encodings", [])
                if e["enc"] in ("jpeg95", "webp85", "webp90", "webp-lossless"))
                + f" | depth on wire {rec['depth_kb']:.0f} KB | march {rec['march_ms']}", flush=True)
    bench = decode_bench(manifest, corpus)
    for rec in raw["records"]:
        for r in rec["depth"]:
            r["decode"] = bench[r["tag"]][r["variant"]]
    raw["loadavg_end"] = [round(x, 1) for x in os.getloadavg()]
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "encodings.json").write_text(json.dumps(raw, indent=1, default=float))
    return raw


def mode_commands(mode: str, threshold: float, shape_xyz) -> list[dict]:
    centre = [(n - 1) / 2.0 for n in shape_xyz]
    return {"composite": [],
            "mip": [{"type": "set_blend_mode", "mode": 1}],
            "minip": [{"type": "set_blend_mode", "mode": 2}],
            "iso": [{"type": "set_threshold", "value": threshold},
                    {"type": "set_cube_render_mode", "mode": "isosurface"}],
            "clip": [{"type": "set_clip_plane", "plane": {"origin": centre, "normal": [0.6, 0.0, -0.8],
                                                           "section_opacity": 0.85}}]}[mode]


async def run_modes(a) -> dict:
    """``run --modes``: per look and pose, the tier-1 blocks frame, the inset and
    the composite against the level-0 GPU frame of the same look (see the module
    doc). Fresh sessions for each look."""
    from app.render_session import _stereo as S
    from app.render_session import _stereo_inset as I
    modes = [m for m in a.modes.split(",") if m]
    nx, ny, nz = fits_shape(a.cube)
    out_dir = Path(a.out) / f"{a.label}-modes"
    ref_budget = (nx + 2) * (ny + 2) * (nz + 2) * 4 * 1.02
    common = dict(pyramid_dir=a.pyramid_dir, raytrace_gib=a.raytrace_gib)
    raw = {"label": a.label, "cube": os.path.basename(a.cube), "shape_xyz": [nx, ny, nz], "eye_px": a.eye,
           "threshold": a.threshold, "vmax": a.vmax, "machine": machine(), "inset_deg": INSET_DEG, "records": []}
    for mode in modes:
        cmds = mode_commands(mode, a.threshold, (nx, ny, nz))
        # The reference of an isosurface is the cube in core (tier 1's out-of-core
        # surface is the proxy's, which is what the inset is to refine).
        ref_env = dict(blocks=False, budget_bytes=ref_budget, in_core=(mode == "iso"), **common)
        async with Driver("ref", a.cube, ref_env, a.eye) as ref, \
                Driver("blocks", a.cube, dict(blocks=True, budget_bytes=a.budget_mib * 2 ** 20, **common), a.eye) as blocks:
            for d in (ref, blocks):
                await d.command(look(a.threshold, a.vmax))
                for c in cmds:
                    await d.command(c)
            for pname, spec in POSES.items():
                pose_kw = spec["pose"]
                voxel = pose_kw["side"] / max(nx, ny, nz)
                rf = (await ref.settle(pose_kw, quality=100))[-1]
                bf = (await blocks.settle(pose_kw, quality=95))[-1]
                parsed = S.parse_pose(blocks.pose(pose_kw))
                rects = [dict(zip("xywh", r)) for r in I.inset_rects(parsed.eyes, a.eye, a.eye, INSET_DEG)]
                zero = [dict(x=0, y=0, w=r["w"], h=r["h"]) for r in rects]
                i1 = await blocks.inset(pose_kw)
                i2 = await blocks.inset(pose_kw)
                rec = {"mode": mode, "pose": pname, "tier": i1.header.get("tier"),
                       "unavailable": i1.header.get("inset_unavailable"), "inset_first": inset_record(i1),
                       "inset_again": inset_record(i2), "reference_level": rf.volume.get("level_range")}
                if i1.header.get("tier") == 2:
                    ref_rect = np.concatenate([M.crop_rect(e, r) for e, r in zip(M.split_eyes(rf.img), rects)], axis=1)
                    ref_dep = None if rf.depth is None else np.concatenate(
                        [M.crop_rect(e, r) for e, r in zip(M.split_eyes(rf.depth), rects)], axis=1)
                    # Depth where the inset has it: the reference's rectangle against the inset's.
                    alone = image_metrics(i1.img, ref_rect, zero, i1.depth, ref_dep, voxel)
                    comp = M.composite_inset(bf.img, i1.img, rects, i1.header["inset"]["feather"])
                    rec["metrics"] = {
                        "blocks": image_metrics(bf.img, rf.img, rects, bf.depth, rf.depth, voxel),
                        "composite": image_metrics(comp, rf.img, rects),
                        "inset_alone": {k: v for k, v in alone.items() if k != "lit_fraction"},
                        "depth_source": i1.depth_source, "depth_unavailable": i1.depth_unavailable,
                        "tier1_depth_unavailable": bf.depth_unavailable}
                    save(out_dir / "img" / f"{mode}_{pname}_ref.png", rf.img)
                    save(out_dir / "img" / f"{mode}_{pname}_blocks.png", bf.img)
                    save(out_dir / "img" / f"{mode}_{pname}_inset.png", i1.img)
                    # The reference's rectangle above the inset, to compare by eye.
                    save(out_dir / "img" / f"{mode}_{pname}_pair.png", np.concatenate([ref_rect, i1.img], axis=0))
                    save(out_dir / "img" / f"{mode}_{pname}_composite.png", comp)
                    m = rec["metrics"]
                    print(f"[{a.label}] {mode} {pname}: rect PSNR tier 1 {m['blocks']['rect_psnr']:.1f} -> composite "
                          f"{m['composite']['rect_psnr']:.1f} dB (inset alone {m['inset_alone']['rect_psnr']:.1f} dB), "
                          f"depth {depth_text(m['inset_alone'].get('depth_rect'), i1.depth_unavailable)}, "
                          f"march {i1.volume.get('march_ms')} ms", flush=True)
                else:
                    print(f"[{a.label}] {mode} {pname}: tier {rec['tier']} ({rec['unavailable']})", flush=True)
                raw["records"].append(rec)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "modes.json").write_text(json.dumps(raw, indent=1, default=float))
    print(modes_table(raw))
    return raw


def depth_text(d: dict | None, unavailable: str | None) -> str:
    """The depth error of one inset as a cell: median / 95th percentile in
    level-0 voxels, or why there is none."""
    if unavailable:
        return unavailable
    if not d or d.get("median_vox") is None or d["median_vox"] != d["median_vox"]:
        return "no sample"
    return f"{d['median_vox']:.2g} / {d['p95_vox']:.2g} vox"


def modes_table(raw: dict) -> str:
    """The ``--modes`` run as a markdown table, one row per look and pose."""
    rows = ["| look | pose | tier | rect PSNR tier 1 (dB) | composite | inset alone | depth median / p95, inset | depth, tier 1 | inset ms (first / again) |",
            "|---|---|---|---|---|---|---|---|---|"]
    for r in raw["records"]:
        m = r.get("metrics")
        if not m:
            rows.append(f"| {r['mode']} | {r['pose']} | {r['tier']} | {r['unavailable']} | | | | | |")
            continue
        rows.append(f"| {r['mode']} | {r['pose']} | {r['tier']} | {M.fmt(m['blocks']['rect_psnr'])} | "
                    f"{M.fmt(m['composite']['rect_psnr'])} | {M.fmt(m['inset_alone']['rect_psnr'])} | "
                    f"{depth_text(m['inset_alone'].get('depth_rect'), m['depth_unavailable'])} | "
                    f"{depth_text(m['blocks'].get('depth_rect'), m['tier1_depth_unavailable'])} | "
                    f"{r['inset_first']['ms']:.0f} / {r['inset_again']['ms']:.0f} |")
    return "\n".join(rows)


# -- the report ---------------------------------------------------------------------

#: A depth error over fewer samples than this, or with more than this share of the
#: reference's samples missing, is not a measurement: the table says "no depth".
MIN_DEPTH_SAMPLES = 200
MAX_DEPTH_MISSING = 0.5


def depth_cells(d: dict | None) -> dict:
    """The depth columns of a row from ``M.depth_error``'s dict (None: no depth
    was compared). ``note`` is "no depth" when the error rests on too few samples."""
    d = d or {}
    n, missing = d.get("n"), d.get("missing")
    few = d.get("median_vox") is None or (n is not None and n < MIN_DEPTH_SAMPLES) or \
        (missing is not None and missing > MAX_DEPTH_MISSING)
    return {"depth_med_vox": d.get("median_vox"), "depth_p95_vox": d.get("p95_vox"), "depth_missing": missing,
            "depth_extra": d.get("extra"), "depth_n": n, "depth_note": "no depth" if (d and few) else ""}


_EMPTY = {"bytes_read_mb": None, "frames": 1, "t_first_ms": None, "t_tier1_ms": None, "t_revisit_ms": None,
          "frame_kb": None, "frame_psnr": None, "frame_ssim": None, "lit_psnr": None, "t_inset_ms": None,
          "t_inset_again_ms": None, "blocks": None}


def rows_of(raw: dict) -> list[dict]:
    """One row per (pose, crop, condition) of a dataset."""
    rows = []
    for rec in raw["records"]:
        if not rec["metrics"]:          # a --no-reference run: its times are in raw.json
            continue
        crop = rec["crop"]
        base = {"dataset": raw["label"], "pose": rec["pose"], "crop": "crop" if crop else "full"}
        fl = rec["metrics"]["floor"]
        rows.append({**_EMPTY, **base, "cond": "0", "name": "level 0, JPEG 95 (floor)", "levels": "0", "blocks": 1,
                     "frame_psnr": fl["frame_psnr"], "frame_ssim": fl["frame_ssim"], "lit_psnr": fl["lit_psnr"],
                     "rect_psnr": fl["rect_psnr"], "rect_ssim": fl["rect_ssim"], **depth_cells(fl.get("depth_rect"))})
        for cond, key, name in (("1c" if crop else "1", "whole", "whole level"),
                                ("3" if crop else "2", "blocks", "blocks")):
            t, m = rec[key], rec["metrics"][key]
            rows.append({**base, "cond": cond, "name": name + (" + crop" if crop else ""),
                         "levels": "-".join(str(x) for x in dict.fromkeys(t["level_range"] or [])), "blocks": t["blocks"],
                         "bytes_read_mb": t["bytes_read"] / 2 ** 20,
                         "frames": t["frames"], "t_first_ms": t["t_first_ms"], "t_tier1_ms": t["t_settled_ms"],
                         "t_revisit_ms": rec[key + "_revisit"]["t_settled_ms"],
                         "frame_kb": t["frame_kb"], "frame_psnr": m["frame_psnr"], "frame_ssim": m["frame_ssim"],
                         "lit_psnr": m["lit_psnr"], "rect_psnr": m["rect_psnr"], "rect_ssim": m["rect_ssim"],
                         "t_inset_ms": None, "t_inset_again_ms": None, **depth_cells(m.get("depth_rect"))})
        for key, name in (("inset_alone", "inset alone"), ("inset_composite", "inset composited")):
            m = rec["metrics"].get(key)
            if not m:
                continue
            i1, i2 = rec["inset_first"], rec["inset_again"]
            rows.append({**_EMPTY, **base, "cond": "4c" if crop else "4", "name": name + (" (crop)" if crop else ""),
                         "levels": str(i1["level"]),
                         "bytes_read_mb": (i1["bytes_read"] / 2 ** 20 if i1["bytes_read"] is not None else None),
                         "frame_kb": i1["frame_kb"], "frame_psnr": m.get("frame_psnr") if key == "inset_composite" else None,
                         "frame_ssim": m.get("frame_ssim") if key == "inset_composite" else None,
                         "lit_psnr": m.get("lit_psnr"), "rect_psnr": m["rect_psnr"], "rect_ssim": m["rect_ssim"],
                         "t_inset_ms": i1["ms"], "t_inset_again_ms": i2["ms"], **depth_cells(m.get("depth_rect"))})
    return rows


COLUMNS = [("pose", "pose"), ("crop", "view"), ("cond", "cond"), ("name", "frame"), ("levels", "level"),
           ("blocks", "blocks"), ("bytes_read_mb", "read MB"), ("frames", "frames"),
           ("t_first_ms", "first ms"), ("t_tier1_ms", "settled ms"), ("t_revisit_ms", "revisit ms"),
           ("t_inset_ms", "inset ms"), ("t_inset_again_ms", "inset again ms"), ("frame_kb", "KB/frame"),
           ("frame_psnr", "frame PSNR"), ("frame_ssim", "frame SSIM"), ("rect_psnr", "rect PSNR"),
           ("rect_ssim", "rect SSIM"), ("depth_med_vox", "depth med (vox)"), ("depth_p95_vox", "depth p95 (vox)"),
           ("depth_missing", "depth missing %"), ("depth_n", "depth n")]
_TEXT = ("pose", "crop", "cond", "name", "levels")


def cell(r: dict, key: str) -> str:
    if key in ("depth_med_vox", "depth_p95_vox") and r.get("depth_note"):
        return r["depth_note"]
    if key == "depth_missing":
        return M.fmt(None if r[key] is None else 100.0 * r[key], 0)
    if key in _TEXT:
        return str(r[key])
    return M.fmt(r[key], 3 if key in ("frame_ssim", "rect_ssim") else 1)


def is_base(raw: dict) -> bool:
    """A run at the backend's defaults (no variable changed, 1024 px eyes)."""
    return not raw.get("env") and raw["eye_px"] == 1024


def headline(raws: list[dict]) -> list[str]:
    """The tables at the head of the report: absolute PSNR in the inset rectangle
    (mean of the three poses, so every cell has its own baseline), full views and
    crops apart, the composite (what the page shows) and the inset alone, and
    how many insets were served as tier 2."""
    def mean(recs, key):
        v = [r["metrics"][key]["rect_psnr"] for r in recs]
        return float(np.mean(v)) if v else None

    def table(selected):
        out = ["| run | view | whole level | blocks | inset composited | inset alone | level 0, JPEG 95 (floor) | insets tier 2 (first / again) |",
               "|---|---|---|---|---|---|---|---|"]
        for raw in selected:
            for crop in (False, True):
                every = [r for r in raw["records"] if r["crop"] == crop]
                # Only the poses whose inset was served count, in every column: a tier that failed
                # on a pose must not change the baseline the others are read against.
                recs = [r for r in every if "inset_composite" in r["metrics"]]
                served = (sum(1 for r in every if r["inset_first"]["tier"] == 2),
                          sum(1 for r in every if r["inset_again"]["tier"] == 2))
                out.append(f"| {raw['label']} | {'crop' if crop else 'full'} | "
                           + " | ".join(M.fmt(mean(recs, k)) for k in ("whole", "blocks", "inset_composite", "inset_alone", "floor"))
                           + f" | {served[0]}/{len(every)} / {served[1]}/{len(every)} |")
        return out
    lines = ["## Headline: PSNR (dB) in the inset rectangle", "",
             "Mean of the three poses; each cell is absolute, so a gain is the difference of two cells of the same row "
             "(the full views and the crops have different baselines). *inset composited* is what the page shows (the "
             "feathered inset over the tier-1 frame); *inset alone* is the CPU marcher's rectangle, hard-edged. "
             "The floor column is the level-0 frame itself at JPEG 95 against the JPEG 100 reference: the "
             "score of a perfect tier, not a bound (another JPEG encoding can land a little higher). Only poses whose inset "
             "was served as tier 2 enter a row.", "",
             "Backend defaults (2 GiB GPU budget unless the cube's section says otherwise, 8 blocks, 256-voxel nodes, 1024 px eyes):", ""]
    lines += table([r for r in raws if is_base(r)])
    other = [r for r in raws if not is_base(r)]
    if other:
        lines += ["", "Other settings (the variables are in each cube's section):", ""] + table(other)
    return lines + [""]


def depth_summary(raws: list[dict]) -> list[str]:
    """The depth error per cube and frame kind, over the six views (three poses,
    full and crop): the median over the views of each view's median and of its
    95th percentile (level-0 voxels, views with a depth only), and the range of
    the share of the reference's samples the frame lacks. "no depth in k of n":
    the views whose error rests on too few samples or lacks over
    {maxm:.0%} of them. The table of the technical VR reference."""
    kinds = (("whole level", "Whole level"), ("blocks", "Blocks"), ("inset alone", "Inset alone"))
    out = ["## Depth error against the level-0 depth", "",
           "Median over the views of each view's median / 95th percentile |error| in level-0 voxels, then the range of "
           "the share of the reference's samples the frame lacks (views with fewer than {mins} samples or over {maxm:.0%} "
           "missing have no depth).".format(mins=MIN_DEPTH_SAMPLES, maxm=MAX_DEPTH_MISSING), "",
           "| run | " + " | ".join(k[1] for k in kinds) + " |", "|---|" + "---|" * len(kinds)]
    for raw in raws:
        if not is_base(raw):
            continue
        rows = rows_of(raw)
        cells = []
        for prefix, _ in kinds:
            sel = [r for r in rows if r["name"].startswith(prefix) and r["depth_n"] is not None]
            ok = [r for r in sel if not r["depth_note"]]
            miss = [100.0 * r["depth_missing"] for r in sel if r["depth_missing"] is not None]
            lo_hi = (f"{min(miss):.0f} to {max(miss):.0f}" if round(min(miss)) != round(max(miss)) else f"{min(miss):.0f}") if miss else ""
            span = f"{lo_hi} % missing" if miss else "-"
            if ok:
                text = (f"{np.median([r['depth_med_vox'] for r in ok]):.3g} / "
                        f"{np.median([r['depth_p95_vox'] for r in ok]):.3g}")
                text += f", {span}" + (f" (no depth in {len(sel) - len(ok)} of {len(sel)})" if len(ok) < len(sel) else "")
            else:
                text = f"no depth, {span}"
            cells.append(text)
        out.append(f"| {raw['label']} | " + " | ".join(cells) + " |")
    return out + [""]


def report(out: Path) -> None:
    raws = [json.loads(p.read_text()) for p in sorted(out.glob("*/raw.json"))]
    lines = ["# VR refinement tiers against a level-0 reference (epic #897)", "",
             "Frames drawn by the backend's render session for fixed headset poses (eye buffer "
             "{eye} px, 90 degree field of view, quality 95; reference JPEG 100 at level 0, same pose, look and crop). "
             "PSNR (dB) and SSIM are the mean of the two eyes. *frame*: the whole eye buffer; *rect*: the inset's "
             "rectangle ({deg:g} degrees around the view axis). Depth error in level-0 voxels where both frames have a "
             "sample, both eyes pooled; *depth missing*: the share of the reference's samples the frame lacks; "
             "*depth n*: samples compared; \"no depth\" where fewer than {mins} samples were compared or more than "
             "{maxm:.0%} are missing. Each pose is measured in fresh whole-level and block sessions (nothing cached by the "
             "session; the OS file cache is warm). *first ms*: pose to the first frame; *settled ms*: until the frame "
             "stopped saying *refining* (the page asks the same pose again); *revisit ms*: the same pose again after "
             "another one, the session's block cache warm; *inset ms*: the inset frame, first (region read) and again "
             "(region kept). The page waits {dwell:g} ms of stillness before it asks for the inset. The load average in "
             "each section says how busy the machine was: the base runs were repeated on an otherwise idle machine "
             "(load 1.5 to 2.4) for the timings; the variant runs were taken while other work ran.", ""]
    lines[2] = lines[2].format(eye=raws[0]["eye_px"] if raws else "?", deg=raws[0]["inset_deg"] if raws else 0,
                               dwell=STILL_DWELL_MS, mins=MIN_DEPTH_SAMPLES, maxm=MAX_DEPTH_MISSING)
    lines += headline(raws)
    lines += depth_summary(raws)
    allrows = []
    for raw in raws:
        mc = raw["machine"]
        recs = raw["records"]
        lines += [f"## {raw['label']}: {raw['shape_xyz'][0]} x {raw['shape_xyz'][1]} x {raw['shape_xyz'][2]} "
                  f"({raw['cube']})", "",
                  f"{mc['cpu']}, {mc['cores']} cores, {mc['ram_gib']} GiB; GPU budget {raw['budget_mib']:g} MiB; "
                  f"threshold {raw['threshold']:g}, ramps to {raw['vmax']:g}"
                  + (f"; {' '.join(raw['env'])}" if raw.get("env") else "")
                  + f"; OS cache warm (the cube and its pyramid were just written or read); load average "
                  f"{raw.get('loadavg', ['?'])[0]} at the start, {raw.get('loadavg_end', ['?'])[0]} at the end.", ""]
        notes = [f"{r['pose']} {'crop' if r['crop'] else 'full'}: {r['inset_first']['unavailable']}"
                 for r in recs if r["inset_first"]["tier"] != 2]
        if notes:
            lines += ["Insets not served as tier 2 (the GPU frame came back with the reason): " + "; ".join(notes) + ".", ""]
        blank = [f"{r['pose']} {'crop' if r['crop'] else 'full'}" for r in recs
                 if (r["whole"].get("depth_share") or 0.0) < 1e-4 and r["whole"].get("depth_share") is not None]
        if blank:
            lines += ["The whole-level frame has a first hit in under 0.01 % of its pixels (the depth is valid, "
                      "`depth_unavailable` is null; there is nothing to hit), so it has no depth: "
                      + "; ".join(blank) + ".", ""]
        lines += ["| " + " | ".join(c[1] for c in COLUMNS) + " |", "|" + "---|" * len(COLUMNS)]
        for r in rows_of(raw):
            allrows.append(r)
            lines.append("| " + " | ".join(cell(r, k) for k, _ in COLUMNS) + " |")
        lines.append("")
    SUMMARY.mkdir(parents=True, exist_ok=True)
    (SUMMARY / "vr_refinement_tiers.md").write_text("\n".join(lines) + "\n")
    extra = ["lit_psnr", "depth_extra", "depth_note"]
    with open(SUMMARY / "vr_refinement_tiers.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["dataset"] + [k for k, _ in COLUMNS] + extra)
        for r in allrows:
            w.writerow([r["dataset"]] + [r[k] for k, _ in COLUMNS] + [r[k] for k in extra])
    print("\n".join(lines))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--cube", required=True)
    r.add_argument("--label", required=True)
    r.add_argument("--threshold", type=float, required=True)
    r.add_argument("--vmax", type=float, required=True, help="the value the colour and opacity ramps end at")
    r.add_argument("--budget-mib", type=float, default=2048.0, help="the GPU budget of the tier-1 sessions (the backend's default is 2048)")
    r.add_argument("--env", action="append", default=[], metavar="K=V",
                   help="backend variables for the whole-level and blocks sessions, e.g. VISIVO_XR_MAX_BLOCKS=16 VISIVO_RENDER_OOC_NODE=128")
    r.add_argument("--eye", type=int, default=1024)
    r.add_argument("--no-reference", action="store_true",
                   help="skip the level-0 reference (a cube whose level 0 does not fit one GL texture): times only")
    r.add_argument("--pyramid-dir", default=None)
    r.add_argument("--raytrace-gib", type=float, default=None)
    r.add_argument("--modes", default="", metavar="LIST",
                   help="mip,minip,iso,clip (issue #939): measure the inset in those looks instead of the tiers")
    r.add_argument("--encodings", action="store_true",
                   help="issue #938: the inset in JPEG, WebP and lossless WebP (bytes, encode time, PSNR) instead of the tiers")
    r.add_argument("--depth-only", action="store_true",
                   help="issue #953: with --encodings, only the depth payload (skip the colour encodings)")
    r.add_argument("--keep-corpus", default=None, metavar="DIR",
                   help="issue #953: keep the depth payloads and their decoded samples in DIR (else a temporary directory)")
    r.add_argument("--out", default=str(DEFAULT_OUT))
    p = sub.add_parser("report")
    p.add_argument("--out", default=str(DEFAULT_OUT))
    a = ap.parse_args()
    if a.cmd == "report":
        report(Path(a.out))
        return 0
    asyncio.run(run_encodings(a) if a.encodings else run_modes(a) if a.modes else run_dataset(a))
    return 0


if __name__ == "__main__":
    sys.exit(main())
