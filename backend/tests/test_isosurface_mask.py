"""The isosurface of a viewer is of the voxels its volume shows (issue #1101):
blanks, and the voxels outside the mask the request carries, take the cube's
minimum, as the render session draws them."""
from __future__ import annotations

import base64
import zlib

import numpy as np
import pytest
from astropy.io import fits
from httpx import AsyncClient

from app.compute import pv_iso
from app.line_mask import StridedMask


def _two_balls(tmp_path, blank: bool = False) -> str:
    """Two separate peaks, at x = 8 and x = 24, in a 32-wide cube."""
    z, y, x = np.mgrid[:16, :16, :32].astype(np.float32)
    data = sum(np.exp(-((x - c) ** 2 + (y - 8) ** 2 + (z - 8) ** 2) / 12.0) for c in (8, 24))
    data = data.astype(np.float32)
    if blank:
        data[:, :, 10:] = np.nan   # the blank edge cuts the first peak
    path = tmp_path / "balls.fits"
    fits.PrimaryHDU(data).writeto(path)
    return str(path)


def _mask(keep: np.ndarray, stride: float = 1.0, offset: float = 0.0) -> dict:
    raw = keep.astype(np.uint8).tobytes()
    packed = len(raw).to_bytes(4, "big") + zlib.compress(raw)   # qCompress framing
    return {"data_base64": base64.b64encode(packed).decode("ascii"),
            "shape": list(keep.shape), "stride": stride, "offset": offset}


def _points(result: dict) -> np.ndarray:
    raw = zlib.decompress(base64.b64decode(result["points_base64"])[4:])
    return np.frombuffer(raw, dtype=np.float32).reshape(-1, 3)


def test_a_blank_gives_no_nan_vertex(tmp_path):
    pytest.importorskip("vtk")
    result = pv_iso.worker_isosurface(_two_balls(tmp_path, blank=True), 32, 16, 16, 0.5)
    pts = _points(result)
    assert np.isfinite(pts).all()
    assert pts[:, 0].max() < 10.0


@pytest.mark.parametrize("stride", [1, 2])
def test_the_surface_is_of_the_masked_voxels(tmp_path, stride):
    pytest.importorskip("vtk")
    path = _two_balls(tmp_path)
    keep = np.zeros(tuple(-(-n // stride) for n in (16, 16, 32)), dtype=bool)
    keep[:, :, : 16 // stride] = True   # the first peak only
    plain = _points(pv_iso.worker_isosurface(path, 32, 16, 16, 0.5))
    masked = _points(pv_iso.worker_isosurface(path, 32, 16, 16, 0.5, _mask(keep, stride)))
    assert plain[:, 0].max() > 20.0
    assert masked[:, 0].max() < 16.0
    assert masked.shape[0] > 0


def test_a_block_mean_grid_is_read_from_its_cell_centres():
    mask = StridedMask(np.array([[[False, True]]]), 4, (1, 1, 8), offset=1.5)
    assert mask.slab(0, 1).tolist() == [[[False] * 4 + [True] * 4]]


def test_a_mask_that_does_not_fit_is_refused(tmp_path):
    pytest.importorskip("vtk")
    path = _two_balls(tmp_path)
    with pytest.raises(ValueError, match="does not fit"):
        pv_iso.worker_isosurface(path, 32, 16, 16, 0.5, _mask(np.ones((17, 16, 32), dtype=bool)))
    short = _mask(np.ones((16, 16, 32), dtype=bool))
    short["shape"] = [16, 16, 31]
    with pytest.raises(ValueError, match="does not hold"):
        pv_iso.worker_isosurface(path, 32, 16, 16, 0.5, short)


@pytest.mark.asyncio
async def test_route_caches_the_masked_surface_apart(client: AsyncClient, opened_cube: dict) -> None:
    pytest.importorskip("vtk")
    body = {"dataset_id": opened_cube["dataset_id"], "threshold": 0.5}
    headers = opened_cube["headers"]
    plain = (await client.post("/v1/products/isosurface", json=body, headers=headers)).json()
    assert plain["valid"] is True, plain["error"]
    # A one-sample grid that keeps nothing: every voxel is the minimum.
    empty = _mask(np.zeros((1, 1, 1), dtype=bool), stride=1000.0)
    masked = (await client.post("/v1/products/isosurface", json={**body, "mask": empty},
                                headers=headers)).json()
    assert masked["valid"] is False
    assert "Empty isosurface" in masked["error"]
