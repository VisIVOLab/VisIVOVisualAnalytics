"""What the user typed for a FITS dataset whose header lacks it: the restoring
beam (issue #416) and the intensity unit (issue #742). One small JSON file
that every process of the backend reads, one entry per file holding either or
both.

Single-dish survey cubes (CHIMPS, 15 arcsec) often ship without BMAJ/BMIN, and
every per-beam quantity (Jy/beam fluxes, beams per region, the effective
number of independent samples behind an error) then has nothing to work with.
The beam is read by :class:`app.fits_dataset.ScientificFitsDataset` wherever
it is constructed, in the worker pool and render sessions as much as in the
process that answered the request, so like the VBT byte order
(:mod:`app.vbt_byte_order_store`) it is a file, not session memory.

A typed beam fills a gap and never overrides a header: it is used only when
the header has no complete BMAJ/BMIN and no per-channel BEAMS table. A typed
intensity unit likewise stands in for a missing BUNIT only (a unit inferred
from TEMPSCAL/BTYPE/LABEL is replaced by it: that is a guess, this is the
user's word); :class:`ScientificFitsDataset` writes it into its copy of the
header, so every product, export and colour bar derived from the dataset
carries it as if the file had the card. An entry is
keyed by the real path of the file the user opened (a compressed file, not
its decompressed cache copy) and valid while that file is the one it was set
for (size, modification time, inode). The store is ``$VISIVO_BEAM_OVERRIDES``
when set, else ``.beam-overrides.json`` in the workspace
(``$VISIVO_EXPORTS_DIR``); it is written under the same cross-process lock
and atomic replace as the byte-order store.
"""
from __future__ import annotations

import json
import logging
import math
import os
import threading
import time
from pathlib import Path

from .vbt_byte_order_store import _exclusive, _write

logger = logging.getLogger("visivo.backend")

_LOCK = threading.Lock()
_cache: tuple[tuple, dict] | None = None
#: Largest beam accepted, in degrees: anything wider is a unit mistake
#: (arcmin or degrees typed as arcsec the other way round).
MAX_BEAM_DEG = 10.0
#: Longest intensity unit kept: what fits in a BUNIT card next to its comment.
MAX_UNIT_CHARS = 68


def store_path() -> Path:
    explicit = os.environ.get("VISIVO_BEAM_OVERRIDES")
    if explicit:
        return Path(explicit)
    root = os.environ.get("VISIVO_EXPORTS_DIR", str(Path.home() / ".visivo" / "exports"))
    return Path(root) / ".beam-overrides.json"


def source_path(path: str | os.PathLike) -> str:
    """The file the user opened for ``path``: the compressed source of a
    decompressed cache copy, else ``path`` itself (symlinks followed)."""
    from .compressed_fits import source_of  # noqa: PLC0415
    return os.path.realpath(source_of(path) or str(path))


def _identity(key: str) -> list | None:
    try:
        st = os.stat(key)
    except OSError:
        return None
    return [st.st_size, st.st_mtime_ns, st.st_ino]


def _load() -> dict:
    global _cache
    path = store_path()
    try:
        st = os.stat(path)
    except OSError:
        return {}
    stamp = (str(path), st.st_size, st.st_mtime_ns, st.st_ino)
    with _LOCK:
        if _cache is not None and _cache[0] == stamp:
            return _cache[1]
    try:
        entries = json.loads(path.read_text("utf-8"))
        if not isinstance(entries, dict):
            raise ValueError("not an object")
    except (OSError, ValueError) as exc:
        logger.warning("[beam-override] ignoring unreadable store %s: %s", path, exc)
        entries = {}
    with _LOCK:
        _cache = (stamp, entries)
    return entries


def get(path: str | os.PathLike) -> tuple[float, float, float] | None:
    """``(major_deg, minor_deg, pa_deg)`` typed for ``path``, or None (none
    set, or set for a version of the file that is gone)."""
    entries = _load()
    if not entries:
        return None
    key = source_path(path)
    entry = entries.get(key)
    if not isinstance(entry, dict) or entry.get("identity") != _identity(key):
        return None
    try:
        major, minor, pa = (float(entry[k]) for k in ("bmaj_deg", "bmin_deg", "bpa_deg"))
    except (KeyError, TypeError, ValueError):
        return None
    if not (_valid_axis(major) and _valid_axis(minor) and math.isfinite(pa)):
        return None
    return major, minor, pa


def get_intensity_unit(path: str | os.PathLike) -> str | None:
    """The unit typed for ``path``, or None (none set, or set for a version of
    the file that is gone)."""
    entries = _load()
    if not entries:
        return None
    key = source_path(path)
    entry = entries.get(key)
    if not isinstance(entry, dict) or entry.get("identity") != _identity(key):
        return None
    unit = entry.get("intensity_unit")
    return unit if isinstance(unit, str) and unit.strip() else None


def cache_suffix(path: str | os.PathLike) -> str:
    """What the user typed for ``path``, as a cache-key part: a product cached
    before the unit (or the beam) was typed, changed or cleared must not be
    served after it (``app.product_cache.file_identity``). Empty when nothing
    is typed, so the keys of every file without an override stay as they were."""
    unit = get_intensity_unit(path)
    beam = get(path)
    return "|".join(([f"typed-unit={unit}"] if unit else [])
                    + ([f"typed-beam={beam[0]:.9g},{beam[1]:.9g},{beam[2]:.9g}"] if beam else []))


