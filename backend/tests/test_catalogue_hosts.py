"""Mirror fallback for SIMBAD, VizieR and Sesame (issue #888).

Every service is mocked: a fake astroquery client, a fake ``requests.get`` and a
fake ``safe_urlopen``. Nothing here opens a socket.
"""
from __future__ import annotations

import io
import urllib.error
from types import SimpleNamespace
from unittest.mock import MagicMock, patch

import pytest
import requests

from app import catalogue_hosts as ch

CDS_PAGE = "<html><body><h1>This page is currently unavailable</h1></body></html>"


@pytest.fixture(autouse=True)
def _clean_hosts(monkeypatch):
    for name in ch.ENV_VARS.values():
        monkeypatch.delenv(name, raising=False)
    ch._failed_at.clear()
    yield
    ch._failed_at.clear()


def _http_error(status: int, text: str = "") -> requests.HTTPError:
    response = requests.Response()
    response.status_code = status
    response._content = text.encode()
    return requests.HTTPError(f"{status} Error", response=response)


# ── configuration ────────────────────────────────────────────────────────────

def test_defaults_name_cds_first_then_the_mirror():
    assert ch.configured_hosts("vizier") == ("vizier.cds.unistra.fr", "vizier.cfa.harvard.edu")
    assert ch.configured_hosts("simbad")[0] == "simbad.cds.unistra.fr"
    assert ch.configured_hosts("sesame")[0].startswith("https://cds.unistra.fr/")


def test_environment_overrides_and_drops_duplicates(monkeypatch):
    monkeypatch.setenv("VISIVO_VIZIER_HOSTS", " v.site.example , v.cfa.example,V.SITE.EXAMPLE,")
    assert ch.configured_hosts("vizier") == ("v.site.example", "v.cfa.example")


def test_timeouts_fall_back_on_nonsense(monkeypatch):
    monkeypatch.setenv("VISIVO_CATALOGUE_CONNECT_TIMEOUT", "abc")
    monkeypatch.setenv("VISIVO_CATALOGUE_READ_TIMEOUT", "-3")
    assert ch.connect_timeout() == 6.0 and ch.read_timeout() == 120.0


# ── what counts as a host being unavailable ──────────────────────────────────

def test_cds_maintenance_page_is_unavailable():
    reason = ch.host_failure(_http_error(404, CDS_PAGE))
    assert "maintenance page" in reason


def test_plain_404_5xx_timeout_and_refusal_are_unavailable():
    assert ch.host_failure(_http_error(404, "nope")) == "HTTP 404 (not found)"
    assert ch.host_failure(_http_error(503)) == "HTTP 503"
    assert ch.host_failure(requests.exceptions.ConnectTimeout("t")) == "no answer in time"
    assert ch.host_failure(requests.exceptions.ConnectionError("refused")) == "connection failed"
    assert ch.host_failure(ch.UnusableReply("x")) == "an answer that is not what was asked for"


def test_pyvo_capabilities_404_is_unavailable():
    from pyvo.dal.exceptions import DALServiceError

    text = ("Unable to access the capabilities endpoint at:\n"
            "- https://simbad.cds.unistra.fr/simbad/sim-tap/capabilities: 404 Not Found\n")
    assert ch.host_failure(DALServiceError(text)) == "HTTP 404 (not found)"


def test_our_own_mistakes_are_not_unavailability():
    assert ch.host_failure(_http_error(400, "bad ADQL")) is None
    assert ch.host_failure(ValueError("bad radius")) is None
    assert ch.host_failure(KeyError("x")) is None


# ── trying the hosts ─────────────────────────────────────────────────────────

def test_mirror_answers_when_the_primary_is_down():
    seen = []

    def call(host):
        seen.append(host)
        if host.startswith("vizier.cds"):
            raise _http_error(404, CDS_PAGE)
        return {"rows": 3}

    result, host = ch.query_with_mirrors("vizier", call)
    assert result == {"rows": 3} and host == "vizier.cfa.harvard.edu"
    assert seen == ["vizier.cds.unistra.fr", "vizier.cfa.harvard.edu"]


def test_all_down_names_every_host_and_what_it_said():
    def call(host):
        if "cds" in host:
            raise _http_error(404, CDS_PAGE)
        raise requests.exceptions.ConnectTimeout("t")

    with pytest.raises(ch.CatalogueUnavailable) as info:
        ch.query_with_mirrors("simbad", call)
    message = str(info.value)
    assert "SIMBAD is not available" in message
    assert "simbad.cds.unistra.fr: its maintenance page" in message
    assert "simbad.harvard.edu: no answer in time" in message
    assert "VISIVO_SIMBAD_HOSTS" in message
    assert [a.host for a in info.value.attempts] == list(ch.DEFAULT_HOSTS["simbad"])


