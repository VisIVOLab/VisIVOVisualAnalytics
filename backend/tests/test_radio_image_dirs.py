"""CASA images and MIRIAD datasets open like the same image as FITS (issue #495).

The directory is converted once into an ordinary FITS file of the workspace
cache (app/radio_image_dirs.py, through app/compressed_fits.py), so the test
holds that file to a FITS file of the same image: pixels, WCS and beam, and then
the answers the viewers get from the API.

The CASA fixtures (tests/data/radio_images) were written by casacore; see
make_casa_fixtures.py there. ``big_casacore.fits`` is casacore's own export of
``big.image``. The MIRIAD dataset is written by tests/_miriad_writer.py in the
layout MIRIAD's own library reads (checked against casacore's MIRIAD reader).
"""
from __future__ import annotations

import os
import shutil
from pathlib import Path

import numpy as np
import pytest
from astropy.io import fits
from astropy.wcs import WCS
from httpx import AsyncClient

from app import compressed_fits as cf
from app import radio_image_dirs as rid
from app.classify import classify_path

from ._miriad_writer import H_DBLE, H_REAL, H_TXT, write_miriad_image
from .test_compressed_fits import _answers, _open

DATA = Path(__file__).parent / "data" / "radio_images"


@pytest.fixture(autouse=True)
def _cache(tmp_path, monkeypatch):
    monkeypatch.setenv("VISIVO_DECOMPRESS_CACHE_DIR", str(tmp_path / "converted"))
    monkeypatch.delenv("VISIVO_DECOMPRESS_CACHE_MAX_BYTES", raising=False)


@pytest.fixture
def casa(tmp_path) -> Path:
    """The fixtures copied into tmp_path: the tests touch and break them."""
    shutil.copytree(DATA, tmp_path / "radio")
    return tmp_path / "radio"


def _wcs_grid(header: fits.Header, shape) -> np.ndarray:
    """Where every pixel of the first two (sky) axes points, in degrees."""
    wcs = WCS(header, naxis=2)
    ys, xs = np.mgrid[0:shape[-2], 0:shape[-1]]
    ra, dec = wcs.all_pix2world(xs.ravel(), ys.ravel(), 0)
    return np.stack([ra, dec])


# ── CASA: the converted file against casacore's own export ──────────────────


def test_casa_image_converts_to_what_casacore_exports(casa):
    """Tiles with padded edges, a pixel mask, a rotated sky, one beam per
    channel: pixels (masked ones NaN), WCS and BEAMS as casacore writes them."""
    made = cf.materialize(casa / "big.image")
    assert made is not None and made.compression == "casa"
    assert made.path.name == "big.fits"
    with fits.open(made.path) as got, fits.open(casa / "big_casacore.fits") as ref:
        assert np.array_equal(got[0].data, ref[0].data, equal_nan=True)
        assert np.isnan(got[0].data).sum() == int(np.isnan(ref[0].data).sum()) > 0
        gh, rh = got[0].header, ref[0].header
        for key in ("NAXIS1", "NAXIS2", "NAXIS3", "NAXIS4", "CTYPE1", "CTYPE2", "CTYPE3",
                    "CTYPE4", "CUNIT4", "BUNIT", "RADESYS", "SPECSYS", "OBJECT", "TELESCOP"):
            assert gh[key] == rh[key], key
        for key in ("CRVAL1", "CRVAL2", "CRVAL3", "CRVAL4", "CDELT1", "CDELT2", "CDELT4",
                    "CRPIX1", "CRPIX2", "CRPIX3", "CRPIX4", "PC1_1", "PC1_2", "PC2_1",
                    "PC2_2", "RESTFRQ", "LONPOLE", "LATPOLE"):
            assert gh[key] == pytest.approx(rh[key], rel=1e-12), key
        assert np.allclose(_wcs_grid(gh, got[0].shape), _wcs_grid(rh, ref[0].shape),
                           rtol=0, atol=1e-10)
        assert [h.name for h in got] == ["PRIMARY", "BEAMS"]
        for column in ("BMAJ", "BMIN", "BPA", "CHAN", "POL"):
            assert np.allclose(got["BEAMS"].data[column], ref["BEAMS"].data[column])
        assert got["BEAMS"].header["NCHAN"] == ref["BEAMS"].header["NCHAN"] == 7


