"""Particles streamed into a Hecuba store (issue #553), read as a table of points.

Hecuba (Barcelona Supercomputing Center) keeps Python and C++ objects in Apache
Cassandra or ScyllaDB. The layout read here is the one the legacy VisIVO
importer reads (VisIVOServer, ``Importers/hecubasource``): a ``StorageDict``
found by its **alias** whose first item holds a ``StorageNumpy`` (a 2-D array of
float64, one row per particle) written by a ChaNGa run that streams its
snapshots. The columns, as the importer names them::

     0 mass   1 x   2 y   3 z   4 vx   5 vy   6 vz      all families
     7 rho    8 temp                                      gas
     9 eps    10 metals    11 phi                         gas, dark, star
    12 type   (0 gas, 1 dark, 2 star)    13 tform        star

A family keeps the rows of its type, and the columns that mean something for it:
gas columns 0-11, dark matter 0-6, 9, 11, stars 0-6, 9, 10, 11, 13.

A store is not a file, and every route here starts from one. The dataset is a
small **descriptor file**, ``<name>.hecuba``: either a JSON object
``{"alias": "<the alias of the dict>"}`` or the alias alone on a line (lines
starting with ``#`` are comments). The descriptor lies where the data roots
allow, so the same path rules, recent files and remote backends apply to it as
to any file; the store is reached with the Hecuba client of the backend's own
environment (``CONTACT_NAMES``, ``NODE_PORT``, ... as Hecuba reads them).

The Hecuba Python client is an OPTIONAL dependency: it is imported only when a
descriptor is opened, and its absence (or a store that cannot be reached) is a
message saying so, never a crash of the backend.

The array is fetched once, when the descriptor is first classified or opened,
and kept (whole, as stored) while a dataset reads it; the families' columns are
indexed views of it. When the last dataset of the descriptor closes the module
forgets it, and the array is freed as soon as nothing reads it (a reader that is
still drawing keeps its own, intact). Reopening fetches again, so a streamed
snapshot that has moved on is read as it is now; each fetch has its own
``generation``, which the product cache's identity carries.

The client connects when it is imported and when it is asked, so both run with
a deadline (``VISIVO_HECUBA_TIMEOUT``, 30 s) and a failure is remembered for a
while (``VISIVO_HECUBA_RETRY_SECONDS``, 30 s): a store that does not answer costs
one wait, not one per classification. Threads asking for the same descriptor at
once share one fetch.

References are plain strings: ``<descriptor>::hecuba-family=gas|dark|star``.
"""
from __future__ import annotations

import itertools
import json
import os
import threading
import time
from collections import OrderedDict
from concurrent.futures import Future
from pathlib import Path

import numpy as np

REF_SEP = "::hecuba-family="
SUFFIX = ".hecuba"
#: The columns of the stored array, in order.
COLUMNS = ("mass", "x", "y", "z", "vx", "vy", "vz", "rho", "temp", "eps", "metals", "phi",
           "type", "tform")
TYPE_COLUMN = 12
#: slug -> (label, the stored type code, the columns it keeps by index).
FAMILIES: dict[str, tuple[str, int, tuple[int, ...]]] = {
    "gas": ("gas", 0, tuple(range(0, 12))),
    "dark": ("dark matter", 1, (0, 1, 2, 3, 4, 5, 6, 9, 11)),
    "star": ("stars", 2, (0, 1, 2, 3, 4, 5, 6, 9, 10, 11, 13)),
}
SLUGS = tuple(FAMILIES)
#: Descriptors are small: a file larger than this is not one.
MAX_DESCRIPTOR_BYTES = 64 * 1024
MAX_STORES = 4
#: Seconds the client may take to import or to answer a fetch (a store that does
#: not answer must not hold a worker forever): ``VISIVO_HECUBA_TIMEOUT``.
DEFAULT_TIMEOUT = 30.0
#: Seconds a failure is remembered, so a route that classifies the same
#: descriptor over and over does not retry (and wait) each time:
#: ``VISIVO_HECUBA_RETRY_SECONDS``.
DEFAULT_RETRY = 30.0

INSTALL_HINT = ("Reading a Hecuba store needs the Hecuba Python client, which is not installed "
                "in this backend's environment (https://github.com/bsc-dd/hecuba); install it "
                "where the backend runs, with the Cassandra/ScyllaDB contact points in its "
                "environment (CONTACT_NAMES, NODE_PORT).")


# ── references ───────────────────────────────────────────────────────────────

def hecuba_ref(path: str | Path, slug: str) -> str:
    return f"{path}{REF_SEP}{slug}"


