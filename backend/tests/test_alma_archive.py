"""The ALMA archive source (issue #497): search, product list, fetch next to the backend.

No test reaches the network. The ADQL/CSV and the DataLink documents are
RECORDED responses of the real archive (tests/data/alma: the ObsCore rows of an
ARI-L cone around NGC 3351, the DataLink of ARI-L member uid://A001/X144/X8e and
of another member's tar, trimmed to a few files); the downloads are served by a
local HTTP server that stands in for the archive's file and SODA endpoints, with
the archive's own behaviour recorded in it (a SODA 400 "No overlap found.", a
200 that is an HTML page).
"""
from __future__ import annotations

import asyncio
import gzip
import http.server
import io
import tarfile
import threading
import urllib.parse
from contextlib import contextmanager
from pathlib import Path

import numpy as np
import pytest
from astropy.io import fits
from httpx import AsyncClient

from app import alma_archive as alma
from app import soda_datalink

DATA = Path(__file__).parent / "data" / "alma"


def _doc(name: str) -> bytes:
    return (DATA / name).read_bytes()


# ── search ───────────────────────────────────────────────────────────────────


def test_a_position_search_is_a_cone_on_the_footprint():
    adql = alma.build_query(ra=160.99, dec=11.7, radius_deg=0.01, ari_l=True)
    assert "INTERSECTS(CIRCLE('ICRS', 160.99000000, 11.70000000, 0.01000000), s_region) = 1" in adql
    assert "collections = 'ari_l'" in adql
    assert "dataproduct_type IN ('image', 'cube')" in adql
    assert adql.startswith("SELECT TOP 500 ")


def test_a_name_without_a_position_is_matched_against_the_archives_target_names():
    adql = alma.build_query(target="NGC 3351")
    # A space and an underscore are one character in ALMA's names; the wildcard is _.
    assert "UPPER(target_name) LIKE UPPER('%NGC_3351%')" in adql


def test_a_quote_in_a_name_cannot_end_the_literal():
    adql = alma.build_query(target="x' OR 1=1 --")
    # The quote is doubled and the blanks are wildcards: the literal is one string.
    assert "LIKE UPPER('%x''_OR_1=1_--%')" in adql


def test_a_band_matches_whole_words_so_that_band_1_does_not_find_band_10():
    adql = alma.build_query(band="1")
    assert "band_list = '1'" in adql and "band_list LIKE '1 %'" in adql
    assert "band_list LIKE '% 1'" in adql and "band_list LIKE '% 1 %'" in adql
    assert alma.build_query(band="Band 6").count("'6") >= 2
    for bad in ("0", "11", "x"):
        with pytest.raises(alma.AlmaError):
            alma.build_query(band=bad)


def test_a_frequency_range_keeps_the_rows_whose_coverage_overlaps_it():
    adql = alma.build_query(freq_min_ghz=200.0, freq_max_ghz=250.0)
    # em_* are wavelengths in metres: 250 GHz is the short end.
    short = 299792458.0 / 250e9
    long = 299792458.0 / 200e9
    assert f"em_max >= {short:.10g}" in adql and f"em_min <= {long:.10g}" in adql
    swapped = alma.build_query(freq_min_ghz=250.0, freq_max_ghz=200.0)
    assert swapped == adql


@pytest.mark.parametrize("kwargs", [
    {"ra": 10.0, "dec": 95.0}, {"ra": 10.0, "dec": 0.0, "radius_deg": 0.0},
    {"ra": 10.0, "dec": 0.0, "radius_deg": 3.0}, {"kinds": ("table",)},
    {"freq_min_ghz": -1.0}, {"ra": float("nan"), "dec": 0.0}])
def test_nonsense_is_refused_before_a_query_is_built(kwargs):
    with pytest.raises(alma.AlmaError):
        alma.build_query(**kwargs)


def test_the_rows_of_a_recorded_search_fold_into_observations():
    text = _doc("obscore_ngc3351_ari_l.csv").decode()
    import csv
    rows = list(csv.reader(io.StringIO(text)))
    observations = alma.group_observations(rows[0], rows[1:])
    members = {o["member"] for o in observations}
    assert len(observations) == len(members) > 1
    first = observations[0]
    assert first["ari_l"] and first["collection"] == "ari_l"
    assert first["datalink_url"].startswith("https://almascience.org/datalink/sync?ID=uid://")
    # Four spectral windows of a member are one entry, with their frequency range.
    assert first["windows"] >= 2
    assert first["freq_min_ghz"] < first["freq_max_ghz"]
    assert first["public"] and first["released"][:2] == "20"