def test_a_conversion_is_made_once_and_again_for_a_changed_image(casa):
    first = cf.materialize(casa / "cube4d.image")
    assert not first.cache_hit
    again = cf.materialize(casa / "cube4d.image")
    assert again.cache_hit and again.path == first.path
    assert cf.cached_copy(casa / "cube4d.image").path == first.path
    assert cf.source_of(first.path) == str(casa / "cube4d.image")
    # A file inside the directory changed: the directory's own mtime does not
    # move, the files' do.
    tiles = casa / "cube4d.image" / "table.f0_TSM0"
    stamp = tiles.stat().st_mtime_ns + 5_000_000_000
    os.utime(tiles, ns=(stamp, stamp))
    assert not cf.materialize(casa / "cube4d.image").cache_hit


def test_what_is_a_dataset_directory(casa, tmp_path):
    assert rid.kind_of(casa / "cube4d.image") == "casa"
    assert rid.kind_of(casa / "cube4d.fits") is None            # a file
    assert rid.kind_of(casa) is None                            # a folder of datasets
    assert cf.compression_of(casa / "big.image") == "casa"
    assert cf.compression_of(casa / "cube4d.fits") is None
    assert rid.kind_of(tmp_path / "missing") is None


def test_casa_dataset_is_classified_and_previewed_as_an_image(casa):
    verdict = classify_path(casa / "big.image")
    assert (verdict["kind"], verdict["opener"], verdict["confident"]) == ("cube", "dataset", True)
    assert "CASA image" in verdict["detail"] and "37 × 29 × 7" in verdict["detail"]
    from app.file_preview import preview_path
    preview = preview_path(casa / "big.image")
    assert preview["format"].startswith("CASA image") and "CTYPE1" in preview["text"]
    assert "RA---SIN" in preview["text"]


# ── CASA: the same image as FITS and as a CASA image in the app ─────────────


@pytest.mark.asyncio
async def test_casa_image_answers_as_the_fits_it_came_from(
        client: AsyncClient, auth_headers: dict, casa):
    expected = await _answers(client, auth_headers, casa / "cube4d.fits")
    got = await _answers(client, auth_headers, casa / "cube4d.image")
    for key in ("kind", "shape", "ctype", "bunit", "preview", "slice", "moment", "spectrum"):
        assert got[key] == expected[key], key
    opened_fits = await _open(client, auth_headers, casa / "cube4d.fits")
    opened_casa = await _open(client, auth_headers, casa / "cube4d.image")
    for key, value in opened_fits.items():
        if key in ("dataset_id", "session_id", "path", "source_path", "resolved_path",
                   "filename", "compression", "cache_hit"):
            continue
        assert opened_casa.get(key) == value, key
    assert opened_casa["beam_major"] == pytest.approx(1.5 / 3600, rel=1e-6)
    from app.sessions import REGISTRY
    entry = REGISTRY.peek(got["headers"]["X-Visivo-Session"]).datasets[got["dataset_id"]]
    assert entry["source_path"] == str(casa / "cube4d.image")      # what the user opened
    assert entry["compression"] == "casa"
    assert Path(entry["path"]).suffix == ".fits"                    # what the readers read


@pytest.mark.asyncio
async def test_a_casa_image_in_the_file_browser(client: AsyncClient, auth_headers: dict, casa):
    listing = (await client.get("/v1/files/list", params={"path": str(casa)},
                                headers=auth_headers)).json()
    by_name = {e["name"]: e for e in listing["entries"]}
    assert by_name["big.image"]["dataset"] == "casa" and by_name["big.image"]["type"] == "directory"
    assert by_name["big.image"]["is_fits"] is False
    assert by_name["cube4d.fits"]["dataset"] == ""
    inside = (await client.get("/v1/files/list", params={"path": str(casa / "big.image")},
                               headers=auth_headers)).json()
    assert {e["dataset"] for e in inside["entries"]} == {""}      # mask0 is no image of its own...
    header = (await client.post("/v1/files/header", json={"path": str(casa / "big.image")},
                                headers=auth_headers)).json()
    assert header["valid"] and any("CTYPE1" in str(c) for c in header["cards"])


