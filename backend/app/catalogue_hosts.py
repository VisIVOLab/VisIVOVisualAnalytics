"""Where the catalogue services are, and what to do when one of them is down.

SIMBAD, VizieR and the Sesame name resolver are run by CDS in Strasbourg and
mirrored elsewhere (VizieR at CfA and others, SIMBAD at Harvard, Sesame through
the CfA VizieR host). When CDS is down, or answers every path with its
"This page is currently unavailable" 404 page (13 Dec 2026), a call that only
knows the main host fails although a mirror would answer. This module is the one
place that knows the hosts, tells an *unavailable* host from a request of ours
that was refused, tries the next host, and says what each one answered.

Used by the cross-match (:func:`app.compute.astrometry.worker_crossmatch`), the
name resolver (``_resolve_target_cached``) and VizieR cone searches
(:func:`app.cone_search.run_cone_search`), so one setting covers all of them.

Configuration is by environment variable, a comma-separated list, first host
first. Nothing here changes astroquery's global ``conf``: ``Vizier`` takes its
server per instance and SIMBAD's is set on the instance, so concurrent requests
cannot see each other's host.

``VISIVO_VIZIER_HOSTS``   VizieR hosts     (default vizier.cds.unistra.fr, vizier.cfa.harvard.edu)
``VISIVO_SIMBAD_HOSTS``   SIMBAD hosts     (default simbad.cds.unistra.fr, simbad.harvard.edu)
``VISIVO_SESAME_URLS``    Sesame base URLs (default the CDS one, then the CfA one)
``VISIVO_CATALOGUE_CONNECT_TIMEOUT``  seconds to wait for a host to answer at all (default 6)
``VISIVO_CATALOGUE_READ_TIMEOUT``     seconds to wait for a reply once connected (default 120)
"""
from __future__ import annotations

import http.client
import logging
import os
import re
import socket
import ssl
import threading
import time
import urllib.error
from dataclasses import dataclass
from typing import Any, Callable, TypeVar

logger = logging.getLogger("visivo.backend")

T = TypeVar("T")

DEFAULT_HOSTS: dict[str, tuple[str, ...]] = {
    "vizier": ("vizier.cds.unistra.fr", "vizier.cfa.harvard.edu"),
    "simbad": ("simbad.cds.unistra.fr", "simbad.harvard.edu"),
    "sesame": ("https://cds.unistra.fr/cgi-bin/nph-sesame/",
               "https://vizier.cfa.harvard.edu/viz-bin/nph-sesame/"),
}
ENV_VARS = {"vizier": "VISIVO_VIZIER_HOSTS", "simbad": "VISIVO_SIMBAD_HOSTS",
            "sesame": "VISIVO_SESAME_URLS"}
SERVICE_LABELS = {"vizier": "VizieR", "simbad": "SIMBAD", "sesame": "Sesame"}

#: How long a host that was unavailable is tried last, so one outage costs one
#: slow attempt, not one per request.
COOLDOWN_SECONDS = 120.0

# Exceptions that mean the external service did not answer, or answered with a
# server error: a down CDS node, a dropped connection, a timeout, an HTTP 5xx or
# 429. A 4xx (our request was refused), a plain OSError (a missing dataset file)
# and a malformed URL are NOT here: those are ours, and "try again later" would
# be false.
_SERVICE_ERRORS = (
    ConnectionError, TimeoutError, socket.timeout, socket.gaierror, ssl.SSLError,
    http.client.HTTPException,
)
# The client libraries between us and the service, matched by package and class
# name so that a library that is not installed costs nothing.
_SERVICE_ERROR_NAMES = {
    "requests": {"ConnectionError", "Timeout", "ChunkedEncodingError", "JSONDecodeError",
                 "ContentDecodingError"},
    "urllib3": {"ProtocolError", "MaxRetryError", "TimeoutError", "NewConnectionError"},
    "httpx": {"TransportError"},
    "pyvo": {"DALServiceError", "DALFormatError"},
    "astroquery": {"TimeoutError", "RemoteServiceError", "TableParseError"},
}
# Of those, the ones that mean no answer at all.
_UNREACHABLE_NAMES = {
    "requests": {"ConnectionError", "Timeout"},
    "urllib3": {"MaxRetryError", "TimeoutError", "NewConnectionError"},
    "httpx": {"ConnectError", "TimeoutException"},
    "astroquery": {"TimeoutError"},
}