def test_a_bad_request_is_raised_at_once_without_asking_the_mirror():
    seen = []

    def call(host):
        seen.append(host)
        raise _http_error(400, "bad request")

    with pytest.raises(requests.HTTPError):
        ch.query_with_mirrors("vizier", call)
    assert seen == ["vizier.cds.unistra.fr"]


def test_a_host_that_failed_is_tried_last_next_time():
    def down_primary(host):
        if "cds" in host:
            raise requests.exceptions.ConnectTimeout("t")
        return "ok"

    ch.query_with_mirrors("vizier", down_primary)
    seen = []
    ch.query_with_mirrors("vizier", lambda h: seen.append(h) or "ok")
    assert seen == ["vizier.cfa.harvard.edu"]  # no wait on the dead primary
    # ...and when the primary is back it is simply the fallback, not removed.
    assert ch.ordered_hosts("vizier") == ["vizier.cfa.harvard.edu", "vizier.cds.unistra.fr"]


# ── the clients: per instance, never the global configuration ────────────────

def test_clients_bind_their_host_without_touching_astroquery_conf():
    from astroquery.simbad import conf as simbad_conf
    from astroquery.vizier import conf as vizier_conf

    before = (list(vizier_conf.server) if isinstance(vizier_conf.server, list) else vizier_conf.server,
              simbad_conf.server)
    vizier = ch.vizier_client("vizier.site.example", 100)
    simbad = ch.simbad_client("simbad.site.example", 100)
    assert vizier.VIZIER_SERVER == "vizier.site.example"
    assert vizier.TIMEOUT == (6.0, 120.0)
    assert simbad.server == "simbad.site.example"
    assert simbad.tap.baseurl == "https://simbad.site.example/simbad/sim-tap"
    assert (list(vizier_conf.server) if isinstance(vizier_conf.server, list) else vizier_conf.server,
            simbad_conf.server) == before
    # two clients for two hosts do not share the host
    other = ch.simbad_client("simbad.other.example", 100)
    assert simbad.server == "simbad.site.example" and other.server == "simbad.other.example"


def test_simbad_session_gets_a_default_timeout():
    simbad = ch.simbad_client("simbad.site.example", 10)
    adapter = simbad._session.get_adapter("https://simbad.site.example/x")
    captured = {}
    with patch("requests.adapters.HTTPAdapter.send",
               lambda self, request, **kw: captured.update(kw) or MagicMock()):
        adapter.send(requests.Request("GET", "https://simbad.site.example/x").prepare())
    assert captured["timeout"] == (6.0, 120.0)


# ── Sesame ───────────────────────────────────────────────────────────────────

def _reply(text: str, status: int = 200):
    response = requests.Response()
    response.status_code = status
    response._content = text.encode()
    return response


M31 = "# M31\n#=S=Simbad (CDS):    1\n%J 010.684708 +41.268750 = 00:42:44.33 +41:16:07.5\n"


def test_sesame_uses_the_mirror_when_cds_is_down():
    calls = []

    def fake_get(url, **kwargs):
        calls.append((url, kwargs["timeout"]))
        if "://cds.unistra.fr/" in url:
            return _reply(CDS_PAGE, 404)
        return _reply(M31)

    with patch("requests.get", fake_get):
        ra, dec, base = ch.sesame_resolve("M 31")
    assert (ra, dec) == pytest.approx((10.684708, 41.26875))
    assert base.startswith("https://vizier.cfa.harvard.edu/")
    assert calls[0][0] == "https://cds.unistra.fr/cgi-bin/nph-sesame/SNV?M%2031"
    assert calls[0][1][0] == 6.0  # a short connect timeout


def test_sesame_unknown_name_is_not_an_outage_and_not_retried():
    calls = []

    def fake_get(url, **kwargs):
        calls.append(url)
        return _reply("# nosuch\n#!!! No known catalog could resolve the identifier\n")

    with patch("requests.get", fake_get):
        with pytest.raises(ch.NameNotFound):
            ch.sesame_resolve("nosuch")
    assert len(calls) == 1


def test_sesame_web_page_with_status_200_counts_as_down():
    def fake_get(url, **kwargs):
        if "://cds.unistra.fr/" in url:
            return _reply("<html>maintenance</html>")
        return _reply(M31)

    with patch("requests.get", fake_get):
        assert ch.sesame_resolve("M31")[2].startswith("https://vizier.cfa")