def test_search_runs_the_query_through_the_shared_tap_runner(tmp_path, monkeypatch):
    seen = {}

    @contextmanager
    def archive(url, **kwargs):
        seen["url"], seen["kwargs"] = url, kwargs
        yield io.BytesIO(_doc("obscore_ngc3351_ari_l.csv"))

    monkeypatch.setattr("app.safe_fetch.safe_urlopen", archive)
    result = alma.search("", ra=160.99, dec=11.7, radius_deg=0.01, ari_l=True, max_rows=12,
                         output_path=str(tmp_path / "s.csv"))
    parsed = urllib.parse.urlparse(seen["url"])
    assert parsed.netloc == "almascience.eso.org" and parsed.path == "/tap/sync"
    query = dict(urllib.parse.parse_qsl(parsed.query))
    assert query["LANG"] == "ADQL" and query["MAXREC"] == "12"
    # The ALMA allowlist and name, not the VLKB's.
    assert seen["kwargs"]["allowlist_env"] == "VISIVO_ALMA_ALLOWED_HOSTS"
    assert "ALMA" in seen["kwargs"]["headers"]["User-Agent"]
    assert result["observations"] and result["total_rows"] == 12
    assert (tmp_path / "s.csv").is_file()


# ── products ─────────────────────────────────────────────────────────────────


def test_a_datalink_document_reads_into_links_and_service_descriptors():
    links, services = soda_datalink.read_links(_doc("datalink_tar.xml"))
    assert any(link.semantics == "#cutout" for link in links)
    soda = [s for s in services.values() if s.is_soda_sync()]
    assert soda and soda[0].access_url.startswith("https://almascience.eso.org/soda/sync?ID=")
    sized = [link for link in links if link.access_url.endswith("spw28.cube.I.pbcor.fits")]
    assert sized and sized[0].content_length == 38180160
    # A size the archive writes as 0 is "not measured", not an empty file.
    assert all(link.content_length is None or link.content_length > 0 for link in links)


def test_a_datalink_document_that_keeps_its_data_elsewhere_is_refused():
    hostile = (b'<?xml version="1.0"?><VOTABLE version="1.3" xmlns="http://www.ivoa.net/xml/VOTable/v1.3">'
               b'<RESOURCE><TABLE><FIELD name="ID" datatype="char" arraysize="*"/>'
               b'<DATA><BINARY><STREAM href="file:///etc/passwd"/></BINARY></DATA></TABLE></RESOURCE></VOTABLE>')
    with pytest.raises(ValueError):
        soda_datalink.read_links(hostile)


@pytest.mark.parametrize("name, kind, role, container, frequency", [
    ("member.uid___A001_X144_X8e.ari_l.NGC_3351_sci.spw0_86469MHz.12m.cube.I.pbcor.fits.tgz",
     "cube", "primary-beam corrected", "fits.tgz", 86.469),
    ("member.uid___A001_X144_X8e.ari_l.NGC_3351_sci.spw0_1_2_3_93341MHz.12m.cont.I.tt0.pbcor.fits.tgz",
     "image", "primary-beam corrected", "fits.tgz", 93.341),
    ("member.uid___A001_X1590_X1355.M33_sci.spw16.cube.I.pb.fits.gz", "cube", "primary beam",
     "fits.gz", None),
    ("member.uid___A001_X144_X8e.ari_l.NGC_3351_sci.spw0_86469MHz.12m.cube.I.mask.fits.tgz",
     "cube", "mask", "fits.tgz", 86.469)])
def test_alma_product_names_say_what_the_file_is(name, kind, role, container, frequency):
    info = alma.classify_product(name)
    assert (info["kind"], info["role"], info["container"]) == (kind, role, container)
    assert info["frequency_ghz"] == frequency


def test_the_spectral_windows_of_a_continuum_are_not_confused_with_its_frequency():
    info = alma.classify_product("member.uid___A001_X1_X2.ari_l.S_sci.spw0_1_2_3_93341MHz.12m.cont.I.fits.tgz")
    assert info["spw"] == "0,1,2,3" and info["frequency_ghz"] == 93.341


