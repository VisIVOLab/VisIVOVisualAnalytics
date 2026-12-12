"""A cube added as a layer to an image window reads a plane of it (#875).

The window builds a layer from /v1/image/preview, which takes 2-D images only:
for a cube it answers 422, and the layer failed with "Unprocessable Entity" on
every backend the desktop does not read the file from itself. The client now
sees the dataset's kind in the open answer and reads the cube's first channel
from /v1/cube/slice, strided like the preview. These tests walk the same calls
in the same order.
"""
from __future__ import annotations

import base64
import zlib
from pathlib import Path

import numpy as np
import pytest
from astropy.io import fits
from httpx import AsyncClient


def _decode(body: dict) -> np.ndarray:
    raw = base64.b64decode(body["data_base64"])
    if body["compression"] == "qt-zlib":
        raw = zlib.decompress(raw[4:])
    return np.frombuffer(raw, dtype=np.float32).reshape(body["height"], body["width"])


def _write(path: Path, data: np.ndarray) -> Path:
    hdu = fits.PrimaryHDU(data.astype(">f4"))
    for k, v in (("CTYPE1", "RA---SIN"), ("CTYPE2", "DEC--SIN"), ("CRVAL1", 83.8),
                 ("CRVAL2", -5.4), ("CDELT1", -1e-3), ("CDELT2", 1e-3), ("CRPIX1", 6.0),
                 ("CRPIX2", 5.0), ("CUNIT1", "deg"), ("CUNIT2", "deg")):
        hdu.header[k] = v
    if data.ndim >= 3:
        for k, v in (("CTYPE3", "VRAD"), ("CRVAL3", 1000.0), ("CDELT3", 5000.0),
                     ("CRPIX3", 1.0), ("CUNIT3", "m/s")):
            hdu.header[k] = v
    if data.ndim == 4:
        for k, v in (("CTYPE4", "STOKES"), ("CRVAL4", 1.0), ("CDELT4", 1.0), ("CRPIX4", 1.0)):
            hdu.header[k] = v
    hdu.writeto(path)
    return path


async def _open(client: AsyncClient, auth_headers: dict, path: Path) -> tuple[dict, dict]:
    resp = await client.post("/v1/datasets/open", json={"path": str(path)}, headers=auth_headers)
    assert resp.status_code == 200, resp.text
    opened = resp.json()
    assert opened["valid"], opened["error"]
    return opened, {**auth_headers, "X-Visivo-Session": opened["session_id"]}


@pytest.mark.asyncio
async def test_a_cube_is_refused_by_the_image_preview_and_served_by_the_slice(
        client: AsyncClient, auth_headers: dict, tmp_path):
    rng = np.random.default_rng(875)
    data = rng.normal(size=(5, 40, 60)).astype(np.float32)
    data[0, 3, 4] = np.nan
    opened, headers = await _open(client, auth_headers, _write(tmp_path / "c.fits", data))
    # The client picks the route from this field.
    assert opened["kind"] == "cube"

    preview = await client.post("/v1/image/preview",
                                json={"dataset_id": opened["dataset_id"]}, headers=headers)
    assert preview.status_code == 422

    sliced = await client.post(
        "/v1/cube/slice",
        json={"dataset_id": opened["dataset_id"], "axis": "z", "index": 0}, headers=headers)
    assert sliced.status_code == 200, sliced.text
    body = sliced.json()
    assert body["valid"], body["error"]
    assert (body["width"], body["height"]) == (60, 40)
    assert (body["full_width"], body["full_height"]) == (60, 40)
    assert body["scalar_type"] == "float32"
    np.testing.assert_array_equal(_decode(body), data[0])


@pytest.mark.asyncio
async def test_a_wide_cube_plane_is_strided_with_its_full_size_reported(
        client: AsyncClient, auth_headers: dict, tmp_path):
    data = np.random.default_rng(1).normal(size=(3, 50, 130)).astype(np.float32)
    opened, headers = await _open(client, auth_headers, _write(tmp_path / "w.fits", data))
    sliced = await client.post(
        "/v1/cube/slice",
        json={"dataset_id": opened["dataset_id"], "axis": "z", "index": 0,
              "max_longest_side": 64}, headers=headers)
    body = sliced.json()
    assert body["valid"], body["error"]
    # What the client turns into a decimated layer: displayed pixel i is source
    # pixel i * stride, and the full size says how far the plane extends.
    assert body["stride"] == 3
    assert (body["full_width"], body["full_height"]) == (130, 50)
    assert (body["width"], body["height"]) == (44, 17)
    np.testing.assert_array_equal(_decode(body), data[0, ::3, ::3])


@pytest.mark.asyncio
async def test_a_blank_first_channel_is_all_nan_and_the_plane_count_is_reported(
        client: AsyncClient, auth_headers: dict, tmp_path):
    # The client probes forward from a blank channel 0 until it finds data, and
    # needs the number of planes and the NaN pixels of each answer to do so.
    data = np.random.default_rng(3).normal(size=(6, 12, 16)).astype(np.float32)
    data[:2] = np.nan
    opened, headers = await _open(client, auth_headers, _write(tmp_path / "b.fits", data))

    async def plane(k: int) -> dict:
        resp = await client.post(
            "/v1/cube/slice",
            json={"dataset_id": opened["dataset_id"], "axis": "z", "index": k,
                  "max_longest_side": 8}, headers=headers)
        assert resp.status_code == 200, resp.text
        return resp.json()

    first = await plane(0)
    assert first["planes"] == 6
    assert not np.isfinite(_decode(first)).any()
    assert np.isfinite(_decode(await plane(2))).any()


