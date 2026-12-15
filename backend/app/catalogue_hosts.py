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
``VISIVO_CATALOGUE_READ_TIMEOUT``     seconds to wait for a reply once connected (default 120;
                                      60 at most on the hosts after the first)
``VISIVO_CATALOGUE_DEADLINE``         seconds after which no further host is started (default 150)
"""
from __future__ import annotations

import contextvars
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


#: 4xx statuses that mean "this host is refusing us" (rate limit, a WAF ban,
#: a login wall), not "this request is wrong": another host may answer.
_REFUSING_STATUSES = (401, 403, 429)


def _is_service_error(exc: BaseException) -> bool:
    # pyvo wraps HTTP errors of any status in a DALServiceError: a 4xx is our
    # request being refused, not an outage.
    code = getattr(exc, "code", None)
    if (_named(exc, {"pyvo": {"DALServiceError"}}) and isinstance(code, int)
            and 400 <= code < 500 and code not in _REFUSING_STATUSES):
        return False
    if isinstance(exc, _SERVICE_ERRORS) or _named(exc, _SERVICE_ERROR_NAMES):
        return True
    if isinstance(exc, urllib.error.HTTPError) or _named(exc, {"requests": {"HTTPError"}, "httpx": {"HTTPStatusError"}}):
        status = _http_status(exc)
        return status is not None and (status >= 500 or status in _REFUSING_STATUSES)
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


def total_deadline() -> float:
    return _env_float("VISIVO_CATALOGUE_DEADLINE", 150.0)


#: Read timeout on every host after the first: the first one gets the patience a
#: large cone needs, the fallbacks must not double the wait.
FALLBACK_READ_SECONDS = 60.0

# (deadline on the monotonic clock, is this the first host) of the attempt that is
# running in this thread / task. Set by :func:`query_with_mirrors`.
_attempt: contextvars.ContextVar[tuple[float, bool] | None] = contextvars.ContextVar(
    "catalogue_attempt", default=None)


def attempt_timeouts() -> tuple[float, float]:
    """``(connect, read)`` seconds for the host being tried: the configured ones,
    cut to what is left of the overall deadline, and the read cut again on every
    host after the first."""
    connect, read = connect_timeout(), read_timeout()
    state = _attempt.get()
    if state is not None:
        deadline, first = state
        left = max(1.0, deadline - time.monotonic())
        if not first:
            read = min(read, FALLBACK_READ_SECONDS)
        connect, read = min(connect, left), min(read, left)
    return connect, read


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

#: Reasons that say the host itself is down or refusing, so it is tried last for a
#: while. Everything else (a bare 404, a read that took too long on a huge cone,
#: a reply that is not a table) may be about this request, not the host, and must
#: not reorder the hosts for every other user.
_DEMOTING_REASONS = ("its maintenance page", "HTTP 5", "HTTP 429", "HTTP 403", "HTTP 401",
                     "no connection in time", "connection failed", "a web page")


def demotes(reason: str) -> bool:
    return reason.startswith(_DEMOTING_REASONS)


def _note_failure(service: str, host: str, reason: str = "") -> None:
    """Remember that ``host`` failed, when the reason says the host is at fault."""
    if not demotes(reason):
        return
    with _failed_lock:
        _failed_at[(service, host)] = time.monotonic()


def _note_success(service: str, host: str) -> None:
    with _failed_lock:
        _failed_at.pop((service, host), None)


def ordered_hosts(service: str, prefer: str | None = None) -> list[str]:
    """The configured hosts, with those that failed in the last
    :data:`COOLDOWN_SECONDS` moved behind the others (kept, not dropped: they may
    be back, and they are the only ones left when everything failed). ``prefer``
    (the host a cone-search URL named) goes first, unless it is cooling."""
    now = time.monotonic()
    hosts = list(configured_hosts(service))
    with _failed_lock:
        cooling = {h for h in hosts if now - _failed_at.get((service, h), -1e9) < COOLDOWN_SECONDS}
    ordered = [h for h in hosts if h not in cooling] + [h for h in hosts if h in cooling]
    if prefer and prefer.lower() in (h.lower() for h in hosts) and prefer not in cooling:
        ordered.sort(key=lambda h: h.lower() != prefer.lower())  # stable: others keep order
    return ordered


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


def _is_connect_timeout(exc: BaseException) -> bool:
    """A timeout while connecting (the host is not there), as against one while
    reading (the host is there and slow, as on a huge cone)."""
    if any(cls.__name__ == "ConnectTimeout" for cls in type(exc).__mro__):
        return True
    reason = getattr(exc, "reason", None)  # urllib wraps a connect failure in URLError
    return (isinstance(exc, urllib.error.URLError) and not isinstance(exc, urllib.error.HTTPError)
            and isinstance(reason, (TimeoutError, socket.timeout)))


def host_failure(exc: BaseException) -> str | None:
    """Why the host did not serve this request, or None when the request itself
    was at fault (a bad ADQL, a missing file, a bug of ours): then trying another
    host would only repeat the answer.

    A 404 counts as the host being unavailable, so the next host is tried: CDS
    answers *every* path with a 404 maintenance page during an outage. Without the
    maintenance text it is reported as :data:`NOT_FOUND`, which does not demote the
    host, and when every host says it the message says "not found"."""
    chain = list(_chain(exc))
    status = _status_of(exc)
    if status == 404 or any(_is_service_error(e) or isinstance(e, UnusableReply) for e in chain):
        for e in chain:
            if isinstance(e, UnusableReply):
                return str(e)  # it says in words what was wrong
        text = _reply_text(exc)
        if status == 404 and _CDS_DOWN_TEXT.search(text):
            return "its maintenance page (HTTP 404, page unavailable)"
        if status == 404:
            return NOT_FOUND
        if status is not None:
            return f"HTTP {status}"
        if any(_is_unreachable(e) for e in chain):
            if any(_is_connect_timeout(e) for e in chain):
                return "no connection in time"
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
        self.all_not_found = bool(attempts) and all(a.reason == NOT_FOUND for a in attempts)
        if self.all_not_found:
            # Not an outage: every host answered, and none has what was asked for.
            super().__init__(
                f"{label} answered 404 (not found) on every host tried: {tried}. "
                f"Check the catalogue or the URL; if the service is in maintenance, "
                f"try again later.")
            return
        super().__init__(
            f"{label} is not available right now. Hosts tried: {tried}. "
            f"Try again later, or set {ENV_VARS.get(service, 'the host list')} "
            f"to a mirror that answers from this site.")


# ── Trying the hosts ─────────────────────────────────────────────────────────


def query_with_mirrors(service: str, call: Callable[[str], T],
                       prefer: str | None = None) -> tuple[T, str]:
    """``call(host)`` on each host of ``service`` until one serves it; returns
    ``(result, host)``. An exception that says the host is unavailable
    (:func:`host_failure`) moves on to the next host; any other propagates at
    once. When none serves it, :class:`CatalogueUnavailable` names each host and
    what it answered.

    No host is started after ``VISIVO_CATALOGUE_DEADLINE`` seconds, and the hosts
    after the first get a shorter read timeout (:func:`attempt_timeouts`), so a
    request cannot hold a worker for the sum of every host's patience."""
    attempts: list[HostAttempt] = []
    last: BaseException | None = None
    deadline = time.monotonic() + total_deadline()
    for index, host in enumerate(ordered_hosts(service, prefer)):
        if index and time.monotonic() >= deadline:
            attempts.append(HostAttempt(host, "not tried: out of time"))
            continue
        token = _attempt.set((deadline, index == 0))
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
        finally:
            _attempt.reset(token)
        _note_success(service, host)
        if attempts:
            logger.info("[%s] answered by %s after %s", service, host,
                        ", ".join(str(a) for a in attempts))
        return result, host
    raise CatalogueUnavailable(service, attempts) from last