def test_resolver_reports_an_outage_but_does_not_cache_it():
    import app.dependencies as deps

    deps.clear_resolver_cache()
    with patch("requests.get", lambda *a, **k: _reply(CDS_PAGE, 404)):
        down = deps._resolve_target_sync("M31")
    assert down["valid"] is False
    assert "cds.unistra.fr" in down["error"] and "vizier.cfa.harvard.edu" in down["error"]
    ch._failed_at.clear()
    with patch("requests.get", lambda *a, **k: _reply(M31)):
        up = deps._resolve_target_sync("M31")
    assert up["valid"] is True and up["source"] == "sesame"
    deps.clear_resolver_cache()


# ── the cross-match, end to end over fake clients ────────────────────────────

def test_crossmatch_falls_back_and_reports_the_host(synthetic_fits_image):
    from app.compute.astrometry import worker_crossmatch

    hosts = []

    def fake_vizier(host, row_limit):
        hosts.append(host)
        client = MagicMock()
        if "cds" in host:
            client.query_region.side_effect = _http_error(404, CDS_PAGE)
        else:
            client.query_region.return_value = []
        return client

    with patch("app.compute.astrometry.vizier_client", fake_vizier):
        result = worker_crossmatch(str(synthetic_fits_image), 60.0, "2MASS", 50)
    assert hosts == ["vizier.cds.unistra.fr", "vizier.cfa.harvard.edu"]
    assert result["catalogue_host"] == "vizier.cfa.harvard.edu"


def test_crossmatch_all_hosts_down_raises_the_named_outage(synthetic_fits_image):
    from app.compute.astrometry import worker_crossmatch

    def fake_simbad(host, row_limit):
        client = MagicMock()
        client.query_region.side_effect = requests.exceptions.ConnectTimeout("t")
        return client

    with patch("app.compute.astrometry.simbad_client", fake_simbad):
        with pytest.raises(ch.CatalogueUnavailable) as info:
            worker_crossmatch(str(synthetic_fits_image), 60.0, "simbad", 50)
    assert "simbad.harvard.edu: no answer in time" in str(info.value)


# ── cone search ──────────────────────────────────────────────────────────────

VOTABLE = (b'<?xml version="1.0"?><VOTABLE version="1.3" xmlns="http://www.ivoa.net/xml/VOTable/v1.3">'
           b'<RESOURCE><TABLE><FIELD name="RAJ2000" datatype="double"/>'
           b'<FIELD name="DEJ2000" datatype="double"/><DATA><TABLEDATA>'
           b'<TR><TD>10.5</TD><TD>41.2</TD></TR></TABLEDATA></DATA></TABLE></RESOURCE></VOTABLE>')


def _http_url_error(code: int, body: bytes = b""):
    return urllib.error.HTTPError("https://x", code, "err", {}, io.BytesIO(body))


@pytest.fixture
def no_probe(monkeypatch):
    """The connection probe opens a socket: replace it with success."""
    monkeypatch.setattr("socket.create_connection", lambda *a, **k: MagicMock())


def _cone(tmp_path, url, fake_open):
    from app import cone_search

    with patch("app.safe_fetch.safe_urlopen", fake_open):
        return cone_search.run_cone_search(url, 10.5, 41.2, 0.1, 2, str(tmp_path / "o.csv"))


def _response(payload: bytes):
    handle = MagicMock()
    handle.__enter__.return_value = handle
    handle.read.return_value = payload
    return handle


def test_cone_search_uses_the_vizier_mirror(tmp_path, no_probe):
    urls = []

    def fake_open(url, **kwargs):
        urls.append(url)
        if "vizier.cds" in url:
            raise _http_url_error(404, CDS_PAGE.encode())
        return _response(VOTABLE)

    result = _cone(tmp_path, "https://vizier.cds.unistra.fr/viz-bin/conesearch/II/246/out", fake_open)
    assert result["total_rows"] == 1
    assert result["url"].startswith("https://vizier.cfa.harvard.edu/viz-bin/conesearch/II/246/out?")
    assert [u.split("/")[2] for u in urls] == ["vizier.cds.unistra.fr", "vizier.cfa.harvard.edu"]


def test_cone_search_all_down_names_the_hosts(tmp_path, no_probe):
    from app.cone_search import ConeSearchError

    def fake_open(url, **kwargs):
        if "vizier.cds" in url:
            raise _http_url_error(404, CDS_PAGE.encode())
        return _response(b"<html>maintenance</html>")

    with pytest.raises(ConeSearchError) as info:
        _cone(tmp_path, "https://vizier.cds.unistra.fr/viz-bin/conesearch/II/246/out", fake_open)
    text = str(info.value)
    assert "vizier.cds.unistra.fr: its maintenance page" in text
    assert "vizier.cfa.harvard.edu: an answer that is not a VOTable" in text


