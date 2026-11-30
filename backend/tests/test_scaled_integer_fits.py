"""Scaled-integer FITS (BITPIX 16/32 with BSCALE / BZERO / BLANK; issue #574).

GILDAS and other pipelines store scaled integers. Astropy refuses to scale a
memory-mapped image, so every opener that asked for ``memmap=True`` failed on
them. The one opener (``fits_dataset.open_image_data``) now keeps the stored
integers memory-mapped and scales and blanks what is read: every product below
is the same as the one of the equivalent float file (astropy's own scaled
data, BLANK as NaN), and a file that is not scaled is read as it always was.
"""
from __future__ import annotations

import base64
import mmap
import tracemalloc
import zlib
from pathlib import Path

import numpy as np
import pytest
from astropy.io import fits

from app.compute.cube import worker_cube_slice, worker_cube_subvolume_raw
from app.compute.moment import worker_moment
from app.compute.pv_iso import worker_pv
from app.compute.spectral import worker_spectral_probe
from app.fits_dataset import (
    ScaledArray,
    ScientificFitsDataset,
    apply_scaling,
    fits_scaling,
    image_data,
)
from app.region_stats import Region, region_statistics
from app.soda_cutout import make_cutout
from app.volume_source import volume_data

NZ, NY, NX = 12, 20, 32
BLANK16 = -32768


def _header(ndim: int = 3) -> fits.Header:
    h = fits.Header()
    h["CTYPE1"], h["CUNIT1"], h["CRPIX1"], h["CRVAL1"], h["CDELT1"] = "RA---SIN", "deg", NX / 2, 150.0, -1.0 / 3600
    h["CTYPE2"], h["CUNIT2"], h["CRPIX2"], h["CRVAL2"], h["CDELT2"] = "DEC--SIN", "deg", NY / 2, 2.0, 1.0 / 3600
    if ndim == 3:
        h["CTYPE3"], h["CUNIT3"], h["CRPIX3"], h["CRVAL3"], h["CDELT3"] = "VRAD", "km/s", 1.0, 100.0, -2.0
        h["SPECSYS"], h["RESTFRQ"] = "BARYCENT", 1.420405752e9
    h["BUNIT"] = "Jy/beam"
    h["BMAJ"], h["BMIN"], h["BPA"] = 3.0 / 3600, 2.0 / 3600, 10.0
    return h


