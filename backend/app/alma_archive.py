"""The ALMA Science Archive as one more VO source: search, list, fetch next to the backend.

ALMA publishes its images and cubes (the ARI-L reprocessed ones too) through the
standard VO services, so nothing here is ALMA-specific plumbing; it is the same
mechanism the VLKB and the node's own SODA use, with ALMA's addresses and file
names:

* **search** is an ObsCore TAP query (``<base>/tap/sync``), run by
  :func:`app.vlkb_tap.run_query` like every other TAP query of the backend; this
  module only writes the ADQL (:func:`build_query`) and groups the rows;
* **products** are what the DataLink document an ObsCore row points at lists
  (:func:`list_products`, read with :func:`app.soda_datalink.read_links`): one
  file per row with its size, and a SODA descriptor for the files the archive
  can cut. An ARI-L member lists its ``.fits.tgz`` files directly; any other
  member lists a tar, whose own DataLink lists the individual FITS files;
* **fetch** (:func:`fetch_product`) is done by the backend, next to the data
  it will be read with, and never through the desktop: a SODA cutout when one
  is asked for and offered, the whole file otherwise. A ``.fits.tgz`` is
  unpacked while it streams, so the archive file is never written; a ``.fits.gz``
  is kept as it is, which the dataset open decompresses into its own cache.

The files go into a hidden cache of the workspace (``.archive/<key>/<name>``,
the way compressed FITS go into ``.decompressed``), bounded in size and never
evicting a file an open dataset reads. The desktop opens the path it gets back
with the ordinary dataset open, so every viewer and tool sees the product,
locally and on a remote backend alike.

Every URL that is fetched is checked with the SSRF guard, redirects included
(``VISIVO_ALMA_ALLOWED_HOSTS`` lists the hosts a deployment trusts; without it
private and loopback addresses are refused).
"""
from __future__ import annotations

import hashlib
import io
import logging
import math
import os
import re
import shutil
import tarfile
import threading
import time
import uuid
from contextlib import contextmanager
import urllib.error
import urllib.parse
import warnings
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Callable

from .safe_fetch import describe_if_not_fits, first_message, safe_urlopen
from .soda_datalink import Link, ServiceDef, read_links
from .vlkb_tap import VlkbQueryError, run_query

logger = logging.getLogger("visivo.alma")

DEFAULT_ALMA_URL = "https://almascience.eso.org"
ALLOWLIST_ENV = "VISIVO_ALMA_ALLOWED_HOSTS"
_USER_AGENT = "VisIVO-Backend/1.0 (ALMA archive)"
_LIGHT_SPEED = 299_792_458.0
_CHUNK = 8 * 1024 * 1024

#: ObsCore columns the search asks for; the rest of the 70 are not shown.
_COLUMNS = (
    "obs_publisher_did", "obs_id", "dataproduct_type", "collections", "target_name",
    "s_ra", "s_dec", "s_fov", "em_min", "em_max", "frequency", "band_list",
    "s_resolution", "access_url", "access_format", "access_estsize", "proposal_id",
    "member_ous_uid", "data_rights", "obs_release_date", "velocity_resolution",
)

#: Upper bounds a request is clamped to.
MAX_ROWS = 5000
MAX_RADIUS_DEG = 2.0


class AlmaError(ValueError):
    """Something the user can act on; the message says what."""


class AlmaTooLarge(AlmaError):
    """A product is over the size a request's limit (or a preview) allows."""


def alma_url(explicit: str = "") -> str:
    """The archive's root: the request's, ``VISIVO_ALMA_URL``, else ALMA's own."""
    url = ((explicit or "").strip() or os.environ.get("VISIVO_ALMA_URL", "").strip()
           or DEFAULT_ALMA_URL)
    return urllib.parse.urljoin(url + "/", ".").rstrip("/")


# ── search ───────────────────────────────────────────────────────────────────


def _literal(text: str) -> str:
    """An ADQL string literal: quotes doubled, nothing else interpreted."""
    return "'" + str(text).replace("'", "''") + "'"


def _finite(name: str, value: Any) -> float:
    try:
        number = float(value)
    except (TypeError, ValueError):
        raise AlmaError(f"{name} must be a number.") from None
    if not math.isfinite(number):
        raise AlmaError(f"{name} must be a finite number.")
    return number


def _band_clause(band: str) -> str:
    """``band_list`` holds the receiver bands of the observation as text
    ("3", "3 6"); a whole-word match, because "1" must not find band 10."""
    code = str(band or "").strip().lower().removeprefix("band").strip()
    if not code:
        return ""
    if not code.isdigit() or not 1 <= int(code) <= 10:
        raise AlmaError("The band is a receiver band from 1 to 10.")
    return (f"(band_list = '{code}' OR band_list LIKE '{code} %' OR "
            f"band_list LIKE '% {code}' OR band_list LIKE '% {code} %')")