def _cause(exc: BaseException) -> BaseException | None:
    """What ``exc`` was explicitly raised from: ``raise ... from``, or the ``cause``
    a pyvo DALServiceError carries (it wraps the requests error that way)."""
    if exc.__cause__ is not None:
        return exc.__cause__
    cause = getattr(exc, "cause", None)
    return cause if isinstance(cause, BaseException) else None


def _chain(exc: BaseException):
    """The exception and what it was explicitly raised from. The implicit context
    is not followed: a bug of ours raised while handling a network error must not
    pass as the service being down."""
    seen: set[int] = set()
    cur: BaseException | None = exc
    while cur is not None and id(cur) not in seen:
        seen.add(id(cur))
        yield cur
        cur = _cause(cur)


def _named(exc: BaseException, table: dict[str, set[str]]) -> bool:
    return any(cls.__name__ in table.get(cls.__module__.split(".")[0], ())
               for cls in type(exc).__mro__)


def _http_status(exc: BaseException) -> int | None:
    """The HTTP status an HTTPError carries (urllib: code, requests: response)."""
    code = getattr(exc, "code", None)
    if code is None:
        code = getattr(getattr(exc, "response", None), "status_code", None)
    # pyvo's DALServiceError carries code=0 for a failed connection: no status.
    return code if isinstance(code, int) and code > 0 else None


def _is_service_error(exc: BaseException) -> bool:
    # pyvo wraps HTTP errors of any status in a DALServiceError: a 4xx is our
    # request being refused, not an outage.
    code = getattr(exc, "code", None)
    if (_named(exc, {"pyvo": {"DALServiceError"}}) and isinstance(code, int)
            and 400 <= code < 500 and code != 429):
        return False
    if isinstance(exc, _SERVICE_ERRORS) or _named(exc, _SERVICE_ERROR_NAMES):
        return True
    if isinstance(exc, urllib.error.HTTPError) or _named(exc, {"requests": {"HTTPError"}, "httpx": {"HTTPStatusError"}}):
        status = _http_status(exc)
        return status is not None and (status >= 500 or status == 429)
    return isinstance(exc, urllib.error.URLError)


# What a service error says when the connection itself failed.
_CONNECTION_TEXT = re.compile(
    r"connection|timed? ?out|refused|unreachable|name or service|resolve|no route",
    re.IGNORECASE)


def _is_unreachable(exc: BaseException) -> bool:
    """No answer at all (refused, DNS, timeout), as against an answer that is an error."""
    if isinstance(exc, (ConnectionError, TimeoutError, socket.timeout, socket.gaierror)):
        return True
    if isinstance(exc, urllib.error.URLError) and not isinstance(exc, urllib.error.HTTPError):
        return True
    if _named(exc, _UNREACHABLE_NAMES):
        return True
    # pyvo raises a DALServiceError of its own for a capabilities or query endpoint
    # it could not reach ("Unable to access the capabilities endpoint ... Connection
    # failed"), sometimes without the requests error that caused it: no HTTP status
    # and the text of a connection failure.
    return (_named(exc, {"pyvo": {"DALServiceError"}})
            and not getattr(exc, "code", None)
            and bool(_CONNECTION_TEXT.search(str(exc))))


def external_service_status(exc: BaseException) -> int | None:
    """The HTTP status for a failure of the external catalogue service, or None
    when ``exc`` is not one (then it is a bug of ours and stays a 500).

    503 when the service did not answer at all, 502 when it answered with an
    error (an HTTP 5xx, a reply that is not the table asked for)."""
    chain = list(_chain(exc))
    if not any(_is_service_error(e) for e in chain):
        return None
    return 503 if any(_is_unreachable(e) for e in chain) else 502

# ── Which hosts, in which order ──────────────────────────────────────────────


def _env_float(name: str, default: float) -> float:
    try:
        value = float(os.environ.get(name, "").strip())
    except ValueError:
        return default
    return value if value > 0 else default


def connect_timeout() -> float:
    return _env_float("VISIVO_CATALOGUE_CONNECT_TIMEOUT", 6.0)


def read_timeout() -> float:
    return _env_float("VISIVO_CATALOGUE_READ_TIMEOUT", 120.0)


def configured_hosts(service: str) -> tuple[str, ...]:
    """The hosts of ``service`` ("vizier", "simbad" or "sesame"): the environment
    variable when set (duplicates dropped, order kept), else the defaults."""
    raw = os.environ.get(ENV_VARS[service], "")
    seen: list[str] = []
    for item in raw.split(","):
        item = item.strip()
        if item and item.lower() not in (s.lower() for s in seen):
            seen.append(item)
    return tuple(seen) or DEFAULT_HOSTS[service]