def _stored(shape, dtype, seed=574, blank=None) -> np.ndarray:
    rng = np.random.default_rng(seed)
    info = np.iinfo(dtype)
    raw = rng.integers(info.min // 4, info.max // 4, size=shape).astype(dtype)
    if blank is not None:
        raw[(rng.random(shape) < 0.05)] = blank
        raw.flat[0] = blank
    return raw


def _scaled_file(path: Path, raw: np.ndarray, bscale=None, bzero=None, blank=None,
                 header: fits.Header | None = None) -> str:
    """A file of the stored integers ``raw`` with the scaling keywords written
    into its header (not applied: the data is the stored one)."""
    hdu = fits.PrimaryHDU(data=raw, header=header if header is not None else _header(raw.ndim))
    hdu.writeto(path, overwrite=True)
    for key, value in (("BSCALE", bscale), ("BZERO", bzero), ("BLANK", blank)):
        if value is not None:
            fits.setval(str(path), key, value=value)
    return str(path)


def _reference(path: str) -> np.ndarray:
    """astropy's own scaled data of the (small) file, read whole."""
    with fits.open(path, memmap=False) as hdul:
        return np.array(hdul[0].data, dtype=np.float32)


def _float_twin(path: str, out: Path) -> str:
    """The same file as float32 values (BLANK NaN, no scaling keywords)."""
    header = fits.getheader(path)
    for key in ("BSCALE", "BZERO", "BLANK"):
        header.remove(key, ignore_missing=True)
    fits.PrimaryHDU(data=_reference(path), header=header).writeto(out, overwrite=True)
    return str(out)


def _is_mapped(array) -> bool:
    """Whether ``array`` is a view of a memory map (astropy's, or numpy's)."""
    while array is not None:
        if isinstance(array, (np.memmap, mmap.mmap)):
            return True
        array = getattr(array, "base", None)
    return False


def _same(a, b) -> None:
    # Astropy scales int16 in float32, this in double before the float32
    # result: they differ by a rounding where the scaling cancels.
    np.testing.assert_allclose(np.asarray(a, dtype=np.float64), np.asarray(b, dtype=np.float64),
                               rtol=1e-5, atol=1e-6, equal_nan=True)


def _raw32(body: dict) -> np.ndarray:
    return np.frombuffer(body["raw_bytes"], dtype=np.float32)


def _decode(body: dict) -> np.ndarray:
    raw = base64.b64decode(body["data_base64"])
    if body.get("compression") == "qt-zlib":
        raw = zlib.decompress(raw[4:])
    return np.frombuffer(raw, dtype=np.float32)


@pytest.fixture(params=["int16", "int32"])
def scaled(request, tmp_path):
    """A scaled cube (BSCALE, BZERO, BLANK) and its float twin."""
    dtype = np.dtype(request.param)
    blank = BLANK16 if dtype == np.int16 else -2147483648
    raw = _stored((NZ, NY, NX), dtype, blank=blank)
    path = _scaled_file(tmp_path / "scaled.fits", raw, bscale=0.0125, bzero=3.5, blank=blank)
    return path, _float_twin(path, tmp_path / "twin.fits"), raw, blank


# ── The helper ──────────────────────────────────────────────────────────────


def test_fits_scaling_reads_the_header():
    assert fits_scaling(fits.Header({"BITPIX": 16})) is None
    assert fits_scaling(fits.Header({"BITPIX": -32, "BSCALE": 1.0, "BZERO": 0.0})) is None
    assert fits_scaling(fits.Header({"BITPIX": 16, "BSCALE": 0.5, "BZERO": 2.0, "BLANK": -1})) == (0.5, 2.0, -1)
    assert fits_scaling(fits.Header({"BITPIX": 16, "BLANK": -1})) == (1.0, 0.0, -1)
    # BLANK means nothing for float data.
    assert fits_scaling(fits.Header({"BITPIX": -32, "BLANK": -1})) is None


def test_apply_scaling_blank_is_decided_before_the_scaling():
    raw = np.array([-5, 0, 7], dtype=np.int16)
    out = apply_scaling(raw, (2.0, 10.0, -5))
    assert out.dtype == np.float32
    np.testing.assert_array_equal(out, np.array([np.nan, 10.0, 24.0], dtype=np.float32))
    assert apply_scaling(np.int16(7), (2.0, 10.0, None)) == np.float32(24.0)


# ── Every product equals the float file's ───────────────────────────────────


def test_values_equal_astropy_scaled_data_and_blank_is_nan(scaled):
    path, _twin, raw, blank = scaled
    ref = _reference(path)
    assert np.isnan(ref[raw == blank]).all()
    ds = ScientificFitsDataset(path)
    hdul, data = ds.open_memmap()
    try:
        assert isinstance(data, ScaledArray)
        assert _is_mapped(data.raw)                        # the stored integers, in place
        assert data.shape == raw.shape and data.dtype == np.float32
        _same(data[3], ref[3])
        _same(data[2:5, 4:9, ::3], ref[2:5, 4:9, ::3])
        _same(data[:, 7, 11], ref[:, 7, 11])
        _same(np.asarray(data), ref)
        assert np.isnan(data[0, 0, 0])
    finally:
        hdul.close()


def test_slice(scaled):
    path, twin, _raw, _blank = scaled
    got, want = worker_cube_slice(path, 4), worker_cube_slice(twin, 4)
    _same(_decode(got), _decode(want))
    assert np.isnan(_decode(got)).any()
    for axis in ("x", "y"):
        _same(_decode(worker_cube_slice(path, 5, axis=axis)),
              _decode(worker_cube_slice(twin, 5, axis=axis)))


def test_subvolume(scaled):
    path, twin, _raw, _blank = scaled
    got = worker_cube_subvolume_raw(path, 3, 20, 2, 15, 1, 9)
    want = worker_cube_subvolume_raw(twin, 3, 20, 2, 15, 1, 9)
    _same(_raw32(got), _raw32(want))


def test_spectrum(scaled):
    path, twin, raw, blank = scaled
    clean = np.argwhere((raw != blank).all(axis=0))[0]
    for y, x in ((int(clean[0]), int(clean[1])), (0, 0)):
        got = worker_spectral_probe(path, x, y)["values"]
        want = worker_spectral_probe(twin, x, y)["values"]
        _same([np.nan if v is None else v for v in got], [np.nan if v is None else v for v in want])
        assert [v is None for v in got] == [v is None for v in want]
    assert None in worker_spectral_probe(path, 0, 0)["values"]      # a BLANK channel


def test_moment_zero(scaled):
    path, twin, _raw, _blank = scaled
    got = worker_moment(path, 0, 0, NZ - 1, False, 0.0)
    want = worker_moment(twin, 0, 0, NZ - 1, False, 0.0)
    _same(_decode(got), _decode(want))


def test_moment_streamed_out_of_core(scaled, monkeypatch):
    """The dask path reads slabs of the scaled cube and declares float32."""
    import app.compute.moment as moment

    path, twin, _raw, _blank = scaled
    monkeypatch.setattr(moment, "_moment_stream_bytes", lambda: 0)      # always stream
    for order in (0, 1):
        got = worker_moment(path, order, 0, NZ - 1, False, 0.0)
        want = worker_moment(twin, order, 0, NZ - 1, False, 0.0)
        _same(_decode(got), _decode(want))


def test_pv(scaled):
    path, twin, _raw, _blank = scaled
    verts = [[2, 10], [28, 10]]
    got, want = worker_pv(path, verts, 1), worker_pv(twin, verts, 1)
    _same(_decode(got), _decode(want))


def test_region_statistics(scaled):
    path, twin, _raw, _blank = scaled
    region = Region({"shape": "circle", "center": [14.0, 9.0], "radius": 7.0})
    for channel in (0, 5):
        got = region_statistics(path, region, 0, channel)
        want = region_statistics(twin, region, 0, channel)
        assert got["total_count"] == want["total_count"]
        for key in ("mean", "sum", "min", "max"):
            assert got[key] == pytest.approx(want[key], rel=1e-5)
    # The whole cube's first plane has blanks: they are counted as blanks.
    assert region_statistics(path, region, 0, 0)["blank_count"] == \
        region_statistics(twin, region, 0, 0)["blank_count"]


def test_volume_load(scaled):
    path, _twin, raw, _blank = scaled
    ref = _reference(path)
    with volume_data(path) as cube:
        assert isinstance(cube, ScaledArray) and cube.shape == raw.shape
        _same(cube[4:7], ref[4:7])
        _same(np.array(cube, dtype=np.float32), ref)
        _same(cube[::2, ::2, ::2], ref[::2, ::2, ::2])


def test_soda_cutout_holds_the_values(scaled):
    path, _twin, _raw, _blank = scaled
    ref = _reference(path)
    whole = make_cutout(path)
    with fits.open(__import__("io").BytesIO(whole.fits_bytes)) as hdul:
        out = hdul[0].data
        assert out.dtype.kind == "f" and out.dtype.itemsize == 4 and hdul[0].header["BITPIX"] == -32
        assert "BSCALE" not in hdul[0].header and "BZERO" not in hdul[0].header
        assert "BLANK" not in hdul[0].header
        _same(out, ref)
    # A position cut: the pixels the cutout keeps are those of the file's values.
    part = make_cutout(path, pos="RANGE 149.997 150.002 2.0 2.002")
    with fits.open(__import__("io").BytesIO(part.fits_bytes)) as hdul:
        sub = hdul[0].data
        assert sub.shape[0] == NZ and sub.size < ref.size
        assert np.isfinite(sub).any()


def test_two_dimensional_image(tmp_path):
    raw = _stored((NY, NX), np.int16, blank=BLANK16)
    path = _scaled_file(tmp_path / "img.fits", raw, bscale=0.5, bzero=-20.0, blank=BLANK16)
    ref = _reference(path)
    ds = ScientificFitsDataset(path)
    hdul, data = ds.open_memmap()
    try:
        _same(ScientificFitsDataset.squeeze_to_3d(data), ref)
    finally:
        hdul.close()
    with volume_data(path) as cube:
        assert cube.shape == (1, NY, NX)
        _same(cube[0], ref)
    region = Region({"shape": "box", "center": [15.0, 10.0], "size": [12.0, 8.0]})
    twin = _float_twin(path, tmp_path / "twin.fits")
    assert region_statistics(path, region, 0)["mean"] == pytest.approx(
        region_statistics(twin, region, 0)["mean"], rel=1e-6)


# ── The other conventions ───────────────────────────────────────────────────


def test_blank_without_bscale_or_bzero(tmp_path):
    raw = _stored((NZ, NY, NX), np.int16, blank=BLANK16)
    path = _scaled_file(tmp_path / "blank.fits", raw, blank=BLANK16)
    ref = _reference(path)
    assert np.isnan(ref[raw == BLANK16]).all()
    with image_data(path) as (_hdul, data):
        assert isinstance(data, ScaledArray)
        _same(np.asarray(data), ref)
        _same(np.asarray(data)[raw != BLANK16], raw[raw != BLANK16])


def test_unsigned_int16_convention_is_exact(tmp_path):
    raw = (np.arange(NZ * NY * NX, dtype=np.int64).reshape(NZ, NY, NX) * 7 % 65536 - 32768).astype(np.int16)
    path = _scaled_file(tmp_path / "u16.fits", raw, bscale=1, bzero=32768)
    with fits.open(path, memmap=False) as hdul:
        unsigned = hdul[0].data
    assert unsigned.dtype == np.uint16
    with image_data(path) as (_hdul, data):
        assert isinstance(data, ScaledArray)
        np.testing.assert_array_equal(np.asarray(data), unsigned.astype(np.float32))
        np.testing.assert_array_equal(data[3, 5], unsigned[3, 5].astype(np.float32))


def test_float_data_with_bscale(tmp_path):
    values = np.linspace(-3, 3, NZ * NY * NX, dtype=np.float32).reshape(NZ, NY, NX)
    path = _scaled_file(tmp_path / "f32.fits", values, bscale=2.0, bzero=1.0)
    with image_data(path) as (_hdul, data):
        assert isinstance(data, ScaledArray)
        _same(np.asarray(data), _reference(path))


def test_unscaled_cube_is_read_as_it_was(tmp_path):
    raw = np.random.default_rng(1).integers(-1000, 1000, (NZ, NY, NX)).astype(np.int16)
    path = _scaled_file(tmp_path / "plain.fits", raw)          # no scaling keywords
    ds = ScientificFitsDataset(path)
    hdul, data = ds.open_memmap()
    try:
        assert not isinstance(data, ScaledArray)
        assert _is_mapped(data) and data.dtype.kind == "i"
        np.testing.assert_array_equal(np.asarray(data), raw)
    finally:
        hdul.close()
    with volume_data(path) as cube:
        assert not isinstance(cube, ScaledArray)
        np.testing.assert_array_equal(np.asarray(cube), raw)


# ── Out of core ─────────────────────────────────────────────────────────────


def test_a_large_scaled_cube_is_not_read_whole(tmp_path):
    """A cube of 12 MB stored (24 MB as float32): opening it, a plane, a
    spectrum, a strided volume and two lazy planes never hold more than
    half of it."""
    shape = (24, 512, 512)
    raw = np.zeros(shape, dtype=np.int16)
    raw[:, 100:110, 100:110] = 7
    raw[5, 0, 0] = BLANK16
    path = _scaled_file(tmp_path / "big.fits", raw, bscale=0.01, bzero=1.0, blank=BLANK16,
                        header=_header())
    full_float32 = int(np.prod(shape)) * 4
    ds = ScientificFitsDataset(path)
    tracemalloc.start()
    try:
        hdul, data = ds.open_memmap()
        plane = np.asarray(data[3])
        spectrum = np.asarray(data[:, 105, 105])
        coarse = np.asarray(data[::8, ::8, ::8])
        slice_body = worker_cube_slice(path, 3)
        with volume_data(path) as cube:
            lazy_sub = cube.view(np.s_[2:4])
            peak_view = np.asarray(lazy_sub)
        _current, peak = tracemalloc.get_traced_memory()
    finally:
        tracemalloc.stop()
    hdul.close()
    assert _is_mapped(data.raw)
    assert plane.shape == (512, 512) and spectrum.shape == (24,) and coarse.shape == (3, 64, 64)
    assert peak_view.shape == (2, 512, 512) and slice_body["width"] == 512
    assert float(plane[105, 105]) == pytest.approx(7 * 0.01 + 1.0, rel=1e-6)
    assert peak < full_float32 / 2, (peak, full_float32)


def test_open_does_not_touch_the_data_pages(tmp_path, monkeypatch):
    """Opening and asking for a plane never builds the whole cube's array."""
    raw = _stored((8, 64, 64), np.int16, blank=BLANK16)
    path = _scaled_file(tmp_path / "c.fits", raw, bscale=0.1, bzero=0.0, blank=BLANK16)
    whole = []
    real = ScaledArray.__array__

    def watch(self, dtype=None, copy=None):
        whole.append(self.shape)
        return real(self, dtype, copy)

    monkeypatch.setattr(ScaledArray, "__array__", watch)
    ds = ScientificFitsDataset(path)
    hdul, data = ds.open_memmap()
    try:
        cube = ScientificFitsDataset.squeeze_to_3d(data)
        assert isinstance(cube, ScaledArray) and cube.shape == (8, 64, 64)
        _ = cube[2, ::2, ::2]
        _ = cube.view(np.s_[1:3])
    finally:
        hdul.close()
    assert whole == []


def test_velocity_field_scaled_components(tmp_path):
    """A (3, nz, ny, nx) velocity cube stored as scaled integers."""
    from app.velocity_field import velocity_subgrid_worker

    raw = _stored((3, 8, 10, 12), np.int16, blank=BLANK16)
    h = fits.Header()
    path = _scaled_file(tmp_path / "vel.fits", raw, bscale=0.05, bzero=0.0, blank=BLANK16, header=h)
    ref = _reference(path)
    payload = velocity_subgrid_worker(path, 2, 9, 1, 8, 0, 6)
    assert (payload["x0"], payload["y0"], payload["z0"]) == (2, 1, 0)
    vectors = np.frombuffer(payload["raw_bytes"], dtype="<f4").reshape(-1, 3)
    want = ref[:, 0:6, 1:8, 2:9].reshape(3, -1).T
    _same(vectors, want)
    assert np.isnan(want).any()


# ── Callers that must stay lazy (a review found three that read the cube) ───


@pytest.fixture
def counted(monkeypatch):
    """The number of values scaled by ``apply_scaling`` since the fixture."""
    import app.fits_dataset as fd

    seen = []
    real = fd.apply_scaling

    def count(raw, scaling, dtype=np.float32):
        seen.append(int(np.size(raw)))
        return real(raw, scaling, dtype)

    monkeypatch.setattr(fd, "apply_scaling", count)
    return seen


def test_probe_stokes_and_cosmology_read_only_what_they_need(tmp_path, counted):
    from app.compute.cosmology import _read_plane
    from app.compute.polarisation import _read_stokes_cube

    nz = 30
    raw = _stored((nz, 64, 64), np.int16, blank=BLANK16)
    path = _scaled_file(tmp_path / "c.fits", raw, bscale=0.01, bzero=1.0, blank=BLANK16)
    plane = 64 * 64
    ref = _reference(path)

    counted.clear()
    got = worker_spectral_probe(path, 10, 12)["values"]
    assert max(counted) <= nz          # the pixel's spectrum, not the cube
    _same([np.nan if v is None else v for v in got], ref[:, 12, 10])

    counted.clear()
    got = _read_plane(ScientificFitsDataset(path), 3)
    assert max(counted) <= plane
    _same(got, ref[3])

    stokes = _scaled_file(tmp_path / "iquv.fits", _stored((4, 10, 64, 64), np.int16, blank=BLANK16),
                          bscale=0.01, bzero=0.0, blank=BLANK16,
                          header=_stokes_header())
    counted.clear()
    got = _read_stokes_cube(ScientificFitsDataset(stokes), "Q", channel=3, region=(10, 10, 8, 8),
                              authoritative=True)
    assert max(counted) <= 8 * 8 * 4   # the crop, not a Stokes plane
    assert got.shape == (1, 8, 8)


def _stokes_header() -> fits.Header:
    h = _header()
    h["CTYPE3"], h["CRVAL3"], h["CDELT3"], h["CRPIX3"] = "FREQ", 1.4e9, 1.0e6, 1.0
    h["CUNIT3"] = "Hz"
    h["CTYPE4"], h["CRVAL4"], h["CDELT4"], h["CRPIX4"] = "STOKES", 1.0, 1.0, 1.0
    return h


def test_mapped_cube_fallback_reads_scaled_files(scaled):
    """The moment's fallback reader (a key that is not a block of whole rows)."""
    import os

    from app.compute.moment import _mapped_cube

    path, _twin, _raw, _blank = scaled
    st = os.stat(path)
    cube = _mapped_cube(path, 0, (st.st_size, st.st_mtime_ns))
    _same(cube[2:6], _reference(path)[2:6])


def test_the_moment_fallback_scales_only_the_block_asked_for(tmp_path, counted):
    """_FitsCubeSource reading through the memory map (a key that is not a
    unit-step box): the block is scaled, not the channel range."""
    from app.compute.moment import _FitsCubeSource

    raw = _stored((NZ, NY, NX), np.int16, blank=BLANK16)
    path = _scaled_file(tmp_path / "c.fits", raw, bscale=0.5, bzero=2.0, blank=BLANK16)
    st = Path(path).stat()
    source = _FitsCubeSource(path, 0, 0, (NZ, NY, NX), np.float32)
    source.signature = (st.st_size, st.st_mtime_ns)
    counted.clear()
    block = source[np.s_[2:8:2, 3:9, 4:10]]        # a stepped key: the fallback
    assert block.shape == (3, 6, 6)
    assert sum(counted) <= block.size
    _same(block, _reference(path)[2:8:2, 3:9, 4:10])


def test_array_at_the_requested_precision(tmp_path):
    """int32 16777216 with BZERO=1 is 16777217 as float64 (float32 cannot say it)."""
    raw = np.array([[[16777216, 16777215, -2147483648]]], dtype=np.int32)
    path = _scaled_file(tmp_path / "p.fits", raw, bscale=1, bzero=1, blank=-2147483648)
    with image_data(path) as (_hdul, data):
        wide = np.asarray(data, dtype=np.float64)
        assert wide[0, 0, 0] == 16777217.0 and wide[0, 0, 1] == 16777216.0
        assert np.isnan(wide[0, 0, 2])
        assert np.asarray(data).dtype == np.float32