@pytest.mark.asyncio
async def test_decompress_task_converts_a_casa_image(client: AsyncClient, auth_headers: dict,
                                                     casa):
    created = (await client.post("/v1/tasks/decompress", json={"path": str(casa / "big.image")},
                                 headers=auth_headers)).json()
    assert created["valid"]
    for _ in range(100):
        task = (await client.get(f"/v1/tasks/{created['task_id']}", headers=auth_headers)).json()
        if task["status"] in ("completed", "failed"):
            break
        await __import__("asyncio").sleep(0.05)
    assert task["status"] == "completed", task
    assert task["result"]["compression"] == "casa" and task["result"]["decompressed_bytes"] > 0


# ── CASA: what it refuses, and says so ──────────────────────────────────────


def test_a_truncated_casa_image_is_refused_by_name(casa):
    tiles = casa / "big.image" / "table.f0_TSM0"
    tiles.write_bytes(tiles.read_bytes()[:1000])
    with pytest.raises(cf.CompressedFitsError, match="truncated"):
        cf.materialize(casa / "big.image")
    assert not any(Path(os.environ["VISIVO_DECOMPRESS_CACHE_DIR"]).glob("*/*.fits"))


def test_a_link_out_of_the_image_directory_is_not_followed(casa, tmp_path):
    outside = tmp_path / "secret.bin"
    outside.write_bytes(bytes(46080))
    tiles = casa / "big.image" / "table.f0_TSM0"
    tiles.unlink()
    tiles.symlink_to(outside)
    with pytest.raises(cf.CompressedFitsError, match="outside the image's directory"):
        cf.materialize(casa / "big.image")


def test_a_mask_directory_that_is_a_link_out_is_not_followed(casa, tmp_path):
    outside = tmp_path / "elsewhere"
    shutil.move(str(casa / "big.image" / "mask0"), outside)
    (casa / "big.image" / "mask0").symlink_to(outside, target_is_directory=True)
    with pytest.raises(cf.CompressedFitsError, match="outside the image's directory"):
        cf.materialize(casa / "big.image")


def test_the_sky_frame_is_the_native_one_not_the_conversion_layer(casa):
    """crval, cdelt and pc are in the frame CASA stores them in; a conversion
    system set for display (here Galactic over a J2000 image) changes none."""
    from app.casa_image import _fits_header, _read_table
    keywords = _read_table(casa / "cube4d.image").keywords
    keywords["coords"]["direction0"]["conversionSystem"] = "GALACTIC"
    header, _ = _fits_header(keywords, (12, 10, 1, 5), -32)
    assert (header["CTYPE1"], header["CTYPE2"], header["RADESYS"]) == (
        "RA---SIN", "DEC--SIN", "FK5")
    assert header["CRVAL1"] == pytest.approx(150.1)


def test_a_table_info_that_is_a_link_out_is_not_read(casa, tmp_path):
    """The listing asks every folder what it is: a link out of the directory
    must not be followed even to say "Type = Image"."""
    outside = tmp_path / "info.txt"
    outside.write_text("Type = Image\nSubType =\n")
    info = casa / "big.image" / "table.info"
    info.unlink()
    info.symlink_to(outside)
    assert rid.kind_of(casa / "big.image") is None
    assert cf.compression_of(casa / "big.image") is None
    assert classify_path(casa / "big.image")["kind"] == "directory"


