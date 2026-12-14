"""Pure helpers of the VR refinement-tier validation (epic #897, phase 3).

No backend import, no GPU: the pose a headset sends, the page's feathered
composite of the ray-traced inset over a tier-1 frame, and the image and depth
metrics that compare a frame with the level-0 reference of the same pose.
``vr_refinement_tiers.py`` drives the backend's render session with them; the
tests are in ``backend/tests/test_vr_tiers_metrics.py``.

Conventions are the render session's: matrices column-major as WebXR sends
them, the cube's longest side one unit of model space (centred on the model
origin) scaled by ``side`` metres, image rows top first, one picture of both
eyes side by side.
"""
from __future__ import annotations

import math

import numpy as np
from skimage.metrics import structural_similarity

IPD = 0.064
HALF_FOV = math.pi / 4          # 90 degrees across, as the backend's own tests


def _col(m: np.ndarray) -> list[float]:
    return np.asarray(m, dtype=float).T.reshape(-1).tolist()


def _translation(x: float, y: float, z: float) -> np.ndarray:
    m = np.eye(4)
    m[:3, 3] = (x, y, z)
    return m


def headset_pose(pose_id: int, size: int, *, side: float, dist: float,
                 offset: tuple[float, float] = (0.0, 0.0), yaw_deg: float = 0.0,
                 ipd: float = IPD, **extra) -> dict:
    """An ``xr_pose`` command: a cube of longest side ``side`` metres, ``dist``
    metres in front of eyes ``ipd`` apart, moved ``offset`` (x, y) metres off the
    line of sight and turned ``yaw_deg`` about its vertical axis; each eye
    ``size`` x ``size`` pixels."""
    c, s = math.cos(math.radians(yaw_deg)), math.sin(math.radians(yaw_deg))
    yaw = np.array([[c, 0, s, 0], [0, 1, 0, 0], [-s, 0, c, 0], [0, 0, 0, 1.0]])
    model = _translation(offset[0], offset[1], -dist) @ yaw @ np.diag([side, side, side, 1.0])
    fov = {"left": -HALF_FOV, "right": HALF_FOV, "up": HALF_FOV, "down": -HALF_FOV,
           "near": 0.05, "far": 100.0}
    views = [{"eye": eye, "view": _col(np.linalg.inv(_translation(dx, 0, 0))),
              "fov": fov, "width": size, "height": size}
             for eye, dx in (("left", -ipd / 2), ("right", ipd / 2))]
    return {"type": "xr_pose", "pose_id": pose_id, "t_client": 0.0,
            "model": _col(model), "views": views, **extra}