def connect_probe(host: str, port: int, timeout: float) -> None:
    """Raise :class:`UnusableReply` unless ``host`` accepts a connection within
    ``timeout`` seconds, DNS included (a name with several addresses would
    otherwise cost the timeout once per address)."""
    outcome: list[BaseException | None] = []

    def attempt() -> None:
        try:
            socket.create_connection((host, port), timeout=timeout).close()
            outcome.append(None)
        except OSError as exc:
            outcome.append(exc)

    worker = threading.Thread(target=attempt, daemon=True, name="catalogue-probe")
    worker.start()
    worker.join(timeout + 1.0)
    if not outcome:
        raise UnusableReply("no connection in time")
    error = outcome[0]
    if error is None:
        return
    if isinstance(error, (TimeoutError, socket.timeout)):
        raise UnusableReply("no connection in time") from error
    raise UnusableReply(f"connection failed ({getattr(error, 'strerror', None) or error})") from error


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
                  timeout=attempt_timeouts())


def simbad_client(host: str, row_limit: int) -> Any:
    """A ``Simbad`` bound to ``host``. astroquery's ``server`` setter accepts only
    its own two mirrors; the instance attribute it stores is set directly so a
    site's own mirror works too. Still per instance: no global state."""
    from astroquery.simbad import Simbad  # noqa: PLC0415

    simbad = Simbad()
    simbad._server = host  # noqa: SLF001 — see above
    _timeout_session(simbad._session, *attempt_timeouts())  # noqa: SLF001
    simbad.ROW_LIMIT = row_limit
    return simbad