def build_query(*, ra: float | None = None, dec: float | None = None,
                radius_deg: float = 0.01, target: str = "", band: str = "",
                freq_min_ghz: float | None = None, freq_max_ghz: float | None = None,
                kinds: tuple[str, ...] = ("image", "cube"), ari_l: bool = False,
                public_only: bool = False, max_rows: int = 500) -> str:
    """The ObsCore query for one search.

    A position is a cone intersected with the footprint (``s_region``), so a
    source inside a mosaic is found, not only a pointing centred on it; a
    ``target`` name is matched against ALMA's ``target_name`` instead, where
    the position of that name is not known. A frequency range keeps the rows
    whose spectral coverage overlaps it.
    """
    wanted = tuple(k for k in kinds if k in ("image", "cube"))
    if not wanted:
        raise AlmaError("Ask for images, cubes or both.")
    where = ["dataproduct_type IN (" + ", ".join(_literal(k) for k in wanted) + ")"]

    if ra is not None and dec is not None:
        centre_ra, centre_dec = _finite("RA", ra), _finite("Dec", dec)
        if not -90.0 <= centre_dec <= 90.0:
            raise AlmaError("Dec must be between -90 and +90 degrees.")
        radius = _finite("The radius", radius_deg)
        if not 0.0 < radius <= MAX_RADIUS_DEG:
            raise AlmaError(f"The radius must be above 0 and at most {MAX_RADIUS_DEG} degrees.")
        where.append(f"INTERSECTS(CIRCLE('ICRS', {centre_ra % 360.0:.8f}, {centre_dec:.8f}, "
                     f"{radius:.8f}), s_region) = 1")
    elif target.strip():
        # A space or an underscore are one character in ALMA's names ("NGC 3351"
        # is stored as NGC_3351), which is what the LIKE wildcard `_` is.
        name = re.sub(r"[%\s]+", "_", target.strip())
        where.append(f"UPPER(target_name) LIKE UPPER({_literal('%' + name + '%')})")

    band_sql = _band_clause(band)
    if band_sql:
        where.append(band_sql)

    if freq_min_ghz is not None or freq_max_ghz is not None:
        low = _finite("The lowest frequency", freq_min_ghz) if freq_min_ghz is not None else None
        high = _finite("The highest frequency", freq_max_ghz) if freq_max_ghz is not None else None
        if (low is not None and low <= 0) or (high is not None and high <= 0):
            raise AlmaError("Frequencies are positive, in GHz.")
        if low is not None and high is not None and low > high:
            low, high = high, low
        # em_min and em_max are wavelengths in metres: a high frequency is a
        # short wavelength.
        if high is not None:
            where.append(f"em_max >= {_LIGHT_SPEED / (high * 1e9):.10g}")
        if low is not None:
            where.append(f"em_min <= {_LIGHT_SPEED / (low * 1e9):.10g}")

    if ari_l:
        where.append("collections = 'ari_l'")
    if public_only:
        where.append("data_rights = 'Public'")

    limit = max(1, min(int(max_rows), MAX_ROWS))
    return (f"SELECT TOP {limit} " + ", ".join(_COLUMNS) + " FROM ivoa.obscore WHERE "
            + " AND ".join(where) + " ORDER BY obs_release_date DESC, obs_id")


def _number(value: str) -> float | None:
    try:
        number = float(value)
    except (TypeError, ValueError):
        return None
    return number if math.isfinite(number) else None


def _ghz(wavelength_m: float | None) -> float | None:
    return _LIGHT_SPEED / wavelength_m / 1e9 if wavelength_m and wavelength_m > 0 else None