_failed_at: dict[tuple[str, str], float] = {}
_failed_lock = threading.Lock()


NOT_FOUND = "HTTP 404 (not found)"


def _note_failure(service: str, host: str, reason: str = "") -> None:
    """Remember that ``host`` failed. A bare 404 (no maintenance text) is not
    remembered: it may be one bad path of a user's, not the host being down, and
    must not reorder the hosts for everyone else."""
    if reason == NOT_FOUND:
        return
    with _failed_lock:
        _failed_at[(service, host)] = time.monotonic()


def _note_success(service: str, host: str) -> None:
    with _failed_lock:
        _failed_at.pop((service, host), None)


def ordered_hosts(service: str) -> list[str]:
    """The configured hosts, with those that failed in the last
    :data:`COOLDOWN_SECONDS` moved behind the others (kept, not dropped: they may
    be back, and they are the only ones left when everything failed)."""
    now = time.monotonic()
    hosts = list(configured_hosts(service))
    with _failed_lock:
        cooling = {h for h in hosts if now - _failed_at.get((service, h), -1e9) < COOLDOWN_SECONDS}
    return [h for h in hosts if h not in cooling] + [h for h in hosts if h in cooling]


class UnusableReply(Exception):
    """A host answered 200 with something other than what was asked for (a
    maintenance page, an empty body): that host is down for us."""


# ── What a failure means ─────────────────────────────────────────────────────

#: CDS's own words on its outage page.
_CDS_DOWN_TEXT = re.compile(r"currently unavailable|temporarily unavailable|under maintenance",
                            re.IGNORECASE)
#: pyvo's capabilities failure names the status of each URL it tried.
_PYVO_STATUS = re.compile(r"(?:HTTP Code:\s*|:\s)(\d{3})\b")


def _reply_text(exc: BaseException) -> str:
    """The start of what the service replied, when the exception carries it."""
    for item in _chain(exc):
        response = getattr(item, "response", None)
        text = getattr(response, "text", None)
        if isinstance(text, str):
            return text[:4000]
        if isinstance(item, urllib.error.HTTPError):
            try:
                return item.read(4000).decode("utf-8", "replace")
            except Exception:  # noqa: BLE001 — a body that cannot be read is no text
                return ""
    return ""


def _status_of(exc: BaseException) -> int | None:
    for item in _chain(exc):
        status = _http_status(item)
        if status is not None:
            return status
    for item in _chain(exc):
        if _named(item, {"pyvo": {"DALServiceError"}}):
            match = _PYVO_STATUS.search(str(item))
            if match:
                return int(match.group(1))
    return None


def host_failure(exc: BaseException) -> str | None:
    """Why the host did not serve this request, or None when the request itself
    was at fault (a bad ADQL, a missing file, a bug of ours): then trying another
    host would only repeat the answer.

    A 404 counts as the host being unavailable: CDS answers *every* path with a
    404 maintenance page during an outage, and none of the paths we ask is one
    a working host would not serve."""
    chain = list(_chain(exc))
    status = _status_of(exc)
    if status == 404 or any(_is_service_error(e) or isinstance(e, UnusableReply) for e in chain):
        text = _reply_text(exc)
        if status == 404 and _CDS_DOWN_TEXT.search(text):
            return "its maintenance page (HTTP 404, page unavailable)"
        if status == 404:
            return NOT_FOUND
        if status is not None:
            return f"HTTP {status}"
        if any(isinstance(e, UnusableReply) for e in chain):
            return "an answer that is not what was asked for"
        if any(_is_unreachable(e) for e in chain):
            if any(isinstance(e, (TimeoutError, socket.timeout)) or "timeout" in type(e).__name__.lower()
                   or "timed out" in str(e).lower() for e in chain):
                return "no answer in time"
            return "connection failed"
        return "an answer that is not a table"
    return None


@dataclass(frozen=True)
class HostAttempt:
    host: str
    reason: str  # what it answered, in words

    def __str__(self) -> str:
        return f"{self.host}: {self.reason}"


class CatalogueUnavailable(Exception):
    """Every host of a catalogue service was unavailable; carries what each said."""

    def __init__(self, service: str, attempts: list[HostAttempt]):
        self.service = service
        self.attempts = list(attempts)
        label = SERVICE_LABELS.get(service, service)
        tried = "; ".join(str(a) for a in attempts) or "no host is configured"
        super().__init__(
            f"{label} is not available right now. Hosts tried: {tried}. "
            f"Try again later, or set {ENV_VARS.get(service, 'the host list')} "
            f"to a mirror that answers from this site.")