#: Read timeout for the SIMBAD field list, a small metadata request: a host that
#: does not answer it in this time is hanging, not slow on a large cone.
FIELD_LIST_READ_SECONDS = 15.0


def simbad_add_fields(simbad: Any, fields: tuple[str, ...]) -> None:
    """Ask ``simbad`` for the output ``fields`` it offers (astroquery fetches the
    list of fields from the host first, so this is a network request).

    A field this astroquery does not know is skipped, as the versions differ in
    what they output by default. A failure of the HOST is not: it propagates, so
    that :func:`query_with_mirrors` moves on to the next host instead of every
    field waiting out its own timeout on a host that hangs (issue #922). The wait
    is capped at :data:`FIELD_LIST_READ_SECONDS`, and a host that gives no answer
    in that time is reported with a reason that puts it behind the others."""
    connect, read = attempt_timeouts()
    _timeout_session(simbad._session, connect, min(read, FIELD_LIST_READ_SECONDS))  # noqa: SLF001
    try:
        for field in fields:
            try:
                simbad.add_votable_fields(field)
            except Exception as exc:  # noqa: BLE001 — sorted into "this host" or "this field"
                reason = host_failure(exc)
                if reason is None:
                    continue
                if reason.startswith("no answer in time"):
                    raise UnusableReply("connection failed (no answer to its field list)") from exc
                raise
    finally:
        _timeout_session(simbad._session, connect, read)  # noqa: SLF001


def simbad_release(simbad: Any) -> None:
    """Let go of what a SIMBAD client keeps. astroquery caches every TAP query in a
    module-level ``lru_cache(256)`` keyed on the client's TAP object; a client per
    request never hits it and the cache would hold up to 256 services with their
    sessions and results."""
    try:
        from astroquery.simbad.core import _cached_query_tap  # noqa: PLC0415

        _cached_query_tap.cache_clear()
    except Exception:  # noqa: BLE001 — a private name that moved is no reason to fail
        pass
    try:
        simbad._session.close()  # noqa: SLF001
    except Exception:  # noqa: BLE001
        pass


_SESAME_POSITION = re.compile(r"^%J\s+([-+0-9.eE]+)\s+([-+0-9.eE]+)", re.MULTILINE)


_SESAME_NOT_FOUND = re.compile(r"nothing found|no known catalog could resolve", re.IGNORECASE)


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
        connect, read = attempt_timeouts()
        response = requests.get(url, timeout=(connect, min(read, 30.0)),
                                headers={"User-Agent": "VisIVO-Backend/1.0 (name resolver)"})
        response.raise_for_status()
        match = _SESAME_POSITION.search(response.text)
        if match is None:
            text = response.text
            if not text.strip() or "<html" in text[:500].lower():
                raise UnusableReply("a web page, not a Sesame reply")
            if _SESAME_NOT_FOUND.search(text):
                raise NameNotFound(f"Unable to find coordinates for name '{name}'.")
            # Neither a position nor Sesame's own "nothing found": its back end
            # reporting trouble. Try the next host; say nothing is known only
            # when a host said so.
            raise UnusableReply("an answer that is not a Sesame reply")
        return float(match.group(1)), float(match.group(2))

    (ra, dec), base = query_with_mirrors("sesame", ask)
    return ra, dec, base