@pytest.mark.parametrize("name", ["member.uid___A001_X144_X8e.README.txt",
                                  "2013.1.00634.S_uid___A001_X144_X8e_001_of_001.tar",
                                  "member.uid___A001_X144_X8e.ari_l.hifa_image.weblog.tgz"])
def test_files_that_are_not_images_or_cubes_are_not_products(name):
    assert not alma.classify_product(name)["openable"]


@pytest.fixture
def recorded_archive(monkeypatch):
    """The archive's DataLink endpoints, answered from the recordings."""
    served = {
        "https://almascience.org/datalink/sync?ID=uid://A001/X144/X8e": "datalink_ari_l.xml",
        "https://almascience.org/datalink/sync?ID=uid://A001/X1590/X1355": "datalink_member.xml",
    }
    requests = []

    @contextmanager
    def fake(url, **kwargs):
        requests.append(url)
        if url in served:
            yield io.BytesIO(_doc(served[url]))
        elif "datalink/sync?ID=" in url and url.endswith("_001_of_001.tar"):
            yield io.BytesIO(_doc("datalink_tar.xml"))
        else:
            raise AssertionError(f"unexpected request {url}")

    monkeypatch.setattr(alma, "safe_urlopen", fake)
    return requests


def test_an_ari_l_member_lists_its_files_with_sizes_and_the_nested_tar(recorded_archive):
    listed = alma.list_products("https://almascience.org/datalink/sync?ID=uid://A001/X144/X8e")
    names = {p["name"]: p for p in listed["products"]}
    continuum = names[
        "member.uid___A001_X144_X8e.ari_l.NGC_3351_sci.spw0_1_2_3_93341MHz.12m.cont.I.tt0.pbcor.fits.tgz"]
    assert continuum["kind"] == "image" and continuum["size_bytes"] == 332805
    assert continuum["container"] == "fits.tgz" and continuum["field"] == "ngc_3351_sci"
    cube = names[
        "member.uid___A001_X144_X8e.ari_l.NGC_3351_sci.spw0_86469MHz.12m.cube.I.pbcor.fits.tgz"]
    assert cube["kind"] == "cube" and cube["size_bytes"] == 672481545
    # ARI-L files carry no SODA service; the nested tar's files do.
    assert not cube["soda_url"]
    soda = names["member.uid___A001_X1590_X1355.M33_sci.spw28.cube.I.pbcor.fits"]
    assert soda["soda_url"].startswith("https://almascience.eso.org/soda/sync?ID=member.uid___")
    # Weblog, README, tars: counted, not listed.
    assert listed["other"] >= 2
    assert len(recorded_archive) == 2     # the member, then the tar it points at


def test_the_science_target_is_listed_before_its_calibrators(recorded_archive):
    listed = alma.list_products("https://almascience.org/datalink/sync?ID=uid://A001/X144/X8e")
    fields = [p["field"] for p in listed["products"]]
    assert fields.index("j0006-0623_bp") > max(i for i, f in enumerate(fields) if f.endswith("_sci"))


def test_a_member_without_a_datalink_has_nothing_to_list():
    with pytest.raises(alma.AlmaError):
        alma.list_products("")


# ── fetch ────────────────────────────────────────────────────────────────────


def _fits_bytes(shape=(1, 1, 8, 8), fill=1.0) -> bytes:
    buffer = io.BytesIO()
    fits.PrimaryHDU(np.full(shape, fill, dtype=np.float32)).writeto(buffer)
    return buffer.getvalue()


def _tgz(member: str, payload: bytes, extra: dict[str, bytes] | None = None) -> bytes:
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w:gz") as archive:
        for name, data in {**(extra or {}), member: payload}.items():
            info = tarfile.TarInfo(name)
            info.size = len(data)
            archive.addfile(info, io.BytesIO(data))
    return buffer.getvalue()