def feather_alpha(w: int, h: int, feather: float) -> np.ndarray:
    """The inset's opacity over its ``w`` x ``h`` pixels: a port of the page's
    fragment shader (``refine-gl.js``): the distance to the nearest edge as a
    share of the rectangle, divided by the feather taken as a share of the
    shorter side, through a smoothstep."""
    side = min(w, h)
    u = (np.arange(w) + 0.5) / w
    v = (np.arange(h) + 0.5) / h
    ex = np.minimum(u, 1 - u) / (feather * side / w)
    ey = np.minimum(v, 1 - v) / (feather * side / h)
    t = np.clip(np.minimum(ey[:, None], ex[None, :]), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def split_eyes(img: np.ndarray) -> list[np.ndarray]:
    """Left and right eye of a picture of both side by side."""
    half = img.shape[1] // 2
    return [img[:, :half], img[:, half:]]


def composite_inset(base: np.ndarray, inset: np.ndarray, rects: list[dict],
                    feather: float) -> np.ndarray:
    """The page's picture of a tier-2 frame over the tier-1 frame of the same
    pose: per eye, the inset (feathered) over the base inside its rectangle
    (``{"x","y","w","h"}`` in the eye buffer, rows from the top). Float result."""
    out = base.astype(np.float64).copy()
    half = base.shape[1] // 2
    iw = inset.shape[1] // 2
    for i, r in enumerate(rects):
        x0, y0, w, h = r["x"], r["y"], r["w"], r["h"]
        a = feather_alpha(w, h, feather)[..., None]
        patch = inset[:h, i * iw:i * iw + w].astype(np.float64)
        region = out[y0:y0 + h, i * half + x0:i * half + x0 + w]
        out[y0:y0 + h, i * half + x0:i * half + x0 + w] = a * patch + (1 - a) * region
    return out


def psnr(a: np.ndarray, b: np.ndarray, mask: np.ndarray | None = None) -> float:
    """PSNR (dB) of 8-bit-range images, over ``mask`` if given; inf if equal."""
    d = (np.asarray(a, np.float64) - np.asarray(b, np.float64)) ** 2
    if d.ndim == 3:
        d = d.mean(axis=2)
    mse = float(d[mask].mean() if mask is not None else d.mean())
    return math.inf if mse == 0 else 10.0 * math.log10(255.0 ** 2 / mse)


def ssim(a: np.ndarray, b: np.ndarray, mask: np.ndarray | None = None) -> float:
    """Mean SSIM (colour, 8-bit range), over ``mask`` if given."""
    _, full = structural_similarity(np.asarray(a, np.float64), np.asarray(b, np.float64),
                                    channel_axis=2, data_range=255.0, full=True)
    full = full.mean(axis=2)
    return float(full[mask].mean() if mask is not None else full.mean())


def lit_mask(*images: np.ndarray, background=(0, 0, 0), threshold: float = 6.0) -> np.ndarray:
    """The pixels where any of the images differs from the background colour."""
    bg = np.asarray(background, np.float64)
    lit = np.zeros(images[0].shape[:2], bool)
    for im in images:
        lit |= (np.abs(np.asarray(im, np.float64) - bg) > threshold).any(axis=2)
    return lit


def crop_rect(img: np.ndarray, rect: dict) -> np.ndarray:
    """The rectangle of one eye's picture."""
    return img[rect["y"]:rect["y"] + rect["h"], rect["x"]:rect["x"] + rect["w"]]


def per_eye(metric, a: np.ndarray, b: np.ndarray, rects: list[dict] | None = None) -> float:
    """``metric`` on each eye (cut to its rectangle if ``rects``) and averaged (arithmetic mean)."""
    ea, eb = split_eyes(a), split_eyes(b)
    if rects is not None:
        ea = [crop_rect(e, r) for e, r in zip(ea, rects)]
        eb = [crop_rect(e, r) for e, r in zip(eb, rects)]
    vals = [metric(x, y) for x, y in zip(ea, eb)]
    return float(np.mean(vals))            # an eye with no error is inf, and so is the mean


def depth_error(depth: np.ndarray, reference: np.ndarray, voxel_m: float) -> dict:
    """Distances (metres, NaN where there is no sample) against the reference's,
    in reference voxels: median and 95th percentile of |difference| where both
    have a sample, and the share of the reference's samples the frame lacks
    (``missing``) and of its own the reference lacks (``extra``)."""
    d, r = np.asarray(depth, np.float64), np.asarray(reference, np.float64)
    both = np.isfinite(d) & np.isfinite(r)
    n_ref = int(np.isfinite(r).sum())
    out = {"median_vox": math.nan, "p95_vox": math.nan, "missing": math.nan,
           "extra": math.nan, "n": int(both.sum())}
    if n_ref:
        out["missing"] = float((np.isfinite(r) & ~np.isfinite(d)).sum() / n_ref)
    n_d = int(np.isfinite(d).sum())
    if n_d:
        out["extra"] = float((np.isfinite(d) & ~np.isfinite(r)).sum() / n_d)
    if both.any():
        e = np.abs(d[both] - r[both]) / voxel_m
        out["median_vox"], out["p95_vox"] = float(np.median(e)), float(np.percentile(e, 95))
    return out


def summarise(values: list[float]) -> dict:
    """Median, minimum and maximum of repeated timings (ms); empty: Nones."""
    v = [x for x in values if x is not None]
    if not v:
        return {"median": None, "min": None, "max": None, "n": 0}
    return {"median": float(np.median(v)), "min": float(min(v)), "max": float(max(v)), "n": len(v)}


def fmt(value, digits: int = 1) -> str:
    """A table cell: a number to ``digits`` places, 'inf' and '-' spelled out."""
    if value is None or (isinstance(value, float) and math.isnan(value)):
        return "-"
    if isinstance(value, float) and math.isinf(value):
        return "inf"
    if isinstance(value, (int, np.integer)):
        return str(int(value))
    return f"{value:.{digits}f}"