def group_observations(columns: list[str], rows: list[list[str]]) -> list[dict[str, Any]]:
    """One entry per DataLink document, not per ObsCore row.

    ALMA has a row for every spectral window of every source, all of them
    pointing at the DataLink of their member observation: the list a person
    wants is the observations, with the spectral windows folded into a
    frequency range and the kinds they hold. Order is the query's.
    """
    index = {name: i for i, name in enumerate(columns)}

    def cell(row: list[str], name: str) -> str:
        i = index.get(name)
        return row[i].strip() if i is not None and i < len(row) else ""

    groups: dict[str, dict[str, Any]] = {}
    for row in rows:
        link = cell(row, "access_url")
        datalink = link if link and "datalink" in cell(row, "access_format").lower() else ""
        key = datalink or cell(row, "obs_id")
        em_min, em_max = _number(cell(row, "em_min")), _number(cell(row, "em_max"))
        low, high = _ghz(em_max), _ghz(em_min)
        resolution = _number(cell(row, "s_resolution"))
        estimated = _number(cell(row, "access_estsize"))
        kind = cell(row, "dataproduct_type")
        entry = groups.get(key)
        if entry is None:
            entry = groups[key] = {
                "id": cell(row, "obs_publisher_did"),
                "member": cell(row, "member_ous_uid") or cell(row, "obs_id").split(".")[0],
                "target": cell(row, "target_name"),
                "project": cell(row, "proposal_id"),
                "collection": cell(row, "collections"),
                "ari_l": cell(row, "collections") == "ari_l",
                "bands": [], "kinds": [], "ra": _number(cell(row, "s_ra")),
                "dec": _number(cell(row, "s_dec")), "fov_deg": _number(cell(row, "s_fov")),
                "freq_min_ghz": None, "freq_max_ghz": None, "resolution_arcsec": None,
                "windows": 0, "released": cell(row, "obs_release_date")[:10],
                "public": cell(row, "data_rights").lower() == "public",
                "datalink_url": datalink, "estimated_bytes": 0,
            }
        entry["windows"] += 1
        for band in cell(row, "band_list").split():
            if band not in entry["bands"]:
                entry["bands"].append(band)
        if kind and kind not in entry["kinds"]:
            entry["kinds"].append(kind)
        if low is not None:
            entry["freq_min_ghz"] = low if entry["freq_min_ghz"] is None else min(entry["freq_min_ghz"], low)
        if high is not None:
            entry["freq_max_ghz"] = high if entry["freq_max_ghz"] is None else max(entry["freq_max_ghz"], high)
        if resolution is not None:
            entry["resolution_arcsec"] = (resolution if entry["resolution_arcsec"] is None
                                          else min(entry["resolution_arcsec"], resolution))
        if estimated:
            entry["estimated_bytes"] += int(estimated * 1024)   # ObsCore: kilobytes
    return list(groups.values())


def search(base: str, **criteria: Any) -> dict[str, Any]:
    """Run one search; the observations, the ADQL that was sent, and the CSV saved.

    ``criteria`` are :func:`build_query`'s, plus ``output_path``: where the
    whole result is written as CSV, which makes a search a catalogue the
    viewers can open, as the VLKB's queries are.
    """
    output_path = str(criteria.pop("output_path"))
    adql = build_query(**criteria)
    max_rows = max(1, min(int(criteria.get("max_rows", 500)), MAX_ROWS))
    try:
        result = run_query(alma_url(base), adql, output_path, max_rows=max_rows,
                           preview_rows=max_rows, allowlist_env=ALLOWLIST_ENV,
                           user_agent=_USER_AGENT, service="ALMA archive")
    except VlkbQueryError as exc:
        raise AlmaError(str(exc)) from exc
    observations = group_observations(result["columns"], result["rows"])
    return {
        "url": result["url"], "query": adql, "observations": observations,
        "total_rows": result["total_rows"], "hit_row_limit": result["hit_row_limit"],
        "output_path": result["output_path"],
    }


# ── products ─────────────────────────────────────────────────────────────────

_FITS_SUFFIXES = (".fits", ".fit", ".fits.gz", ".fits.tgz", ".fit.gz")
_ROLES = (("pbcor", "primary-beam corrected"), (".pb.", "primary beam"), (".mask.", "mask"),
          (".alpha.error", "spectral index error"), (".alpha.", "spectral index"),
          (".residual", "residual"), (".psf", "beam (psf)"), (".model", "model"),
          (".image", "image"))


def _container(name: str) -> str:
    """``fits``, ``fits.gz`` or ``fits.tgz`` for a FITS file name; empty for anything else."""
    lowered = name.lower()
    for suffix in _FITS_SUFFIXES:
        if lowered.endswith(suffix):
            return "fits" + suffix.split("fit", 1)[1].removeprefix("s")
    return ""


def classify_product(name: str) -> dict[str, Any]:
    """What an ALMA product file is, from its name.

    ALMA names say it (``....spw0_86468MHz.12m.cube.I.pbcor.fits.tgz``): a
    ``cube`` is spectral, ``mfs``/``cont`` a continuum image, ``pbcor`` the
    primary-beam corrected one, ``pb`` the beam and ``mask`` the mask. Only
    FITS files an image or cube viewer can open are products here.
    """
    lowered = name.lower()
    container = _container(lowered)
    if not container:
        return {"openable": False}
    if ".cube." in lowered or ".cube_" in lowered or lowered.endswith(".cube.fits"):
        kind = "cube"
    else:
        kind = "image"
    role = ""
    for needle, label in _ROLES:
        if needle in lowered:
            role = label
            break
    # "spw0_1_2_3_93399MHz": the windows, then the centre frequency; the last
    # number before MHz is the frequency, not another window.
    field = re.search(r"^member\.uid___[^.]+\.(?:ari_l\.)?([^.]+)\.", lowered)
    both = re.search(r"spw(\d+(?:_\d+)*?)_(\d+(?:\.\d+)?)mhz", lowered)
    only = re.search(r"spw(\d+)", lowered)
    return {
        "openable": True, "container": container, "kind": kind, "role": role,
        "field": field.group(1) if field else "",
        "spw": both.group(1).replace("_", ",") if both else (only.group(1) if only else ""),
        "frequency_ghz": float(both.group(2)) / 1000.0 if both else None,
    }