def test_a_same_size_member_with_an_older_time_is_converted_again(casa):
    """The cache fingerprint covers every member, not totals: tiles replaced by
    others of the same size, stamped older than a sibling, are not a cache hit."""
    image = casa / "cube4d.image"
    newer = int(max(p.stat().st_mtime_ns for p in image.iterdir() if p.is_file())) + 10**10
    for member in image.rglob("*"):
        if member.is_file():
            os.utime(member, ns=(newer, newer))
    first = cf.materialize(image)
    with fits.open(first.path) as hdul:
        before = np.array(hdul[0].data)
    tiles = image / "table.f0_TSM0"
    size = tiles.stat().st_size
    tiles.write_bytes(np.full(size // 4, 7.0, dtype="<f4").tobytes())
    os.utime(tiles, ns=(newer - 5 * 10**9, newer - 5 * 10**9))      # older than the others
    second = cf.materialize(image)
    assert not second.cache_hit
    with fits.open(second.path) as hdul:
        assert np.all(hdul[0].data == 7.0) and not np.array_equal(hdul[0].data, before)


def test_a_directory_that_is_not_an_image_is_not_one(tmp_path):
    (tmp_path / "table.dat").write_bytes(b"\xbe\xbe\xbe\xbe")
    (tmp_path / "table.info").write_text("Type = Measures\nSubType =\n")
    assert rid.kind_of(tmp_path) is None
    assert classify_path(tmp_path)["kind"] == "directory"


# ── MIRIAD ───────────────────────────────────────────────────────────────────

D = np.pi / 180
_AXES = {
    "ctype1": (H_TXT, "RA---SIN"), "crval1": (H_DBLE, 150.1 * D),
    "cdelt1": (H_DBLE, -2.0 / 3600 * D), "crpix1": (H_DBLE, 7.0),
    "ctype2": (H_TXT, "DEC--SIN"), "crval2": (H_DBLE, 2.2 * D),
    "cdelt2": (H_DBLE, 2.0 / 3600 * D), "crpix2": (H_DBLE, 5.0),
    "ctype3": (H_TXT, "VELO-LSR"), "crval3": (H_DBLE, 25.0), "cdelt3": (H_DBLE, 0.5),
    "crpix3": (H_DBLE, 1.0), "bunit": (H_TXT, "Jy/beam"),
    "bmaj": (H_REAL, 3.0 / 3600 * D), "bmin": (H_REAL, 2.0 / 3600 * D), "bpa": (H_REAL, 35.0),
    "restfreq": (H_DBLE, 115.271202), "epoch": (H_REAL, 2000.0), "telescop": (H_TXT, "ATCA"),
    "object": (H_TXT, "MIRSRC"),
}


def _miriad(tmp_path: Path) -> tuple[Path, np.ndarray]:
    pixels = np.random.default_rng(5).normal(0, 1, (5, 9, 13)).astype(np.float32)
    write_miriad_image(tmp_path / "cube.mir", pixels, _AXES)
    return tmp_path / "cube.mir", pixels


def _same_as_fits(tmp_path: Path, pixels: np.ndarray) -> Path:
    """The FITS file of the same image: degrees, a radio velocity in m/s."""
    header = fits.Header()
    header.update({"CTYPE1": "RA---SIN", "CRVAL1": 150.1, "CDELT1": -2.0 / 3600, "CRPIX1": 7.0,
                   "CUNIT1": "deg", "CTYPE2": "DEC--SIN", "CRVAL2": 2.2, "CDELT2": 2.0 / 3600,
                   "CRPIX2": 5.0, "CUNIT2": "deg", "CTYPE3": "VRAD", "CRVAL3": 25000.0,
                   "CDELT3": 500.0, "CRPIX3": 1.0, "CUNIT3": "m/s", "BUNIT": "Jy/beam",
                   "BMAJ": float(np.float32(3.0 / 3600 * D)) / D, "BMIN":
                   float(np.float32(2.0 / 3600 * D)) / D, "BPA": 35.0,
                   "RESTFRQ": 115.271202e9, "SPECSYS": "LSRK", "RADESYS": "FK5",
                   "EQUINOX": 2000.0, "TELESCOP": "ATCA", "OBJECT": "MIRSRC"})
    fits.PrimaryHDU(pixels, header).writeto(tmp_path / "same.fits")
    return tmp_path / "same.fits"


def test_miriad_dataset_converts_to_fits(tmp_path):
    source, pixels = _miriad(tmp_path)
    assert rid.kind_of(source) == "miriad"
    made = cf.materialize(source)
    assert made.compression == "miriad" and made.path.name == "cube.fits"
    with fits.open(made.path) as hdul:
        assert np.array_equal(hdul[0].data, pixels)
        h = hdul[0].header
    assert (h["CTYPE1"], h["CTYPE2"], h["CTYPE3"], h["CUNIT3"]) == (
        "RA---SIN", "DEC--SIN", "VRAD", "m/s")
    assert h["CRVAL1"] == pytest.approx(150.1) and h["CDELT1"] == pytest.approx(-2.0 / 3600)
    assert h["CRVAL3"] == pytest.approx(25000.0) and h["CDELT3"] == pytest.approx(500.0)
    assert h["RESTFRQ"] == pytest.approx(115.271202e9)
    assert h["BMAJ"] == pytest.approx(3.0 / 3600, rel=1e-6)
    assert h["BMIN"] == pytest.approx(2.0 / 3600, rel=1e-6) and h["BPA"] == 35.0
    assert (h["BUNIT"], h["SPECSYS"], h["RADESYS"], h["TELESCOP"]) == (
        "Jy/beam", "LSRK", "FK5", "ATCA")


def test_miriad_felo_axis_is_linear_in_the_frequency_it_converts_to(tmp_path):
    """A FELO axis is labelled in optical velocity but is linear in frequency:
    the converted file is that frequency grid."""
    items = {**_AXES, "ctype3": (H_TXT, "FELO-HEL"), "crval3": (H_DBLE, 20.0),
             "cdelt3": (H_DBLE, -1.0)}
    pixels = np.zeros((4, 3, 3), dtype=np.float32)
    write_miriad_image(tmp_path / "felo.mir", pixels, items)
    with fits.open(cf.materialize(tmp_path / "felo.mir").path) as hdul:
        h = hdul[0].header
    c, rest = 299792.458, 115.271202e9
    assert h["CTYPE3"] == "FREQ" and h["SPECSYS"] == "BARYCENT"
    assert h["CRVAL3"] == pytest.approx(rest / (1 + 20.0 / c), rel=1e-12)
    nu = lambda v: rest / (1 + v / c)                                  # noqa: E731
    assert h["CDELT3"] == pytest.approx(nu(19.0) - nu(20.0), rel=1e-4)


@pytest.mark.asyncio
async def test_miriad_dataset_answers_as_the_same_fits(
        client: AsyncClient, auth_headers: dict, tmp_path):
    source, pixels = _miriad(tmp_path)
    same = _same_as_fits(tmp_path, pixels)
    expected = await _answers(client, auth_headers, same)
    got = await _answers(client, auth_headers, source)
    for key in ("kind", "shape", "ctype", "bunit", "preview", "slice", "moment", "spectrum"):
        assert got[key] == expected[key], key
    assert classify_path(source)["kind"] == "cube"


def test_a_miriad_header_cut_inside_an_item_is_refused(tmp_path):
    """A header cut in the middle of a value is not read as zero."""
    source, _ = _miriad(tmp_path)
    header = (source / "header").read_bytes()
    start = header.index(b"crval1")
    for cut in (start + 16 + 6, start + 5, len(header) - 8):     # in a double, a name, the end
        (source / "header").write_bytes(header[:cut])
        with pytest.raises(cf.CompressedFitsError, match="truncated|cut short|damaged"):
            cf.materialize(source)


def test_miriad_without_an_image_or_with_a_short_one_says_so(tmp_path):
    source, pixels = _miriad(tmp_path)
    image = source / "image"
    image.write_bytes(image.read_bytes()[:100])
    with pytest.raises(cf.CompressedFitsError, match="truncated"):
        cf.materialize(source)
    (tmp_path / "visits").mkdir()
    (tmp_path / "visits" / "header").write_bytes(b"")
    assert rid.kind_of(tmp_path / "visits") is None