def test_cone_search_probe_skips_a_host_that_never_connects(tmp_path, monkeypatch):
    import socket

    def probe(address, timeout=None):
        if address[0].startswith("vizier.cds"):
            raise socket.timeout("timed out")
        return MagicMock()

    monkeypatch.setattr("socket.create_connection", probe)
    seen = []

    def fake_open(url, **kwargs):
        seen.append(url)
        return _response(VOTABLE)

    result = _cone(tmp_path, "https://vizier.cds.unistra.fr/viz-bin/conesearch/II/246/out", fake_open)
    assert len(seen) == 1 and "cfa.harvard.edu" in seen[0] and result["total_rows"] == 1


def test_cone_search_of_another_service_is_not_given_mirrors(tmp_path):
    seen = []

    def fake_open(url, **kwargs):
        seen.append(url)
        raise _http_url_error(404)

    from app.cone_search import ConeSearchError

    with pytest.raises(ConeSearchError, match="404"):
        _cone(tmp_path, "https://ned.ipac.caltech.edu/cgi-bin/NEDobjsearch?x=1", fake_open)
    assert len(seen) == 1


def test_cone_search_a_service_error_inside_a_votable_is_not_retried(tmp_path, no_probe):
    seen = []
    error = (b'<?xml version="1.0"?><VOTABLE version="1.3">'
             b'<INFO name="QUERY_STATUS" value="ERROR">bad radius</INFO></VOTABLE>')

    def fake_open(url, **kwargs):
        seen.append(url)
        return _response(error)

    from app.cone_search import ConeSearchError

    with pytest.raises(ConeSearchError, match="bad radius"):
        _cone(tmp_path, "https://vizier.cds.unistra.fr/viz-bin/conesearch/II/246/out", fake_open)
    assert len(seen) == 1


def test_cone_search_mirror_outside_the_allowlist_is_not_tried(tmp_path, no_probe, monkeypatch):
    monkeypatch.setenv("VISIVO_CONE_SEARCH_ALLOWED_HOSTS", "vizier.cds.unistra.fr")

    def fake_open(url, **kwargs):
        if "vizier.cds" in url:
            raise _http_url_error(503)
        raise ValueError("Host 'vizier.cfa.harvard.edu' is not in VISIVO_CONE_SEARCH_ALLOWED_HOSTS.")

    from app.cone_search import ConeSearchError

    with pytest.raises(ConeSearchError) as info:
        _cone(tmp_path, "https://vizier.cds.unistra.fr/viz-bin/conesearch/II/246/out", fake_open)
    assert "vizier.cfa.harvard.edu: not allowed" in str(info.value)


# ── review findings ──────────────────────────────────────────────────────────

def test_a_bare_404_does_not_reorder_the_hosts():
    def call(host):
        if "cds" in host:
            raise _http_error(404, "no such catalogue")
        return "ok"

    ch.query_with_mirrors("vizier", call)
    assert ch.ordered_hosts("vizier")[0] == "vizier.cds.unistra.fr"
    # the maintenance page does
    ch.query_with_mirrors("vizier", lambda h: (_ for _ in ()).throw(_http_error(404, CDS_PAGE))
                          if "cds" in h else "ok")
    assert ch.ordered_hosts("vizier")[0] == "vizier.cfa.harvard.edu"


def test_pyvo_connection_error_with_code_zero_reads_as_a_failed_connection():
    from pyvo.dal.exceptions import DALServiceError

    exc = DALServiceError("Connection failed", code=0,
                          cause=requests.exceptions.ConnectionError("refused"))
    assert ch.host_failure(exc) == "connection failed"


def test_crossmatch_vizier_reply_that_is_not_a_votable_tries_the_mirror(synthetic_fits_image):
    from app.compute.astrometry import worker_crossmatch

    hosts = []

    def fake_vizier(host, row_limit):
        hosts.append(host)
        client = MagicMock()
        client.query_region.return_value = None if "cds" in host else []
        return client

    with patch("app.compute.astrometry.vizier_client", fake_vizier):
        result = worker_crossmatch(str(synthetic_fits_image), 60.0, "2MASS", 50)
    assert hosts == ["vizier.cds.unistra.fr", "vizier.cfa.harvard.edu"]
    assert result["catalogue_host"] == "vizier.cfa.harvard.edu"


@pytest.mark.parametrize("failure", [TimeoutError("timed out"),
                                     __import__("http.client").client.RemoteDisconnected("closed"),
                                     ConnectionResetError("reset")])
def test_cone_search_host_that_hangs_or_drops_the_connection_falls_back(tmp_path, no_probe, failure):
    def fake_open(url, **kwargs):
        if "vizier.cds" in url:
            raise failure
        return _response(VOTABLE)

    result = _cone(tmp_path, "https://vizier.cds.unistra.fr/viz-bin/conesearch/II/246/out", fake_open)
    assert "cfa.harvard.edu" in result["url"] and result["total_rows"] == 1