def split_ref(path: str | Path) -> tuple[str, str | None]:
    """``(descriptor, family slug)`` of a family reference; ``(path, None)`` for
    any other string."""
    text = str(path)
    base, sep, value = text.rpartition(REF_SEP)
    if sep and value in FAMILIES:
        return base, value
    return text, None


# ── the descriptor ───────────────────────────────────────────────────────────

def is_descriptor_name(path: str | Path) -> bool:
    return str(path).lower().endswith(SUFFIX)


def read_alias(path: str | Path) -> str:
    """The alias a descriptor names. ValueError says what is wrong."""
    p = Path(path)
    try:
        if p.stat().st_size > MAX_DESCRIPTOR_BYTES:
            raise ValueError(f"{p.name} is too large to be a Hecuba descriptor.")
        text = p.read_text(encoding="utf-8")
    except UnicodeDecodeError as exc:
        raise ValueError(f"{p.name} is not a text file: {exc}") from exc
    stripped = text.strip()
    if stripped.startswith("{"):
        try:
            alias = json.loads(stripped).get("alias")
        except (ValueError, AttributeError) as exc:
            raise ValueError(f"{p.name}: not valid JSON ({exc}).") from exc
    else:
        lines = [ln.strip() for ln in text.splitlines()
                 if ln.strip() and not ln.strip().startswith("#")]
        alias = lines[0] if len(lines) == 1 else None
    if not isinstance(alias, str) or not alias.strip():
        raise ValueError(f'{p.name}: a Hecuba descriptor is {{"alias": "<alias>"}} or the alias '
                         "alone on one line.")
    return alias.strip()


# ── the store ────────────────────────────────────────────────────────────────

def _seconds(variable: str, default: float) -> float:
    try:
        value = float(os.environ.get(variable, default))
    except ValueError:
        return default
    return value if value > 0 else default


_FAILURES: dict[str, tuple[float, str]] = {}      # key -> (until, message)
_FAILURES_LOCK = threading.Lock()


def _recent_failure(key: str) -> str | None:
    with _FAILURES_LOCK:
        known = _FAILURES.get(key)
        if known is None:
            return None
        if time.monotonic() >= known[0]:
            del _FAILURES[key]
            return None
        return known[1]


def _fail(key: str, message: str) -> ValueError:
    """The failure ``key`` had, remembered for a while and returned to raise."""
    with _FAILURES_LOCK:
        _FAILURES[key] = (time.monotonic() + _seconds("VISIVO_HECUBA_RETRY_SECONDS",
                                                      DEFAULT_RETRY), message)
    return ValueError(message)


def _within(call, what: str):
    """``call()`` with a deadline. The client connects to a store when imported
    and when asked: it runs in its own (daemon) thread, so a store that does not
    answer is a message after the deadline, not a worker lost for good (the
    thread is left to finish or die with the process). What the call raises,
    SystemExit of an import-time configuration included, is raised here."""
    box: dict = {}

    def run() -> None:
        try:
            box["value"] = call()
        except BaseException as exc:   # noqa: BLE001 - SystemExit must not end the thread silently
            box["error"] = exc

    seconds = _seconds("VISIVO_HECUBA_TIMEOUT", DEFAULT_TIMEOUT)
    thread = threading.Thread(target=run, name="hecuba-client", daemon=True)
    thread.start()
    thread.join(seconds)
    if thread.is_alive():
        raise TimeoutError(f"{what} did not answer within {seconds:g} s (set "
                           "VISIVO_HECUBA_TIMEOUT to wait longer).")
    if "error" in box:
        raise box["error"]
    return box["value"]


def _what(exc: BaseException) -> str:
    return f"{type(exc).__name__}: {exc}" if str(exc) else type(exc).__name__


def _import_client():
    from hecuba.hdict import StorageDict   # noqa: PLC0415 (optional dependency)
    return StorageDict


def _storage_dict_class():
    """The Hecuba ``StorageDict`` class; the one place the client is imported (a
    test replaces this function). Importing Hecuba connects to the store, so a
    failure there is the store's, and is reported as such: the import has a
    deadline, a failure is remembered for a while, and a client that ends the
    process by ``SystemExit`` (a bad configuration at import) is a message."""
    known = _recent_failure("client")
    if known is not None:
        raise ValueError(known)
    try:
        return _within(_import_client, "Importing the Hecuba client")
    except KeyboardInterrupt:
        raise
    except ImportError as exc:
        raise _fail("client", INSTALL_HINT) from exc
    except TimeoutError as exc:
        raise _fail("client", str(exc)) from exc
    except BaseException as exc:   # noqa: BLE001 - the client raises its own, SystemExit too
        raise _fail("client", f"The Hecuba client could not reach its store: {_what(exc)}. Check "
                              "CONTACT_NAMES and NODE_PORT in the backend's environment.") from exc