class _Archive(http.server.BaseHTTPRequestHandler):
    """The archive's file and SODA endpoints, with their recorded behaviour."""

    routes: dict[str, tuple[int, str, bytes]] = {}
    seen: list[str] = []

    def do_GET(self):  # noqa: N802
        _Archive.seen.append(self.path)
        path = self.path.split("?", 1)[0]
        status, content_type, body = _Archive.routes.get(path, (404, "text/plain", b"nothing here"))
        if path == "/soda/sync":
            query = dict(urllib.parse.parse_qsl(urllib.parse.urlsplit(self.path).query))
            if "POS" not in query:
                status, content_type, body = 400, "text/plain", b"POS missing"
            elif query["POS"].startswith("CIRCLE 10.0"):
                status, content_type, body = 400, "text/plain", b"No overlap found."
            else:
                status, content_type, body = 200, "application/fits", _fits_bytes((1, 4, 3, 3), 7.0)
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):  # noqa: D401
        pass


@pytest.fixture
def archive_server(monkeypatch, tmp_path):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), _Archive)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    base = f"http://127.0.0.1:{server.server_address[1]}"
    _Archive.routes = {}
    _Archive.seen = []
    monkeypatch.setenv("VISIVO_ALMA_ALLOWED_HOSTS", "127.0.0.1")
    monkeypatch.setattr(alma, "cache_dir_provider", lambda: tmp_path / "archive")
    monkeypatch.setattr(alma, "in_use_provider", None)
    monkeypatch.delenv("VISIVO_ARCHIVE_CACHE_DIR", raising=False)
    try:
        yield base
    finally:
        server.shutdown()
        server.server_close()


def test_an_ari_l_tgz_is_unpacked_while_it_streams_and_the_archive_is_never_stored(archive_server):
    payload = _fits_bytes((1, 1, 16, 16), 3.0)
    _Archive.routes["/p/continuum.fits.tgz"] = (
        200, "application/octet-stream", _tgz("x/continuum.fits", payload, {"x/notes.txt": b"hi"}))
    fractions = []
    made = alma.fetch_product(archive_server + "/p/continuum.fits.tgz", name="continuum.fits.tgz",
                              progress=fractions.append)
    path = Path(made["path"])
    assert path.name == "continuum.fits" and path.read_bytes() == payload
    assert not made["cached"] and not made["cutout"] and made["source_bytes"] > 0
    assert fractions and fractions[-1] <= 0.98
    # Only the FITS is on disk: no .tgz, no partial file.
    assert sorted(p.name for p in path.parent.iterdir()) == ["continuum.fits"]
    again = alma.fetch_product(archive_server + "/p/continuum.fits.tgz", name="continuum.fits.tgz")
    assert again["cached"] and again["path"] == made["path"] and len(_Archive.seen) == 1


def test_a_whole_fits_and_a_gzip_are_kept_as_the_archive_sent_them(archive_server):
    payload = _fits_bytes()
    _Archive.routes["/p/a.fits"] = (200, "application/octet-stream", payload)
    _Archive.routes["/p/b.fits.gz"] = (200, "application/gzip", gzip.compress(payload))
    plain = alma.fetch_product(archive_server + "/p/a.fits", name="a.fits")
    zipped = alma.fetch_product(archive_server + "/p/b.fits.gz", name="b.fits.gz")
    assert Path(plain["path"]).read_bytes() == payload
    assert Path(zipped["path"]).name == "b.fits.gz"
    assert gzip.decompress(Path(zipped["path"]).read_bytes()) == payload


def test_a_page_the_archive_sends_instead_of_fits_is_reported_in_its_own_words(archive_server):
    _Archive.routes["/p/a.fits"] = (200, "text/html", b"<html><title>Down for maintenance</title></html>")
    with pytest.raises(alma.AlmaError, match="Down for maintenance"):
        alma.fetch_product(archive_server + "/p/a.fits", name="a.fits")
    assert not any((alma.cache_dir()).iterdir())    # nothing is left behind


def test_a_tgz_without_a_fits_says_what_it_holds(archive_server):
    _Archive.routes["/p/x.fits.tgz"] = (200, "application/octet-stream", _tgz("readme.txt", b"hello"))
    with pytest.raises(alma.AlmaError, match="no FITS"):
        alma.fetch_product(archive_server + "/p/x.fits.tgz", name="x.fits.tgz")


