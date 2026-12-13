"""
test_resolver_cache.py – unit tests for the LRU cache on _resolve_target_sync().

Strategy:
  _resolve_target_cached asks Sesame through app.dependencies.sesame_resolve
  (app/catalogue_hosts.py); the tests replace that one name.

Verifies:
  1. Cache hit — repeated identical calls do not invoke the resolver twice
  2. Normalisation — "M31", "m31", "  M31  " all share the same cache entry
  3. Different names — each distinct name triggers exactly one real call
  4. Error results are cached — a failed lookup is not retried
  5. clear_resolver_cache() invalidates all cache entries

Run with:
    cd backend
    pytest tests/test_resolver_cache.py -v
"""

from __future__ import annotations

import pytest


# ── Lazy imports ──────────────────────────────────────────────────────────────


def _fn():
    from app.dependencies import _resolve_target_sync
    return _resolve_target_sync


def _clear():
    from app.dependencies import clear_resolver_cache
    clear_resolver_cache()


# ── Autouse fixture: cold cache before and after every test ───────────────────


@pytest.fixture(autouse=True)
def cold_cache():
    _clear()
    yield
    _clear()


# ── Patching helper ───────────────────────────────────────────────────────────


def _install_fake_skycoord(monkeypatch, calls: list[str], raise_exc: Exception | None = None):
    """
    Replace the Sesame call of the resolver (``app.dependencies.sesame_resolve``;
    the HTTP side is covered in test_catalogue_hosts.py) with a fake that

    - appends *name* to *calls* on every invocation
    - raises *raise_exc* if provided, otherwise returns (10.684, 41.269, base)
    """

    def fake_sesame(name: str):
        calls.append(name)
        if raise_exc is not None:
            raise raise_exc
        return 10.684, 41.269, "https://sesame.example/"

    import app.dependencies as deps
    monkeypatch.setattr(deps, "sesame_resolve", fake_sesame)


# ═══════════════════════════════════════════════════════════════════════════════
# 1. Cache hit — same call does not invoke the resolver twice
# ═══════════════════════════════════════════════════════════════════════════════


def test_second_call_uses_cache(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    r1 = resolve("m31")
    r2 = resolve("m31")

    assert len(calls) == 1, "SkyCoord.from_name must be called exactly once"
    assert r1 == r2


def test_cache_hit_returns_same_dict_object(monkeypatch):
    """lru_cache returns the exact same dict object on a hit."""
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    r1 = resolve("ngc224")
    r2 = resolve("ngc224")

    assert r1 is r2


def test_three_calls_one_execution(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    for _ in range(3):
        resolve("orion")

    assert len(calls) == 1


# ═══════════════════════════════════════════════════════════════════════════════
# 2. Input normalisation — case and whitespace collapse to the same cache key
# ═══════════════════════════════════════════════════════════════════════════════


def test_case_insensitive_cache(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    resolve("M31")
    resolve("m31")
    resolve("M31")

    assert len(calls) == 1, "'M31' and 'm31' must share the same cache entry"


def test_leading_trailing_whitespace_ignored(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    resolve("m31")
    resolve("  m31  ")

    assert len(calls) == 1


def test_mixed_case_and_whitespace(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    resolve("  NGC 224  ")
    resolve("ngc 224")
    resolve("NGC 224")

    assert len(calls) == 1


# ═══════════════════════════════════════════════════════════════════════════════
# 3. Different names — each gets its own independent cache entry
# ═══════════════════════════════════════════════════════════════════════════════


def test_different_names_cached_independently(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    resolve("m31")
    resolve("m33")
    resolve("m31")   # hit
    resolve("m33")   # hit

    assert len(calls) == 2


def test_result_ra_dec_are_correct(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    r = resolve("m31")

    assert r["valid"] is True
    assert r["ra_deg"]  == pytest.approx(10.684)
    assert r["dec_deg"] == pytest.approx(41.269)
    assert r["source"]  == "sesame"


# ═══════════════════════════════════════════════════════════════════════════════
# 4. Failed lookups are cached — not retried on the next call
# ═══════════════════════════════════════════════════════════════════════════════


def test_failed_lookup_is_cached(monkeypatch):
    from app.catalogue_hosts import NameNotFound

    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls, raise_exc=NameNotFound("Name not found"))

    resolve = _fn()
    r1 = resolve("zzz_unknown_object")
    r2 = resolve("zzz_unknown_object")

    assert r1["valid"] is False
    assert r1 is r2
    assert len(calls) == 1, "Failed lookup must be cached and not retried"


def test_failed_lookup_error_message_preserved(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls, raise_exc=Exception("Sesame timeout"))

    resolve = _fn()
    r = resolve("badtarget")

    assert r["valid"] is False
    assert "Sesame timeout" in r["error"]


def test_other_failures_are_reported_but_not_cached(monkeypatch):
    """A refusal, a 403, a bug: the name may well resolve on the next call."""
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls, raise_exc=RuntimeError("HTTP 403"))

    resolve = _fn()
    r1 = resolve("m31")
    r2 = resolve("m31")

    assert r1["valid"] is False and "403" in r1["error"]
    assert len(calls) == 2, "only 'no resolver knows it' may be remembered"


# ═══════════════════════════════════════════════════════════════════════════════
# 5. clear_resolver_cache() invalidates all cache entries
# ═══════════════════════════════════════════════════════════════════════════════


def test_clear_cache_forces_new_network_call(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    resolve("m31")
    assert len(calls) == 1

    _clear()

    resolve("m31")
    assert len(calls) == 2, "After cache_clear(), the next call must re-execute"


def test_clear_cache_does_not_raise_on_cold_cache():
    """cache_clear() when cache is already empty must be a safe no-op."""
    _clear()   # cache is already cold (autouse fixture)
    _clear()   # second clear — must not raise


def test_clear_cache_invalidates_multiple_entries(monkeypatch):
    calls: list[str] = []
    _install_fake_skycoord(monkeypatch, calls)

    resolve = _fn()
    resolve("m31")
    resolve("m33")
    assert len(calls) == 2

    _clear()

    resolve("m31")
    resolve("m33")
    assert len(calls) == 4, "Both entries must be re-fetched after cache_clear()"