def _first_item(alias: str):
    store = _storage_dict_class().get_by_alias(alias)
    return next(iter(store.items()), None)


def fetch_array(alias: str) -> np.ndarray:
    """The ``StorageNumpy`` of the first item of the dict ``alias``, as a plain
    2-D array: what the importer reads. ValueError says why it cannot. The
    fetch has a deadline, and a failure is remembered for a while (see
    :func:`_within`)."""
    key = f"alias:{alias}"
    known = _recent_failure(key)
    if known is not None:
        raise ValueError(known)
    _storage_dict_class()          # the client first: its own failure says what it is
    try:
        item = _within(lambda: _first_item(alias), f"The Hecuba store (alias {alias!r})")
    except KeyboardInterrupt:
        raise
    except ValueError:
        raise
    except TimeoutError as exc:
        raise _fail(key, str(exc)) from exc
    except BaseException as exc:   # noqa: BLE001 - Hecuba raises RuntimeError and Cassandra's own
        raise _fail(key, f"The Hecuba store has no readable dict with alias {alias!r}: "
                         f"{_what(exc)}") from exc
    if item is None:
        raise ValueError(f"The Hecuba dict {alias!r} holds no item (a streaming run that has not "
                         "written one yet).")
    values = np.asarray(item[1])
    if values.ndim != 2 or values.shape[1] < len(COLUMNS):
        raise ValueError(f"The Hecuba dict {alias!r} holds an array of shape {values.shape}: "
                         f"{len(COLUMNS)} columns ({', '.join(COLUMNS)}) per particle are "
                         "needed.")
    if values.dtype.kind not in "fiu":
        raise ValueError(f"The Hecuba dict {alias!r} holds {values.dtype} values, not numbers.")
    return values


class HecubaSnapshot:
    """The array of one alias, and the rows of each family in it."""

    def __init__(self, path: str | Path):
        self.path = str(path)
        self.alias = read_alias(path)
        self.values = fetch_array(self.alias)
        types = self.values[:, TYPE_COLUMN]
        self.rows = {slug: np.flatnonzero(types == code) for slug, (_, code, _) in FAMILIES.items()}
        self.unknown = int(len(types) - sum(len(r) for r in self.rows.values()))
        self.generation = next(_GENERATIONS)

    def families(self) -> dict[str, int]:
        """Slug -> particles, for the families that have some."""
        return {s: len(r) for s, r in self.rows.items() if len(r)}

    def component(self, slug: str) -> "Component":
        if slug not in self.families():
            raise ValueError(f"{Path(self.path).name} has no {slug!r} particles.")
        return Component(self, slug)

    def identity_files(self) -> list[str]:
        return [self.path]

    def describe(self) -> dict:
        return {"format": "hecuba", "file": Path(self.path).name, "alias": self.alias,
                "counts": self.families(), "columns": list(COLUMNS),
                "rows_of_unknown_type": self.unknown, "periodic": False,
                "catalogue_kind": "particles"}


class Component:
    """One family as named columns, in the store's numbers: the interface the
    point tables, the catalogue routes and the renderers read."""

    def __init__(self, snapshot: HecubaSnapshot, slug: str):
        self._snap = snapshot
        self.slug = slug
        self._index = snapshot.rows[slug]
        self.num_rows = len(self._index)
        self._cols = {COLUMNS[i]: i for i in FAMILIES[slug][2]}
        self.names = list(self._cols)
        self.derived: dict[str, str] = {}

    @property
    def snapshot(self) -> HecubaSnapshot:
        return self._snap

    @property
    def name(self) -> str:
        return FAMILIES[self.slug][0]

    def column_dtype(self, name: str) -> np.dtype:
        if name not in self._cols:
            raise KeyError(name)
        return np.dtype("f8")

    def take(self, name: str, rows) -> np.ndarray:
        """Selected rows of a column (an integer array, or one integer)."""
        if name not in self._cols:
            raise KeyError(name)
        rows = np.asarray(rows, dtype=np.int64)
        scalar = rows.ndim == 0
        index = rows.reshape(-1)
        if index.size and (index.min() < 0 or index.max() >= self.num_rows):
            raise IndexError("particle row outside the component")
        out = np.asarray(self._snap.values[self._index[index], self._cols[name]], dtype="f8")
        return out[0] if scalar else out

    def column(self, name: str) -> np.ndarray:
        return self.take(name, np.arange(self.num_rows, dtype=np.int64))

    def columns(self):
        from .gadget_snapshot import LazyColumns   # noqa: PLC0415
        return LazyColumns(self)

    def periods(self) -> dict[str, float]:
        return {}

    def units(self) -> dict[str, str]:
        """The store states no unit: the run's code units."""
        return {n: "code units (the store states no unit)" for n in self.names}

    def physical(self) -> dict[str, dict]:
        return {}

    def describe(self) -> dict:
        return {"name": self.name, "family": self.slug, "num_rows": self.num_rows,
                "catalogue_kind": "particles", "columns": list(self.names),
                "units": self.units(), "physical": {}, "derived": {},
                "mass_from_table": False}