def test_a_cutout_asks_the_archive_to_cut_and_only_the_cutout_travels(archive_server):
    soda = archive_server + "/soda/sync?ID=member.x.cube.I.pbcor.fits"
    cut = alma.Cutout(23.268, 30.365, 0.003, band_m=(0.0013, 0.0014))
    made = alma.fetch_product(archive_server + "/p/huge.fits", name="member.x.cube.I.pbcor.fits",
                              soda_url=soda, cutout=cut)
    assert made["cutout"] and Path(made["path"]).name.endswith(".cutout.fits")
    with fits.open(made["path"]) as hdul:
        assert hdul[0].data.shape == (1, 4, 3, 3)
    asked = urllib.parse.urlsplit(_Archive.seen[0])
    query = dict(urllib.parse.parse_qsl(asked.query))
    assert query["ID"] == "member.x.cube.I.pbcor.fits"
    assert query["POS"] == "CIRCLE 23.26800000 30.36500000 0.00300000"
    assert query["BAND"] == "0.0013 0.0014"
    assert "+" not in asked.query          # spaces are %20, as SODA services expect
    assert "/p/huge.fits" not in "".join(_Archive.seen)   # the whole file was never requested


def test_a_cutout_the_archive_cannot_cut_is_refused_not_downloaded_whole(archive_server):
    with pytest.raises(alma.AlmaError, match="no cutout service"):
        alma.fetch_product(archive_server + "/p/huge.fits", cutout=alma.Cutout(1.0, 2.0, 0.01))
    assert _Archive.seen == []


def test_a_cutout_that_misses_the_field_says_so(archive_server):
    soda = archive_server + "/soda/sync?ID=member.x.cube.I.pbcor.fits"
    with pytest.raises(alma.AlmaError, match="No overlap found"):
        alma.fetch_product(archive_server + "/p/x.fits", soda_url=soda,
                           cutout=alma.Cutout(10.0, -60.0, 0.004))


def test_a_stop_ends_the_download_and_removes_what_was_written(archive_server):
    _Archive.routes["/p/a.fits"] = (200, "application/octet-stream", _fits_bytes((1, 1, 512, 512)))
    with pytest.raises(alma.FetchCancelled):
        alma.fetch_product(archive_server + "/p/a.fits", name="a.fits", stop=lambda: True)
    assert not any(alma.cache_dir().iterdir())


def test_a_product_the_disk_cannot_hold_is_refused_before_a_byte_is_read(archive_server, monkeypatch):
    monkeypatch.setattr(alma, "free_bytes", lambda directory=None: 10**6)
    with pytest.raises(alma.AlmaError, match="free"):
        alma.fetch_product(archive_server + "/p/a.fits", name="a.fits", size_hint=10**9)
    assert _Archive.seen == []


def test_the_download_limit_is_enforced_on_what_arrives_not_on_what_was_announced(
        archive_server, monkeypatch):
    _Archive.routes["/p/a.fits"] = (200, "application/octet-stream", _fits_bytes((1, 1, 256, 256)))
    monkeypatch.setenv("VISIVO_ALMA_MAX_BYTES", "1000")
    with pytest.raises(alma.AlmaError, match="limit"):
        alma.fetch_product(archive_server + "/p/a.fits", name="a.fits")


def test_the_cache_drops_the_oldest_product_but_never_one_an_open_dataset_reads(
        archive_server, monkeypatch):
    for name in ("a", "b", "c"):
        _Archive.routes[f"/p/{name}.fits"] = (200, "application/octet-stream",
                                              _fits_bytes((1, 1, 64, 64), ord(name)))
    monkeypatch.setattr(alma, "_RECENT_SECONDS", 0)
    first = alma.fetch_product(archive_server + "/p/a.fits", name="a.fits")
    monkeypatch.setattr(alma, "in_use_provider", lambda: {first["path"]})
    monkeypatch.setenv("VISIVO_ARCHIVE_CACHE_MAX_BYTES", str(Path(first["path"]).stat().st_size + 100))
    second = alma.fetch_product(archive_server + "/p/b.fits", name="b.fits")
    third = alma.fetch_product(archive_server + "/p/c.fits", name="c.fits")
    # `a` is read by an open dataset: it stays; `b` was the oldest of the others.
    assert Path(first["path"]).exists()
    assert not Path(second["path"]).exists()
    assert Path(third["path"]).exists()