def validate_intensity_unit(text: str) -> str:
    """The unit as it is kept, or ValueError with the reason: a non-empty
    printable ASCII text (a FITS card holds nothing else) of at most
    ``MAX_UNIT_CHARS``. It is not parsed: 'Jy/beam', 'K', 'mJy/beam' and the
    labels radio astronomers write ('K (Tmb)') are all legitimate."""
    unit = " ".join(str(text or "").split())
    if not unit:
        raise ValueError("The intensity unit is empty: type one, or clear it.")
    if len(unit) > MAX_UNIT_CHARS:
        raise ValueError(f"The intensity unit is longer than {MAX_UNIT_CHARS} characters.")
    if not unit.isascii() or not unit.isprintable():
        raise ValueError("The intensity unit must be plain ASCII text.")
    return unit


def _valid_axis(value: float) -> bool:
    return math.isfinite(value) and 0.0 < value <= MAX_BEAM_DEG


def validate(major_arcsec: float, minor_arcsec: float | None,
             pa_deg: float | None) -> tuple[float, float, float]:
    """Beam in FITS units (degrees) from arcsec, or ValueError with the reason.
    ``minor`` defaults to ``major`` (a circular beam), ``pa`` to 0."""
    major = float(major_arcsec)
    minor = major if minor_arcsec is None else float(minor_arcsec)
    pa = 0.0 if pa_deg is None else float(pa_deg)
    if not (math.isfinite(major) and math.isfinite(minor) and major > 0 and minor > 0):
        raise ValueError("The beam axes must be positive numbers of arcseconds.")
    if minor > major:
        raise ValueError("The beam minor axis cannot be larger than the major axis.")
    if major / 3600.0 > MAX_BEAM_DEG:
        raise ValueError(
            f"A beam of {major:g} arcsec is wider than {MAX_BEAM_DEG:g} degrees; "
            "the axes are in arcseconds.")
    if not math.isfinite(pa):
        raise ValueError("The beam position angle must be a finite number of degrees.")
    return major / 3600.0, minor / 3600.0, pa


def _update(key: str, identity: list | None, change, what: str) -> None:
    """Rewrite the store with ``change(entry)`` applied to the entry of ``key``
    (created when there is none, dropped when it ends with neither a beam nor a
    unit). Entries whose file has changed are dropped on the way; one whose
    file cannot be stat'ed (an offline mount) is kept."""
    global _cache
    store = store_path()
    with _exclusive(store):
        try:
            entries = json.loads(store.read_text("utf-8"))
            if not isinstance(entries, dict):
                entries = {}
        except (OSError, ValueError):
            entries = {}

        def current(k: str, v) -> bool:
            if not isinstance(v, dict):
                return False
            now = _identity(k)
            return now is None or v.get("identity") == now

        previous = entries.get(key)
        entry = dict(previous) if isinstance(previous, dict) and previous.get("identity") == identity \
            else {}
        entries = {k: v for k, v in entries.items() if k != key and current(k, v)}
        change(entry)
        if "bmaj_deg" in entry or "intensity_unit" in entry:
            entry["identity"] = identity
            entry["set_at"] = time.strftime("%Y-%m-%dT%H:%M:%S%z")
            entries[key] = entry
        _write(store, entries)
        with _LOCK:
            _cache = None
    logger.info("[beam-override] %s: %s", key, what)


def set_beam(path: str | os.PathLike, beam_deg: tuple[float, float, float] | None,
             by: str = "") -> None:
    """Keep ``beam_deg`` (``(major, minor, pa)`` in degrees) for ``path``, or
    forget it when None; a typed intensity unit of the file stays."""
    key = source_path(path)
    identity = _identity(key)
    if beam_deg is not None and identity is None:
        raise ValueError(f"The beam cannot be kept for {key}: the file cannot be read.")

    def change(entry: dict) -> None:
        for field in ("bmaj_deg", "bmin_deg", "bpa_deg"):
            entry.pop(field, None)
        if beam_deg is not None:
            entry.update(bmaj_deg=beam_deg[0], bmin_deg=beam_deg[1], bpa_deg=beam_deg[2])
            entry["set_by"] = by

    _update(key, identity, change,
            f"beam cleared by {by or 'unknown'}" if beam_deg is None else
            "BMAJ=%.3g\" BMIN=%.3g\" BPA=%.3g by %s" % (
                beam_deg[0] * 3600, beam_deg[1] * 3600, beam_deg[2], by or "unknown"))


def set_intensity_unit(path: str | os.PathLike, unit: str | None, by: str = "") -> None:
    """Keep ``unit`` (already validated) as the intensity unit of ``path``, or
    forget it when None; a typed beam of the file stays."""
    key = source_path(path)
    identity = _identity(key)
    if unit is not None and identity is None:
        raise ValueError(f"The unit cannot be kept for {key}: the file cannot be read.")

    def change(entry: dict) -> None:
        entry.pop("intensity_unit", None)
        if unit is not None:
            entry["intensity_unit"] = unit
            entry["unit_set_by"] = by

    _update(key, identity, change,
            f"intensity unit {'cleared' if unit is None else repr(unit)} by {by or 'unknown'}")


def clear() -> None:
    """Forget every typed beam (tests)."""
    global _cache
    try:
        os.unlink(store_path())
    except OSError:
        pass
    with _LOCK:
        _cache = None