def _filename(url: str) -> str:
    return urllib.parse.unquote(Path(urllib.parse.urlparse(url).path).name)


def _read_document(url: str, timeout: float) -> tuple[list[Link], dict[str, ServiceDef]]:
    try:
        with safe_urlopen(url, allowlist_env=ALLOWLIST_ENV, timeout=timeout,
                          headers={"User-Agent": _USER_AGENT}) as response:
            payload = response.read(32 * 1024 * 1024)
        return read_links(payload)
    except urllib.error.HTTPError as exc:
        raise AlmaError(f"The archive answered {exc.code} {exc.reason} for its product list.") from exc
    except urllib.error.URLError as exc:
        raise AlmaError(f"The archive could not be reached: {exc.reason}") from exc
    except ValueError as exc:
        raise AlmaError(str(exc)) from exc


_CALIBRATOR = re.compile(r"_(bp|ph|fl|am|pol|chk|check|flux|phase|bandpass)$")


def _sort_key(product: dict[str, Any]) -> tuple:
    """The science target's corrected images first, calibrators last."""
    field = product["field"].lower()
    calibrator = 1 if _CALIBRATOR.search(field) else 0
    corrected = 0 if product["role"].startswith("primary-beam corrected") else 1
    plain = 0 if product["role"] in ("", "image") else 1
    return (calibrator, field, corrected, plain, product["frequency_ghz"] or 0.0, product["name"])


def list_products(datalink_url: str, timeout: float = 60.0, follow: int = 3) -> dict[str, Any]:
    """The image and cube files of one observation, with size and cutout service.

    The member's DataLink is read; a link to another DataLink with the
    ``#this`` meaning (ALMA's tar of the observed products) is read too, at most
    ``follow`` of them. Files that are not FITS (README, tars, weblogs) are
    counted in ``other`` and not listed.
    """
    if not (datalink_url or "").strip():
        raise AlmaError("This observation has no DataLink to list products from.")
    products: dict[str, dict[str, Any]] = {}
    other = 0
    pending = [datalink_url.strip()]
    seen: set[str] = set()
    while pending:
        url = pending.pop(0)
        if url in seen:
            continue
        seen.add(url)
        links, services = _read_document(url, timeout)
        soda: dict[str, str] = {}
        for link in links:
            definition = services.get(link.service_def)
            if link.semantics == "#cutout" and definition is not None and definition.is_soda_sync():
                soda[link.service_def.removeprefix("SODA.")] = definition.access_url
        for link in links:
            if link.error_message:
                continue
            definition = services.get(link.service_def) if link.service_def else None
            if definition is not None and definition.is_datalink():
                if link.semantics == "#this" and definition.access_url and len(seen) + len(pending) < follow:
                    pending.append(definition.access_url)
                continue
            if not link.access_url or link.semantics in ("#cutout",):
                continue
            name = _filename(link.access_url)
            info = classify_product(name)
            if not info["openable"] or link.semantics not in ("#this", ""):
                other += 1
                continue
            products.setdefault(link.access_url, {
                "name": name, "url": link.access_url, "kind": info["kind"], "field": info["field"],
                "role": info["role"], "container": info["container"], "spw": info["spw"],
                "frequency_ghz": info["frequency_ghz"], "size_bytes": link.content_length,
                "soda_url": soda.get(name, ""), "content_type": link.content_type,
            })
    listed = sorted(products.values(), key=_sort_key)
    return {"datalink_url": datalink_url, "products": listed, "other": other}


# ── the cache ────────────────────────────────────────────────────────────────

#: Resolved by the router from the workspace; a test sets it to a temporary directory.
cache_dir_provider: Callable[[], Path] | None = None
#: Files an open dataset reads: never evicted.
in_use_provider: Callable[[], set[str]] | None = None
_DEFAULT_CACHE_BYTES = 40 * 1024**3
_RECENT_SECONDS = 600


def cache_dir() -> Path:
    explicit = os.environ.get("VISIVO_ARCHIVE_CACHE_DIR", "").strip()
    if explicit:
        return Path(explicit).expanduser()
    if cache_dir_provider is not None:
        return Path(cache_dir_provider())
    exports = os.environ.get("VISIVO_EXPORTS_DIR", str(Path.home() / ".visivo" / "exports"))
    return Path(exports) / ".archive"