def test_a_preview_is_a_grey_png_of_the_image(tmp_path):
    rng = np.random.default_rng(1)
    data = rng.normal(size=(1, 1, 600, 400)).astype(np.float32)
    data[0, 0, 200:260, 100:160] += 20.0
    data[0, 0, :5, :5] = np.nan
    path = tmp_path / "x.fits"
    fits.PrimaryHDU(data).writeto(path)
    png = alma.render_preview(str(path), max_pixels=128)
    from PIL import Image
    picture = Image.open(io.BytesIO(png))
    assert picture.mode == "L" and max(picture.size) <= 128
    assert picture.size[0] < picture.size[1]            # 400 wide, 600 tall, kept
    pixels = np.asarray(picture)
    assert pixels.max() > 200 and pixels.min() < 60     # the source is bright, the sky dark


# ── the routes ───────────────────────────────────────────────────────────────


@pytest.fixture
def routed(archive_server, monkeypatch, tmp_path):
    from app.routers import alma as routes
    monkeypatch.setattr(routes, "_resolve_target_sync",
                        lambda name: {"valid": True, "ra_deg": 160.99, "dec_deg": 11.7,
                                      "resolved_name": name.lower()})
    return routes


async def test_the_search_route_resolves_a_name_and_returns_observations(
        client: AsyncClient, auth_headers, routed, monkeypatch):
    @contextmanager
    def archive(url, **kwargs):
        yield io.BytesIO(_doc("obscore_ngc3351_ari_l.csv"))

    monkeypatch.setattr("app.safe_fetch.safe_urlopen", archive)
    reply = await client.post("/v1/alma/search", json={"target": "NGC 3351", "ari_l": True},
                              headers=auth_headers)
    body = reply.json()
    assert reply.status_code == 200 and body["valid"], body
    assert body["resolved_ra"] == 160.99 and body["resolved_name"] == "ngc 3351"
    assert "INTERSECTS(CIRCLE('ICRS', 160.99000000" in body["query"]
    assert body["observations"][0]["ari_l"] and body["observations"][0]["windows"] >= 2


async def test_the_search_route_wants_something_to_search_for(client: AsyncClient, auth_headers):
    reply = await client.post("/v1/alma/search", json={}, headers=auth_headers)
    assert reply.json()["valid"] is False and "target" in reply.json()["error"]


async def test_the_products_route_reports_sizes_and_the_free_disk(
        client: AsyncClient, auth_headers, recorded_archive, archive_server):
    reply = await client.post(
        "/v1/alma/products",
        json={"datalink_url": "https://almascience.org/datalink/sync?ID=uid://A001/X144/X8e"},
        headers=auth_headers)
    body = reply.json()
    assert body["valid"], body
    assert body["free_bytes"] > 0 and body["preview_max_bytes"] == alma.PREVIEW_MAX_BYTES
    assert any(p["size_bytes"] == 332805 for p in body["products"])


async def _finished(client, auth_headers, task_id):
    for _ in range(300):
        status = (await client.get(f"/v1/tasks/{task_id}", headers=auth_headers)).json()
        if status["status"] not in ("pending", "running"):
            return status
        await asyncio.sleep(0.02)
    raise AssertionError("the task did not end")


async def test_the_fetch_task_brings_an_ari_l_continuum_to_the_backend_and_it_opens(
        client: AsyncClient, auth_headers, routed, archive_server, tmp_path):
    payload = _fits_bytes((1, 1, 32, 32), 2.0)
    _Archive.routes["/p/continuum.fits.tgz"] = (200, "application/octet-stream",
                                                _tgz("continuum.fits", payload))
    created = await client.post(
        "/v1/tasks/alma_fetch",
        json={"url": archive_server + "/p/continuum.fits.tgz", "name": "continuum.fits.tgz",
              "size_bytes": 300}, headers=auth_headers)
    assert created.status_code == 200 and created.json()["valid"]
    status = await _finished(client, auth_headers, created.json()["task_id"])
    result = status["result"]
    assert status["status"] == "completed" and result["valid"], status
    assert result["name"] == "continuum.fits" and not result["cutout"]
    # The ordinary dataset open sees it: it is a dataset like any other.
    opened = await client.post("/v1/datasets/open", json={"path": result["path"]},
                               headers=auth_headers)
    assert opened.status_code == 200, opened.text
    assert opened.json().get("valid", True)