# ── Trying the hosts ─────────────────────────────────────────────────────────


def query_with_mirrors(service: str, call: Callable[[str], T]) -> tuple[T, str]:
    """``call(host)`` on each host of ``service`` until one serves it; returns
    ``(result, host)``. An exception that says the host is unavailable
    (:func:`host_failure`) moves on to the next host; any other propagates at
    once. When none serves it, :class:`CatalogueUnavailable` names each host and
    what it answered."""
    attempts: list[HostAttempt] = []
    last: BaseException | None = None
    for host in ordered_hosts(service):
        try:
            result = call(host)
        except Exception as exc:  # noqa: BLE001 — sorted into "this host" or "ours" below
            reason = host_failure(exc)
            if reason is None:
                raise
            logger.warning("[%s] %s unavailable: %s", service, host, reason)
            _note_failure(service, host, reason)
            attempts.append(HostAttempt(host, reason))
            last = exc
            continue
        _note_success(service, host)
        if attempts:
            logger.info("[%s] answered by %s after %s", service, host,
                        ", ".join(str(a) for a in attempts))
        return result, host
    raise CatalogueUnavailable(service, attempts) from last


# ── The clients, one host at a time ──────────────────────────────────────────


def _timeout_session(session: Any, connect: float, read: float) -> None:
    """Give every request of a requests session a connect and a read timeout
    (pyvo sends its capabilities and TAP requests with none, so a host that never
    answers would block for as long as the operating system allows)."""
    from requests.adapters import HTTPAdapter  # noqa: PLC0415

    class _Adapter(HTTPAdapter):
        def send(self, request, **kwargs):  # noqa: ANN001
            if kwargs.get("timeout") is None:
                kwargs["timeout"] = (connect, read)
            return super().send(request, **kwargs)

    adapter = _Adapter()
    session.mount("https://", adapter)
    session.mount("http://", adapter)


def vizier_client(host: str, row_limit: int) -> Any:
    """A ``Vizier`` bound to ``host`` through its own constructor, so the global
    astroquery configuration is never touched."""
    from astroquery.vizier import Vizier  # noqa: PLC0415

    return Vizier(columns=["*"], row_limit=row_limit, vizier_server=host,
                  timeout=(connect_timeout(), read_timeout()))


def simbad_client(host: str, row_limit: int) -> Any:
    """A ``Simbad`` bound to ``host``. astroquery's ``server`` setter accepts only
    its own two mirrors; the instance attribute it stores is set directly so a
    site's own mirror works too. Still per instance: no global state."""
    from astroquery.simbad import Simbad  # noqa: PLC0415

    simbad = Simbad()
    simbad._server = host  # noqa: SLF001 — see above
    _timeout_session(simbad._session, connect_timeout(), read_timeout())  # noqa: SLF001
    simbad.ROW_LIMIT = row_limit
    return simbad


_SESAME_POSITION = re.compile(r"^%J\s+([-+0-9.eE]+)\s+([-+0-9.eE]+)", re.MULTILINE)


class NameNotFound(ValueError):
    """The name resolver answered, and does not know the name."""


def sesame_resolve(name: str) -> tuple[float, float, str]:
    """``(ra_deg, dec_deg, base_url)`` of an object name, from the first Sesame
    host that answers (SIMBAD, then NED, then VizieR on each). A name no host
    knows is :class:`NameNotFound`; every host down is :class:`CatalogueUnavailable`.

    Sesame is queried here rather than through ``SkyCoord.from_name`` because that
    keeps its host list and timeout in astropy's global state, and its 10-second
    wait applies to every host of an outage in turn."""
    import urllib.parse  # noqa: PLC0415

    import requests  # noqa: PLC0415

    quoted = urllib.parse.quote(name)

    def ask(base: str) -> tuple[float, float]:
        url = f"{base.rstrip('/')}/SNV?{quoted}"
        response = requests.get(url, timeout=(connect_timeout(), min(read_timeout(), 30.0)),
                                headers={"User-Agent": "VisIVO-Backend/1.0 (name resolver)"})
        response.raise_for_status()
        match = _SESAME_POSITION.search(response.text)
        if match is None:
            if not response.text.strip() or "<html" in response.text[:500].lower():
                raise UnusableReply("a web page, not a Sesame reply")
            raise NameNotFound(f"Unable to find coordinates for name '{name}'.")
        return float(match.group(1)), float(match.group(2))

    (ra, dec), base = query_with_mirrors("sesame", ask)
    return ra, dec, base