def cache_max_bytes() -> int:
    """``VISIVO_ARCHIVE_CACHE_MAX_BYTES``; 0 means no limit."""
    raw = os.environ.get("VISIVO_ARCHIVE_CACHE_MAX_BYTES", "").strip()
    try:
        return max(0, int(raw)) if raw else _DEFAULT_CACHE_BYTES
    except ValueError:
        return _DEFAULT_CACHE_BYTES


def _entry_bytes(directory: Path) -> int:
    total = 0
    for item in directory.rglob("*"):
        try:
            if item.is_file():
                total += item.stat().st_size
        except OSError:
            continue
    return total


def evict(keep: Path | None = None) -> int:
    """Remove the oldest cached products until the cache fits its limit.

    Never the entry ``keep`` names, one an open dataset reads, or one used in
    the last ten minutes (the gap between a fetch and the session registering
    its dataset). Returns the bytes freed.
    """
    limit = cache_max_bytes()
    root = cache_dir()
    if not limit or not root.is_dir():
        return 0
    held = set()
    if in_use_provider is not None:
        try:
            held = {str(Path(p).resolve()) for p in in_use_provider()}
        except Exception:  # noqa: BLE001 — bookkeeping must not break a fetch
            held = set()
    entries = []
    for directory in root.iterdir():
        if directory.is_dir() and not directory.name.startswith("."):
            try:
                entries.append((directory.stat().st_mtime, _entry_bytes(directory), directory))
            except OSError:
                continue
    total = sum(size for _, size, _ in entries)
    freed = 0
    now = time.time()
    for modified, size, directory in sorted(entries):
        if total <= limit:
            break
        if keep is not None and directory == keep.parent:
            continue
        if now - modified < _RECENT_SECONDS:
            continue
        if any(str(item.resolve()) in held for item in directory.rglob("*") if item.is_file()):
            continue
        # The entry's own lock, taken without waiting (a fetch that calls this
        # holds the lock of its own entry, so waiting on another could deadlock),
        # and held through the removal: a fetch cannot start answering from the
        # entry between the check and the delete.
        with _registry:
            lock = _entry_locks.setdefault(directory.name, threading.Lock())
        if not lock.acquire(blocking=False):
            continue
        try:
            # Looked at again under the lock: a fetch may have answered from this
            # entry (and touched it) since the listing above.
            try:
                if time.time() - directory.stat().st_mtime < _RECENT_SECONDS:
                    continue
            except OSError:
                continue
            shutil.rmtree(directory, ignore_errors=True)
        finally:
            lock.release()
        total -= size
        freed += size
        logger.info("[alma] evicted %s (%.1f MB) to make room", directory.name, size / 1e6)
    return freed


# ── fetch ────────────────────────────────────────────────────────────────────


class FetchCancelled(RuntimeError):
    """The caller asked to stop."""


@dataclass
class Cutout:
    """A SODA cutout: a circle on the sky, and optionally a wavelength interval."""

    ra: float
    dec: float
    radius_deg: float
    band_m: tuple[float, float] | None = None

    def params(self) -> list[tuple[str, str]]:
        values = [("POS", f"CIRCLE {self.ra:.8f} {self.dec:.8f} {self.radius_deg:.8f}")]
        if self.band_m is not None:
            values.append(("BAND", f"{self.band_m[0]:.10g} {self.band_m[1]:.10g}"))
        return values


def with_params(url: str, params: list[tuple[str, str]]) -> str:
    """``url`` with ``params`` added, spaces as %20 (SODA parameters carry them)."""
    parts = urllib.parse.urlsplit(url)
    query = urllib.parse.urlencode(params, quote_via=urllib.parse.quote)
    joined = f"{parts.query}&{query}" if parts.query else query
    return urllib.parse.urlunsplit((parts.scheme, parts.netloc, parts.path, joined, parts.fragment))


def max_download_bytes() -> int:
    raw = os.environ.get("VISIVO_ALMA_MAX_BYTES", "").strip()
    try:
        return int(raw) if raw else 200 * 1024**3
    except ValueError:
        return 200 * 1024**3


def cache_key(url: str, source_url: str) -> str:
    """Key of a product in the cache: the product's URL and the URL that is
    actually fetched (a cutout's SODA request, parameters included), so two
    requests share an entry only when they ask the archive for the same bytes."""
    return hashlib.sha256(f"{url}|{source_url}".encode("utf-8")).hexdigest()[:16]


# One fetch per cache entry at a time, and eviction never touches an entry being
# written: a second identical request waits for the first and is then answered
# from the cache (a shared partial file, or an entry cleaned up under a writer,
# is what two concurrent fetches would otherwise do to each other).
_registry = threading.Lock()
_entry_locks: dict[str, threading.Lock] = {}