# ── what a route asks ────────────────────────────────────────────────────────

_STORES: "OrderedDict[tuple, HecubaSnapshot]" = OrderedDict()
_LOCK = threading.Lock()
_INFLIGHT: "dict[tuple, Future]" = {}     # key -> the fetch being made
_GENERATIONS = itertools.count(1)


def _stamp(path: str) -> tuple:
    st = os.stat(path)
    return (path, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns)


def open_snapshot(path: str | Path) -> HecubaSnapshot:
    """The store a descriptor or a family reference names: fetched on first use,
    then kept while the descriptor is unchanged and the dataset open."""
    base = split_ref(path)[0]
    key = _stamp(base)
    with _LOCK:
        if key in _STORES:
            _STORES.move_to_end(key)
            return _STORES[key]
        pending = _INFLIGHT.get(key)
        mine = pending is None
        if mine:
            pending = _INFLIGHT[key] = Future()
    if not mine:
        return pending.result()     # another thread is fetching it: one fetch, shared
    try:
        snapshot = HecubaSnapshot(base)
    except BaseException as exc:
        with _LOCK:
            _INFLIGHT.pop(key, None)
        pending.set_exception(exc)
        raise
    with _LOCK:
        _INFLIGHT.pop(key, None)
        _STORES[key] = snapshot
        while len(_STORES) > MAX_STORES:
            _STORES.popitem(last=False)     # dropped, not emptied: a reader keeps its own
    pending.set_result(snapshot)
    return snapshot


def generation(path: str | Path) -> int:
    """The fetch the descriptor's open array came from, 0 when none is open: part
    of a product's identity, so a reopen that read newer data is a new product."""
    base = split_ref(path)[0]
    with _LOCK:
        return max((s.generation for k, s in _STORES.items() if k[0] == base), default=0)


def resolve(path: str | Path) -> Component:
    base, slug = split_ref(path)
    if slug is None:
        raise ValueError(f"{path} names no Hecuba family.")
    return open_snapshot(base).component(slug)


def release(path: str | Path) -> int:
    """Forget the fetched array of the descriptor ``path`` names (the last
    dataset reading it closed); the bytes that go once no reader holds it."""
    base = split_ref(path)[0]
    freed = 0
    with _LOCK:
        for key in [k for k in _STORES if k[0] == base]:
            freed += int(_STORES.pop(key).values.nbytes)
    return freed


def components(path: str | Path) -> list[dict]:
    snap = open_snapshot(path)
    return [{"name": FAMILIES[slug][0], "path": hecuba_ref(snap.path, slug), "num_rows": n}
            for slug, n in snap.families().items()]


def has_family(path: str | Path, slug: str) -> bool:
    """Whether the store has particles of the family (it is fetched to know)."""
    try:
        return open_snapshot(path).families().get(slug, 0) > 0
    except (OSError, ValueError):
        return False


def default_family(snapshot: HecubaSnapshot) -> str | None:
    return next(iter(snapshot.families()), None)


def hecuba_dataset_path(path: str | Path, allowed=None) -> tuple[str, str] | None:
    """``(reference, "hecuba")`` a descriptor opens by, given the file or a
    family reference; None when ``path`` is no descriptor (judged by its
    ``.hecuba`` name: a descriptor has no magic). The store is fetched here, so
    an absent client or an unreachable store raises ValueError saying so."""
    base, slug = split_ref(path)
    p = Path(base)
    if not is_descriptor_name(p) or not p.is_file():
        return None
    snap = open_snapshot(p)
    if slug is None:
        slug = default_family(snap)
        if slug is None:
            raise ValueError(f"{p.name}: the Hecuba dict {snap.alias!r} holds no gas, dark "
                             "matter or star particle (column 12 is the type: 0, 1, 2).")
    elif slug not in snap.families():
        raise ValueError(f"{p.name} has no {slug!r} particles.")
    return hecuba_ref(snap.path, slug), "hecuba"