async def test_the_fetch_task_cuts_a_cube_through_soda_and_the_cutout_opens(
        client: AsyncClient, auth_headers, routed, archive_server):
    created = await client.post(
        "/v1/tasks/alma_fetch",
        json={"url": archive_server + "/p/cube.fits", "name": "cube.fits",
              "soda_url": archive_server + "/soda/sync?ID=cube.fits",
              "cutout": {"ra": 1.0, "dec": 2.0, "radius_deg": 0.01}}, headers=auth_headers)
    status = await _finished(client, auth_headers, created.json()["task_id"])
    result = status["result"]
    assert result["valid"] and result["cutout"], status
    opened = await client.post("/v1/datasets/open", json={"path": result["path"]},
                               headers=auth_headers)
    assert opened.status_code == 200, opened.text


async def test_a_refused_fetch_is_a_result_with_the_reason(
        client: AsyncClient, auth_headers, routed, archive_server):
    created = await client.post(
        "/v1/tasks/alma_fetch",
        json={"url": archive_server + "/p/cube.fits", "cutout": {"ra": 1, "dec": 2, "radius_deg": 0.01}},
        headers=auth_headers)
    result = (await _finished(client, auth_headers, created.json()["task_id"]))["result"]
    assert result["valid"] is False and "no cutout service" in result["error"]


async def test_the_preview_route_draws_a_small_image_and_refuses_a_cube(
        client: AsyncClient, auth_headers, routed, archive_server):
    _Archive.routes["/p/continuum.fits"] = (200, "application/octet-stream",
                                            _fits_bytes((1, 1, 40, 40), 4.0))
    reply = await client.post("/v1/alma/preview", json={"url": archive_server + "/p/continuum.fits",
                                                        "name": "member.x.cont.I.pbcor.fits"},
                              headers=auth_headers)
    assert reply.status_code == 200 and reply.content.startswith(b"\x89PNG")
    cube = await client.post("/v1/alma/preview", json={"url": archive_server + "/p/c.fits",
                                                       "name": "member.x.spw16.cube.I.pbcor.fits"},
                             headers=auth_headers)
    assert cube.status_code == 413
    big = await client.post("/v1/alma/preview",
                            json={"url": archive_server + "/p/c.fits", "name": "x.fits",
                                  "size_bytes": alma.PREVIEW_MAX_BYTES + 1}, headers=auth_headers)
    assert big.status_code == 413


async def test_a_host_the_deployment_does_not_trust_is_refused(
        client: AsyncClient, auth_headers, monkeypatch):
    monkeypatch.setenv("VISIVO_ALMA_ALLOWED_HOSTS", "almascience.eso.org")
    created = await client.post(
        "/v1/tasks/alma_fetch", json={"url": "http://127.0.0.1:9/x.fits"}, headers=auth_headers)
    result = (await _finished(client, auth_headers, created.json()["task_id"]))["result"]
    assert result["valid"] is False


# ── what the review found ────────────────────────────────────────────────────


def test_two_identical_fetches_at_once_download_once_and_both_get_the_file(archive_server):
    _Archive.routes["/p/a.fits"] = (200, "application/octet-stream", _fits_bytes((1, 1, 256, 256)))
    results, errors = [], []

    def go():
        try:
            results.append(alma.fetch_product(archive_server + "/p/a.fits", name="a.fits"))
        except Exception as exc:  # noqa: BLE001
            errors.append(exc)

    threads = [threading.Thread(target=go) for _ in range(4)]
    for t in threads:
        t.start()
    for t in threads:
        t.join(30)
    assert not errors
    assert len(results) == 4 and len({r["path"] for r in results}) == 1
    assert Path(results[0]["path"]).is_file()
    assert sorted(r["cached"] for r in results) == [False, True, True, True]
    assert len(_Archive.seen) == 1


def test_an_entry_being_written_is_never_evicted(archive_server, monkeypatch):
    monkeypatch.setattr(alma, "_RECENT_SECONDS", 0)
    monkeypatch.setenv("VISIVO_ARCHIVE_CACHE_MAX_BYTES", "1")
    old = alma.cache_dir() / "abc123"
    old.mkdir(parents=True)
    (old / "x.fits").write_bytes(b"x" * 1000)
    # While a fetch holds the entry (its lock), eviction passes it by, and does
    # not wait for it either (a fetch calling evict holds a lock of its own).
    with alma._held("abc123", None):
        assert alma.evict() == 0 and old.exists()
    assert alma.evict() > 0 and not old.exists()