@contextmanager
def _held(key: str, stop: Callable[[], bool] | None):
    with _registry:
        lock = _entry_locks.setdefault(key, threading.Lock())
    while not lock.acquire(timeout=0.1):
        if stop is not None and stop():
            raise FetchCancelled("Cancelled.")
    try:
        yield
    finally:
        lock.release()


def _safe_name(name: str, fallback: str) -> str:
    base = re.sub(r"[^A-Za-z0-9._+-]+", "_", Path(name).name).strip("._")
    return base or fallback


class _Counted(io.RawIOBase):
    """The response, counting what was read, checking for a stop, bounded."""

    def __init__(self, response: Any, total: int | None, progress: Callable | None,
                 stop: Callable[[], bool] | None, limit: int) -> None:
        self._response, self._total, self._progress = response, total, progress
        self._stop, self._limit, self.count = stop, limit, 0

    def readable(self) -> bool:
        return True

    def readinto(self, buffer) -> int:  # noqa: ANN001
        if self._stop is not None and self._stop():
            raise FetchCancelled("Cancelled.")
        data = self._response.read(len(buffer))
        buffer[:len(data)] = data
        self.count += len(data)
        if self.count > self._limit:
            raise AlmaTooLarge(f"The download exceeds the {self._limit} byte limit "
                            "(VISIVO_ALMA_MAX_BYTES).")
        if self._progress is not None and self._total:
            self._progress(min(0.98, self.count / self._total))
        return len(data)


def free_bytes(directory: Path | None = None) -> int:
    """Free bytes on the disk the cache is on (or ``directory``'s)."""
    probe = directory or cache_dir()
    while not probe.exists() and probe != probe.parent:
        probe = probe.parent
    return shutil.disk_usage(probe).free


def _copy(source, target: Path, stop: Callable[[], bool] | None,  # noqa: ANN001
          limit: int | None = None) -> int:
    """``source`` into ``target`` in chunks, stopping on request and at ``limit``
    bytes (the unpacked size of an archive member is not bounded by the bytes
    that came over the wire)."""
    written = 0
    with open(target, "wb") as out:
        while True:
            if stop is not None and stop():
                raise FetchCancelled("Cancelled.")
            chunk = source.read(_CHUNK)
            if not chunk:
                return written
            out.write(chunk)
            written += len(chunk)
            if limit is not None and written > limit:
                raise AlmaTooLarge(f"The unpacked file exceeds the {limit} byte limit "
                                "(VISIVO_ALMA_MAX_BYTES).")


def _explain(exc: urllib.error.HTTPError) -> str:
    """What the archive said about a refusal, as plain text; it is usually the reason."""
    try:
        body = exc.read(4096).decode("utf-8", errors="replace")
    except Exception:  # noqa: BLE001 — the body is a courtesy
        body = ""
    detail = first_message(body)
    said = f"The archive answered {exc.code}" + (f" {exc.reason}" if exc.reason else "")
    return said + (f": {detail}" if detail else ".")


def fetch_product(url: str, *, name: str = "", soda_url: str = "", cutout: Cutout | None = None,
                  size_hint: int | None = None, max_bytes: int | None = None,
                  progress: Callable | None = None,
                  stop: Callable[[], bool] | None = None) -> dict[str, Any]:
    """Bring one product to the backend and return where it is.

    With a ``cutout`` and the archive's ``soda_url`` the archive cuts it and
    only the cutout travels; with a ``cutout`` and no SODA the request is
    refused (a silent whole-file download would be the opposite of what was
    asked). Otherwise the whole file is fetched, a ``.fits.tgz`` unpacked as it
    streams. The result is cached under a key of the URL and the cutout, so a
    repeat is answered from disk (``cached``). ``max_bytes`` lowers the
    download limit for this call (a preview must not fetch a cube).
    """
    if cutout is not None and not soda_url:
        raise AlmaError("The archive offers no cutout service for this product; "
                        "fetch the whole file instead.")
    source_url = with_params(soda_url, cutout.params()) if cutout is not None else url
    if not source_url:
        raise AlmaError("No product to fetch.")
    key = cache_key(url, source_url)
    with _held(key, stop):
        return _fetch_entry(url, name, source_url, key, cutout, size_hint, max_bytes, progress, stop)