@pytest.mark.asyncio
async def test_a_stokes_cube_opens_as_a_cube_and_serves_its_first_stokes_plane(
        client: AsyncClient, auth_headers: dict, tmp_path):
    # RA, DEC, FREQ, STOKES with four Stokes planes: four active axes. It used to
    # be reported as an "image" (its first two axes), so the layer went to the
    # image preview, which refused it ("requires a 2D FITS dataset").
    data = np.random.default_rng(4).normal(size=(4, 5, 12, 16)).astype(np.float32)
    opened, headers = await _open(client, auth_headers, _write(tmp_path / "s.fits", data))
    assert opened["kind"] == "cube"
    assert (opened["width"], opened["height"], opened["depth"]) == (16, 12, 5)

    sliced = await client.post(
        "/v1/cube/slice",
        json={"dataset_id": opened["dataset_id"], "axis": "z", "index": 0}, headers=headers)
    body = sliced.json()
    assert body["valid"], body["error"]
    assert body["planes"] == 5
    np.testing.assert_array_equal(_decode(body), data[0, 0])


def _write_axes(path: Path, data: np.ndarray, axes: list[tuple[str, float, float, float]]) -> Path:
    """A FITS file whose FITS axes 1..n are ``axes`` (ctype, crval, cdelt, crpix)."""
    hdu = fits.PrimaryHDU(data.astype(">f4"))
    for i, (ctype, crval, cdelt, crpix) in enumerate(axes, start=1):
        hdu.header[f"CTYPE{i}"] = ctype
        hdu.header[f"CRVAL{i}"] = crval
        hdu.header[f"CDELT{i}"] = cdelt
        hdu.header[f"CRPIX{i}"] = crpix
    hdu.writeto(path)
    return path


_RA = ("RA---SIN", 83.8, -1e-3, 6.0)
_DEC = ("DEC--SIN", -5.4, 1e-3, 5.0)
_FREQ = ("FREQ", 1.4e9, 1e6, 1.0)


@pytest.mark.asyncio
async def test_the_stokes_plane_a_cube_shows_is_reported(
        client: AsyncClient, auth_headers: dict, tmp_path):
    # RA, DEC, FREQ, STOKES (Q, U, V, ...): the first plane is shown, and the
    # open answer says which, so the client can name it and knows the file has
    # a Stokes axis of its own.
    data = np.random.default_rng(5).normal(size=(3, 5, 12, 16)).astype(np.float32)
    path = _write_axes(tmp_path / "q.fits", data, [_RA, _DEC, _FREQ, ("STOKES", 2.0, 1.0, 1.0)])
    opened, _ = await _open(client, auth_headers, path)
    assert opened["kind"] == "cube"
    assert opened["not_displayable_reason"] == ""
    assert opened["extra_axes"] == [
        {"ctype": "STOKES", "size": 3, "index_shown": 0, "value": 2.0, "label": "Q"}]
    # A plain cube has none.
    plain = np.random.default_rng(6).normal(size=(5, 12, 16)).astype(np.float32)
    opened, _ = await _open(client, auth_headers,
                            _write_axes(tmp_path / "p.fits", plain, [_RA, _DEC, _FREQ]))
    assert opened["kind"] == "cube" and opened["extra_axes"] == []


@pytest.mark.asyncio
async def test_a_casa_order_file_with_the_spectral_axis_last_is_not_a_cube(
        client: AsyncClient, auth_headers: dict, tmp_path):
    # RA, DEC, STOKES, FREQ with several planes of both: the cube would keep
    # RA/DEC/STOKES and its "channels" would be Stokes planes under a frequency
    # label. Not reported as a cube; the image routes say why.
    data = np.random.default_rng(7).normal(size=(5, 4, 12, 16)).astype(np.float32)
    path = _write_axes(tmp_path / "casa.fits", data,
                       [_RA, _DEC, ("STOKES", 1.0, 1.0, 1.0), _FREQ])
    opened, headers = await _open(client, auth_headers, path)
    assert opened["kind"] == "image"
    assert opened["extra_axes"] == []
    # The open answer carries the reason, so the client refuses before it opens
    # a window that would wait for tiles the backend will not serve.
    assert "spectral axis" in opened["not_displayable_reason"]
    assert "FREQ" in opened["not_displayable_reason"]
    preview = await client.post("/v1/image/preview",
                                json={"dataset_id": opened["dataset_id"]}, headers=headers)
    body = preview.json()
    assert not body["valid"]
    assert "spectral axis" in body["error"] and "FREQ" in body["error"]


@pytest.mark.asyncio
async def test_a_plain_image_still_goes_through_the_preview(
        client: AsyncClient, auth_headers: dict, tmp_path):
    data = np.random.default_rng(2).normal(size=(20, 30)).astype(np.float32)
    opened, headers = await _open(client, auth_headers, _write(tmp_path / "i.fits", data))
    assert opened["kind"] == "image"
    preview = await client.post("/v1/image/preview",
                                json={"dataset_id": opened["dataset_id"]}, headers=headers)
    assert preview.status_code == 200 and preview.json()["valid"]