def test_a_cutout_is_cached_by_the_service_that_cut_it_not_only_by_the_product(archive_server):
    cut = alma.Cutout(1.0, 2.0, 0.01)
    first = alma.fetch_product("https://x/p.fits", name="p.fits", cutout=cut,
                               soda_url=archive_server + "/soda/sync?ID=one")
    second = alma.fetch_product("https://x/p.fits", name="p.fits", cutout=cut,
                                soda_url=archive_server + "/soda/sync?ID=two")
    assert first["path"] != second["path"] and not second["cached"]


def test_a_preview_is_refused_from_the_header_before_a_compressed_image_is_decoded(
        tmp_path, monkeypatch):
    import tracemalloc
    data = np.zeros((1, 1, 2048, 2048), dtype=np.float32)       # 16 MiB decoded
    plain = tmp_path / "x.fits"
    fits.PrimaryHDU(data).writeto(plain)
    packed = tmp_path / "x.fits.gz"
    packed.write_bytes(gzip.compress(plain.read_bytes()))
    assert packed.stat().st_size < 64 * 1024                      # a few KiB on the wire
    monkeypatch.setattr(alma, "PREVIEW_MAX_EXPANDED_BYTES", 1024 * 1024)
    tracemalloc.start()
    try:
        with pytest.raises(alma.AlmaTooLarge, match="once decoded"):
            alma.render_preview(str(packed))
        _, peak = tracemalloc.get_traced_memory()
    finally:
        tracemalloc.stop()
    assert peak < 1024 * 1024         # the 16 MiB array was never made


def test_a_large_preview_is_read_in_bands_and_matches_the_whole_image_mean(tmp_path, monkeypatch):
    rng = np.random.default_rng(3)
    data = rng.normal(size=(3, 1, 640, 384)).astype(np.float32)   # three planes: averaged
    path = tmp_path / "x.fits"
    fits.PrimaryHDU(data).writeto(path)
    monkeypatch.setattr(alma, "_BAND_BYTES", 64 * 1024)           # many small bands
    banded = alma.render_preview(str(path), max_pixels=128)
    monkeypatch.setattr(alma, "_BAND_BYTES", 1 << 30)             # one band
    whole = alma.render_preview(str(path), max_pixels=128)
    assert banded == whole


def test_a_cached_product_over_the_calls_limit_is_not_handed_back_to_it(archive_server):
    _Archive.routes["/p/a.fits"] = (200, "application/octet-stream", _fits_bytes((1, 1, 128, 128)))
    first = alma.fetch_product(archive_server + "/p/a.fits", name="a.fits")
    assert Path(first["path"]).stat().st_size > 1000
    with pytest.raises(alma.AlmaTooLarge):
        alma.fetch_product(archive_server + "/p/a.fits", name="a.fits", max_bytes=1000)
    # Without the limit it is still the cached file.
    assert alma.fetch_product(archive_server + "/p/a.fits", name="a.fits")["cached"]


async def test_the_preview_route_answers_413_for_an_image_too_large_once_decoded(
        client: AsyncClient, auth_headers, routed, archive_server, monkeypatch):
    plain = _fits_bytes((1, 1, 512, 512))
    _Archive.routes["/p/c.fits.gz"] = (200, "application/gzip", gzip.compress(plain))
    monkeypatch.setattr(alma, "PREVIEW_MAX_EXPANDED_BYTES", 100 * 1024)
    reply = await client.post("/v1/alma/preview", json={"url": archive_server + "/p/c.fits.gz",
                                                        "name": "member.x.cont.I.pbcor.fits.gz"},
                              headers=auth_headers)
    assert reply.status_code == 413 and "decoded" in reply.json()["detail"]


def test_what_a_tgz_unpacks_to_is_bounded_not_only_what_came_over_the_wire(
        archive_server, monkeypatch):
    payload = _fits_bytes((1, 1, 512, 512))             # ~1 MB, compresses well
    body = _tgz("big.fits", payload)
    assert len(body) < len(payload) // 10
    _Archive.routes["/p/big.fits.tgz"] = (200, "application/octet-stream", body)
    monkeypatch.setenv("VISIVO_ALMA_MAX_BYTES", str(len(payload) // 2))
    with pytest.raises(alma.AlmaError, match="limit"):
        alma.fetch_product(archive_server + "/p/big.fits.tgz", name="big.fits.tgz")
    assert not any(alma.cache_dir().iterdir())