def _fetch_entry(url: str, name: str, source_url: str, key: str, cutout: Cutout | None,
                 size_hint: int | None, max_bytes: int | None, progress: Callable | None,
                 stop: Callable[[], bool] | None) -> dict[str, Any]:
    """The body of :func:`fetch_product`, run holding the entry's lock."""
    root = cache_dir()
    directory = root / key
    # A dot-file in the entry is the fetch's own bookkeeping (the preview), not the product.
    existing = sorted(p for p in directory.glob("*") if p.is_file() and not p.name.startswith(".")
                      and not p.name.endswith(".part")) if directory.is_dir() else []
    if existing:
        # The limit of this call applies to what is kept too: a preview must not
        # be drawn from a cube another request fetched whole.
        if max_bytes and existing[0].stat().st_size > max_bytes:
            raise AlmaTooLarge("The product is too large to fetch for this request.")
        os.utime(directory, None)
        return {"path": str(existing[0]), "bytes": existing[0].stat().st_size, "cached": True,
                "cutout": cutout is not None, "seconds": 0.0, "source_bytes": 0}

    started = time.monotonic()
    root.mkdir(parents=True, exist_ok=True)
    if size_hint and cutout is None and size_hint > free_bytes(root):
        raise AlmaError(f"The product is {size_hint / 1e9:.1f} GB and the workspace disk has "
                        f"{free_bytes(root) / 1e9:.1f} GB free.")
    directory.mkdir(parents=True, exist_ok=True)
    partial = directory / f"download-{uuid.uuid4().hex}.part"
    try:
        try:
            response = safe_urlopen(source_url, allowlist_env=ALLOWLIST_ENV, timeout=300.0,
                                    headers={"User-Agent": _USER_AGENT})
        except urllib.error.HTTPError as exc:
            raise AlmaError(_explain(exc)) from exc
        except urllib.error.URLError as exc:
            raise AlmaError(f"The archive could not be reached: {exc.reason}") from exc
        except AlmaError:
            raise
        except ValueError as exc:   # the SSRF guard's refusal: a client-safe message
            raise AlmaError(str(exc)) from exc
        with response:
            length = response.headers.get("Content-Length")
            total = int(length) if length and length.isdigit() else size_hint
            if total and total > free_bytes(root):
                raise AlmaError(f"The download is {total / 1e9:.1f} GB and the workspace disk "
                                f"has {free_bytes(root) / 1e9:.1f} GB free.")
            counted = _Counted(response, total, progress, stop,
                               min(max_download_bytes(), max_bytes or max_download_bytes()))
            content_type = (response.headers.get("Content-Type") or "").split(";")[0].strip().lower()
            disposition = response.headers.get("Content-Disposition") or ""
            served = re.search(r'filename="?([^";]+)"?', disposition)
            final = _safe_name(served.group(1) if served else (name or _filename(url)), "product.fits")
            if cutout is not None and not served:
                # The archive names its cutouts itself (…circle_23_26…fits); when it
                # does not, the name says this is not the whole product.
                final = _safe_name(re.sub(r"\.fits?$", "", final, flags=re.I) + ".cutout.fits",
                                   "cutout.fits")
            lowered = final.lower()
            if cutout is None and lowered.endswith((".fits.tgz", ".tar.gz", ".tgz")):
                final = _unpack(counted, partial, final, stop,
                                min(max_download_bytes(), max_bytes or max_download_bytes()), root)
            else:
                buffered = io.BufferedReader(counted, _CHUNK)
                _copy(buffered, partial, stop)
                if lowered.endswith(".gz"):
                    with open(partial, "rb") as head:
                        problem = "" if head.read(2) == b"\x1f\x8b" else (
                            "The archive did not send a gzip-compressed file.")
                else:
                    problem = describe_if_not_fits(partial, content_type)
                if problem:
                    raise AlmaError(problem)
        target = directory / final
        os.replace(partial, target)
        # What the archive sent. It is the fetch, not the disk, that sets this
        # number, which is why a cached answer reports 0.
        source_bytes = counted.count
    except BaseException:
        shutil.rmtree(directory, ignore_errors=True)
        raise
    evict(keep=target)
    seconds = time.monotonic() - started
    logger.info("[alma] fetched %s -> %s (%d bytes, %.1fs, cutout=%s)", source_url, target,
                target.stat().st_size, seconds, cutout is not None)
    return {"path": str(target), "bytes": target.stat().st_size, "cached": False,
            "cutout": cutout is not None, "seconds": round(seconds, 3),
            "source_bytes": source_bytes}


def _unpack(source: io.RawIOBase, partial: Path, archive_name: str,
            stop: Callable[[], bool] | None, limit: int, root: Path) -> str:
    """The first FITS file of a ``.tgz``, written to ``partial`` as the stream
    is read (the archive is never stored). Returns the file's own name."""
    names: list[str] = []
    try:
        with tarfile.open(fileobj=io.BufferedReader(source, _CHUNK), mode="r|gz") as archive:
            for member in archive:
                names.append(member.name)
                if not member.isfile() or not _container(member.name):
                    continue
                handle = archive.extractfile(member)
                if handle is None:
                    continue
                # The member's size is in its header: refuse what the limit or the
                # disk cannot take before a byte of it is written.
                if member.size > limit:
                    raise AlmaTooLarge(f"The file in the archive is {member.size / 1e9:.1f} GB, over "
                                    f"the {limit} byte limit (VISIVO_ALMA_MAX_BYTES).")
                if member.size > free_bytes(root):
                    raise AlmaError(f"The file in the archive is {member.size / 1e9:.1f} GB and the "
                                    f"workspace disk has {free_bytes(root) / 1e9:.1f} GB free.")
                _copy(handle, partial, stop, limit)
                problem = describe_if_not_fits(partial, "")
                if problem:
                    raise AlmaError(problem)
                return _safe_name(member.name, archive_name.rsplit(".tgz", 1)[0] + ".fits")
    except (tarfile.TarError, EOFError, OSError) as exc:
        raise AlmaError(f"The archive file could not be unpacked: {exc}") from exc
    raise AlmaError("The archive file holds no FITS image"
                    + (f" (it has: {', '.join(names[:5])})." if names else "."))


# ── preview ──────────────────────────────────────────────────────────────────

#: Products larger than this are not fetched for a preview.
PREVIEW_MAX_BYTES = 64 * 1024 * 1024


#: The largest image a preview is drawn from, as it is once decoded: a
#: highly compressible .fits.gz is a few KiB on the wire and gigabytes in memory,
#: so the limit on what was downloaded does not bound it. Read from the header.
PREVIEW_MAX_EXPANDED_BYTES = 256 * 1024 * 1024
_BAND_BYTES = 32 * 1024 * 1024


def render_preview(path: str, max_pixels: int = 256) -> bytes:
    """A grey-scale PNG quick-look of the first image HDU.

    Axes beyond the sky are averaged (a continuum image carries degenerate
    Stokes and frequency axes; a cube of a few planes becomes its mean), the
    picture is block-averaged to at most ``max_pixels`` on its long side and
    stretched with asinh between the 1st and 99.5th percentile, north up.

    The decoded size comes from the header (axes times BITPIX) and is checked
    against :data:`PREVIEW_MAX_EXPANDED_BYTES` before any pixel is read; the
    pixels are then read in bands of rows, so only a band is ever held as
    float32 (a plain file is a memory map, which reads just the pages a band
    covers).
    """
    import numpy as np  # noqa: PLC0415
    from astropy.io import fits  # noqa: PLC0415

    with fits.open(path, memmap=True) as hdul:
        hdu = next((h for h in hdul if len(getattr(h, "shape", ()) or ()) >= 2), None)
        if hdu is None:
            raise AlmaError("The file holds no image.")
        shape = tuple(int(n) for n in hdu.shape)
        bits = abs(int(hdu.header.get("BITPIX", hdu.header.get("ZBITPIX", -32)) or -32))
        expanded = bits // 8 * math.prod(shape)
        if expanded > PREVIEW_MAX_EXPANDED_BYTES:
            raise AlmaTooLarge(f"The image is {expanded / 1e6:.0f} MB once decoded, too large "
                               "for a preview.")
        data = hdu.data
        ny, nx = shape[-2:]
        planes = math.prod(shape[:-2])
        step = max(1, math.ceil(max(ny, nx) / max_pixels))
        nx2 = nx // step * step
        rows = max(step, int(_BAND_BYTES // 4 // max(1, planes * nx)) // step * step)
        bands = []
        for y0 in range(0, ny // step * step, rows):
            y1 = min(y0 + rows, ny // step * step)
            band = np.asarray(data[..., y0:y1, :nx2], dtype=np.float32)
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", RuntimeWarning)   # an all-NaN column is fine
                band = band.reshape(-1, y1 - y0, nx2)
                band = np.nanmean(band, axis=0) if band.shape[0] > 1 else band[0]
                bands.append(np.nanmean(band.reshape((y1 - y0) // step, step, nx2 // step, step),
                                        axis=(1, 3)))
        if not bands:
            raise AlmaError("The image is too small to draw.")
        array = np.concatenate(bands, axis=0)
    finite = array[np.isfinite(array)]
    if finite.size == 0:
        raise AlmaError("The image has no finite pixel.")
    low, high = np.percentile(finite, (1.0, 99.5))
    if not high > low:
        high = low + 1.0
    scaled = np.arcsinh(10.0 * np.clip((array - low) / (high - low), 0.0, 1.0)) / np.arcsinh(10.0)
    picture = np.where(np.isfinite(array), scaled * 255.0, 0.0).astype(np.uint8)[::-1]
    from PIL import Image  # noqa: PLC0415
    buffer = io.BytesIO()
    Image.fromarray(picture, mode="L").save(buffer, format="PNG", compress_level=3)
    return buffer.getvalue()
