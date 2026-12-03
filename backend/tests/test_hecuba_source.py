"""Particles streamed into a Hecuba store, read as a table of points (issue #553).

There is no Cassandra or ScyllaDB here, and the Hecuba client is not a
dependency of the backend: the tests replace the one function that imports it
(``hecuba_source._storage_dict_class``) with a stand-in that has the calls the
reader makes, ``StorageDict.get_by_alias(alias).items()``, over an array written
here in the layout the legacy importer reads (14 columns; column 12 is the
type). What a live store does is not exercised: see the module's docstring."""
from __future__ import annotations

import json

import numpy as np
import pytest

from app import hecuba_source as hs
from app.classify import classify_path
from app.physical_units import scales
from app.point_table import (COMPONENT_FORMATS, component_format, has_component,
                             open_point_table, particle_components, particle_dataset_path,
                             particle_frame, particle_metadata, split_component)
from app.product_cache import file_identity

NG, ND, NS = 20, 50, 10
ALIAS = "changa_stream.snap"


def make_array(seed: int = 1) -> np.ndarray:
    """gas rows, then dark, then stars, interleaved at random, 14 columns."""
    rng = np.random.default_rng(seed)
    types = np.repeat([0, 1, 2], [NG, ND, NS])
    rng.shuffle(types)
    a = rng.normal(size=(len(types), 14))
    a[:, 12] = types
    a[:, 0] = np.arange(len(types)) + 1.0          # mass: the row number, to trace rows
    return a


class FakeStore:
    """What ``StorageDict.get_by_alias`` returns: a dict of one item."""

    def __init__(self, array):
        self.array = array

    def items(self):
        return iter([((0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0), self.array)])


class FakeStorageDict:
    stores: dict = {}
    asked: list = []

    @classmethod
    def get_by_alias(cls, alias):
        cls.asked.append(alias)
        if alias not in cls.stores:
            raise RuntimeError(f"get_by_alias on a non-existent object [{alias}]")
        return cls.stores[alias]


@pytest.fixture
def store(monkeypatch):
    array = make_array()
    FakeStorageDict.stores, FakeStorageDict.asked = {ALIAS: FakeStore(array)}, []
    monkeypatch.setattr(hs, "_storage_dict_class", lambda: FakeStorageDict)
    hs._STORES.clear()
    yield array
    hs._STORES.clear()


def descriptor(tmp_path, text=None, name="run.hecuba") -> str:
    path = tmp_path / name
    path.write_text(json.dumps({"alias": ALIAS}) if text is None else text)
    return str(path)


# ── descriptor ───────────────────────────────────────────────────────────────

@pytest.mark.parametrize("text", [json.dumps({"alias": ALIAS}), f"{ALIAS}\n",
                                  f"# the streamed snapshot\n\n  {ALIAS}  \n"])
def test_a_descriptor_names_an_alias_as_json_or_a_line(tmp_path, text):
    assert hs.read_alias(descriptor(tmp_path, text)) == ALIAS


@pytest.mark.parametrize("text", ["", "{}", '{"alias": 3}', "{not json", "a\nb\n", "# only\n"])
def test_a_descriptor_without_one_alias_says_what_it_is(tmp_path, text):
    with pytest.raises(ValueError, match="alias|JSON"):
        hs.read_alias(descriptor(tmp_path, text))


# ── the families ─────────────────────────────────────────────────────────────

def test_a_family_is_the_rows_of_its_type_with_the_columns_the_importer_keeps(store, tmp_path):
    path = descriptor(tmp_path)
    snap = hs.open_snapshot(path)
    assert snap.families() == {"gas": NG, "dark": ND, "star": NS}
    gas, dark, star = (snap.component(s) for s in hs.SLUGS)
    assert gas.names == ["mass", "x", "y", "z", "vx", "vy", "vz", "rho", "temp", "eps", "metals",
                         "phi"]
    assert dark.names == ["mass", "x", "y", "z", "vx", "vy", "vz", "eps", "phi"]
    assert star.names == ["mass", "x", "y", "z", "vx", "vy", "vz", "eps", "metals", "phi",
                          "tform"]
    for comp, code in ((gas, 0), (dark, 1), (star, 2)):
        rows = np.flatnonzero(store[:, 12] == code)
        assert comp.num_rows == len(rows)
        np.testing.assert_array_equal(comp.column("x"), store[rows, 1])
        np.testing.assert_array_equal(comp.take("mass", [2, 0]), store[rows[[2, 0]], 0])
    np.testing.assert_array_equal(gas.column("temp"), store[store[:, 12] == 0, 8])
    np.testing.assert_array_equal(star.column("tform"), store[store[:, 12] == 2, 13])
    np.testing.assert_array_equal(dark.column("eps"), store[store[:, 12] == 1, 9])
    with pytest.raises(KeyError):
        dark.column("rho")                          # a gas column
    with pytest.raises(IndexError):
        gas.take("x", [NG])
    assert gas.column_dtype("x") == np.dtype("f8")


def test_rows_of_an_unknown_type_belong_to_no_family(store, tmp_path):
    store[:5, 12] = 7
    snap = hs.open_snapshot(descriptor(tmp_path))
    assert sum(snap.families().values()) == len(store) - 5 and snap.unknown == 5


# ── through the particle seam ────────────────────────────────────────────────

def test_the_seam_reads_a_family_like_any_other_component(store, tmp_path):
    path = descriptor(tmp_path)
    assert "hecuba" in COMPONENT_FORMATS
    ref = hs.hecuba_ref(path, "star")
    assert component_format(ref) == "hecuba"
    assert split_component(ref) == (path, "::hecuba-family=star")
    assert particle_dataset_path(path) == (hs.hecuba_ref(path, "gas"), "hecuba")
    assert particle_dataset_path(ref) == (ref, "hecuba")
    assert [c["num_rows"] for c in particle_components(ref)] == [NG, ND, NS]
    table = open_point_table(ref)
    assert table.num_rows == NS and table.names[:4] == ["mass", "x", "y", "z"]
    frame = particle_frame(ref)
    assert len(frame) == NS and "tform" in frame.columns
    meta = particle_metadata(ref)
    assert meta["snapshot"]["format"] == "hecuba" and meta["snapshot"]["alias"] == ALIAS
    assert meta["component"]["family"] == "star"
    assert scales(ref) == {}                        # the store states no unit
    assert has_component(path, "::hecuba-family=dark")
    assert particle_dataset_path(hs.hecuba_ref(path, "gas") + "x") is None
    # the file is not a descriptor by name: nothing is asked of the store
    other = tmp_path / "notes.txt"
    other.write_text(ALIAS)
    assert particle_dataset_path(str(other)) is None


def test_the_store_is_asked_once_and_an_identity_never_asks(store, tmp_path):
    path = descriptor(tmp_path)
    ref = hs.hecuba_ref(path, "gas")
    unopened = file_identity(ref)
    assert unopened.endswith("|gen=0") and FakeStorageDict.asked == []   # an identity never asks
    particle_frame(ref)
    particle_frame(hs.hecuba_ref(path, "dark"))
    assert FakeStorageDict.asked == [ALIAS]
    opened = file_identity(ref)
    assert opened != unopened and file_identity(ref) == opened
    (tmp_path / "run.hecuba").write_text(f"# changed\n{ALIAS}\n")
    assert file_identity(ref) != opened


def test_release_forgets_the_array_without_emptying_a_reader_and_reopening_fetches_again(
        store, tmp_path):
    import gc
    import weakref
    path = descriptor(tmp_path)
    snap = hs.open_snapshot(path)
    gas = snap.component("gas")                     # a renderer still drawing
    first = file_identity(hs.hecuba_ref(path, "gas"))
    assert hs.release(hs.hecuba_ref(path, "gas")) == store.nbytes
    assert not hs._STORES and gas.num_rows == NG and len(gas.column("x")) == NG
    again = hs.open_snapshot(path)
    assert again is not snap and FakeStorageDict.asked == [ALIAS, ALIAS]
    # a reopen that read newer data is another product
    assert file_identity(hs.hecuba_ref(path, "gas")) != first
    # nothing holds the first array once its reader is gone
    ref = weakref.ref(snap)
    del snap, gas
    gc.collect()
    assert ref() is None


def test_two_threads_opening_one_descriptor_keep_one_array(store, tmp_path):
    import threading
    path = descriptor(tmp_path)
    found = []
    barrier = threading.Barrier(4)

    def work():
        barrier.wait()
        found.append(hs.open_snapshot(path))

    threads = [threading.Thread(target=work) for _ in range(4)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    assert len(hs._STORES) == 1
    assert hs.open_snapshot(path) is next(iter(hs._STORES.values()))


def test_a_descriptor_whose_alias_is_another_formats_magic_word_is_still_a_store(store, tmp_path):
    FakeStorageDict.stores["rawPointsDesc"] = FakeStore(make_array())
    path = descriptor(tmp_path, "rawPointsDesc\n")
    assert classify_path(path)["opener"] == "catalogue"
    assert particle_dataset_path(path) == (hs.hecuba_ref(path, "gas"), "hecuba")


def test_closing_the_last_dataset_of_a_descriptor_releases_it(store, tmp_path):
    from app.sessions import release_particle_cache
    path = descriptor(tmp_path)
    gas, dark = ({"path": hs.hecuba_ref(path, s), "format": "hecuba"} for s in ("gas", "dark"))
    hs.open_snapshot(path)
    release_particle_cache(gas, [dark])                 # another family still open
    assert hs._STORES
    release_particle_cache(dark, [])
    assert not hs._STORES


# ── what goes wrong ──────────────────────────────────────────────────────────

def test_a_missing_client_is_said_in_a_message(tmp_path, monkeypatch):
    # the real importer: this environment has no Hecuba
    import importlib.util
    if importlib.util.find_spec("hecuba") is not None:      # pragma: no cover
        pytest.skip("the Hecuba client is installed here")
    hs._STORES.clear()
    with pytest.raises(ValueError, match="Hecuba Python client"):
        hs.open_snapshot(descriptor(tmp_path))
    v = classify_path(descriptor(tmp_path))
    assert (v["kind"], v["opener"]) == ("particles", "unsupported")
    assert "Hecuba Python client" in v["detail"]


@pytest.mark.parametrize("array, message", [
    (np.zeros((4, 5)), "14 columns"),
    (np.zeros(14), "14 columns"),
    (np.array([["a"] * 14] * 3), "not numbers"),
])
def test_an_array_that_is_not_the_layout_is_refused(store, tmp_path, array, message):
    FakeStorageDict.stores[ALIAS] = FakeStore(array)
    with pytest.raises(ValueError, match=message):
        hs.open_snapshot(descriptor(tmp_path))


def test_an_unknown_alias_an_empty_dict_and_no_particles_are_refused(store, tmp_path):
    with pytest.raises(ValueError, match="no readable dict"):
        hs.open_snapshot(descriptor(tmp_path, "nothing.here"))
    FakeStorageDict.stores["empty"] = type("E", (), {"items": lambda self: iter(())})()
    with pytest.raises(ValueError, match="holds no item"):
        hs.open_snapshot(descriptor(tmp_path, "empty", "e.hecuba"))
    nothing = make_array()
    nothing[:, 12] = 9
    FakeStorageDict.stores["odd"] = FakeStore(nothing)
    with pytest.raises(ValueError, match="no gas, dark"):
        hs.hecuba_dataset_path(descriptor(tmp_path, "odd", "o.hecuba"))


def test_a_connection_failure_is_reported_as_the_stores(tmp_path, monkeypatch):
    import builtins
    real = builtins.__import__

    def refuse(name, *a, **k):
        if name.startswith("hecuba"):
            raise ConnectionError("no host available")
        return real(name, *a, **k)

    monkeypatch.setattr(builtins, "__import__", refuse)
    with pytest.raises(ValueError, match="could not reach its store"):
        hs._storage_dict_class()


# ── classify and routes ──────────────────────────────────────────────────────

def test_classify_names_the_store_and_its_families(store, tmp_path):
    path = descriptor(tmp_path)
    v = classify_path(path)
    assert (v["kind"], v["opener"], v["confident"]) == ("particles", "catalogue", True)
    assert v["open_path"] == hs.hecuba_ref(path, "gas")
    assert [c["name"] for c in v["components"]] == ["gas", "dark matter", "stars"]
    assert ALIAS in v["detail"]
    # a one-line text file of another name is a text file, not a store
    other = tmp_path / "alias.txt"
    other.write_text(ALIAS + "\n")
    assert classify_path(other)["kind"] != "particles"


async def _post(client, headers, route, body):
    return (await client.post(route, json=body, headers=headers)).json()


@pytest.mark.asyncio
async def test_a_family_opens_through_the_particle_routes(client, auth_headers, store, tmp_path):
    path = descriptor(tmp_path)
    v = await _post(client, auth_headers, "/v1/files/classify", {"path": path})
    assert v["valid"] and v["opener"] == "catalogue" and len(v["components"]) == 3
    cat = await _post(client, auth_headers, "/v1/catalogue/open", {"path": path, "format": "csv"})
    assert cat["valid"], cat["error"]
    assert (cat["format"], cat["num_rows"]) == ("hecuba", NG)
    assert "rho" in [f["name"] for f in cat["fields"]]
    star = await _post(client, auth_headers, "/v1/catalogue/open",
                       {"path": hs.hecuba_ref(path, "star"), "format": "hecuba"})
    assert star["valid"] and star["num_rows"] == NS
    headers = {**auth_headers, "X-Visivo-Session": star["session_id"]}
    s = await client.post("/v1/points/sample_bin", headers=headers,
                          json={"dataset_id": star["dataset_id"], "max_points": 30, "x": "x",
                                "y": "y", "z": "z", "color_field": "mass"})
    assert s.status_code == 200 and len(s.content) > 0
    closed = await client.delete(f"/v1/datasets/{star['dataset_id']}", headers=headers)
    assert closed.json()["closed"]


# ── a client that hangs, exits or fails again and again (review of #727) ─────

@pytest.fixture(autouse=True)
def _forget_failures(monkeypatch):
    hs._FAILURES.clear()
    hs._INFLIGHT.clear()
    monkeypatch.setenv("VISIVO_HECUBA_TIMEOUT", "0.3")
    yield
    hs._FAILURES.clear()
    hs._INFLIGHT.clear()


def test_a_client_that_ends_the_process_at_import_is_a_message_not_an_exit(monkeypatch):
    def exits():
        raise SystemExit(2)

    monkeypatch.setattr(hs, "_import_client", exits)
    with pytest.raises(ValueError, match="could not reach its store.*SystemExit"):
        hs._storage_dict_class()


def test_a_keyboard_interrupt_is_not_swallowed_as_a_store_failure(monkeypatch):
    def interrupted():
        raise KeyboardInterrupt

    monkeypatch.setattr(hs, "_import_client", interrupted)
    with pytest.raises(KeyboardInterrupt):
        hs._storage_dict_class()


def test_an_import_that_never_returns_is_a_timeout_message_and_is_not_retried(monkeypatch):
    import threading
    import time
    calls, gate = [], threading.Event()

    def hangs():
        calls.append(1)
        gate.wait(10)

    monkeypatch.setattr(hs, "_import_client", hangs)
    t0 = time.monotonic()
    with pytest.raises(ValueError, match="did not answer within 0.3 s"):
        hs._storage_dict_class()
    assert time.monotonic() - t0 < 3
    with pytest.raises(ValueError, match="did not answer"):       # remembered: no second wait
        hs._storage_dict_class()
    assert len(calls) == 1
    gate.set()


def test_a_failed_import_is_remembered_for_a_while_then_tried_again(monkeypatch):
    import time
    calls = []

    def fails():
        calls.append(1)
        raise ImportError("no hecuba")

    monkeypatch.setattr(hs, "_import_client", fails)
    monkeypatch.setenv("VISIVO_HECUBA_RETRY_SECONDS", "0.2")
    for _ in range(3):
        with pytest.raises(ValueError, match="Hecuba Python client"):
            hs._storage_dict_class()
    assert len(calls) == 1
    time.sleep(0.3)
    with pytest.raises(ValueError):
        hs._storage_dict_class()
    assert len(calls) == 2


def test_a_store_that_does_not_answer_is_a_timeout_and_the_failure_is_remembered(
        store, tmp_path, monkeypatch):
    import threading
    gate = threading.Event()

    class Hangs:
        asked = 0

        @classmethod
        def get_by_alias(cls, alias):
            cls.asked += 1
            gate.wait(10)

    monkeypatch.setattr(hs, "_storage_dict_class", lambda: Hangs)
    path = descriptor(tmp_path)
    for _ in range(3):
        with pytest.raises(ValueError, match="did not answer within"):
            hs.open_snapshot(path)
    assert Hangs.asked == 1
    gate.set()


def test_classify_does_not_wait_again_for_a_store_that_failed(store, tmp_path):
    FakeStorageDict.stores = {}
    path = descriptor(tmp_path)
    for _ in range(3):
        v = classify_path(path)
        assert v["opener"] == "unsupported" and "no readable dict" in v["detail"]
    assert len(FakeStorageDict.asked) == 1


def test_threads_opening_one_descriptor_share_one_fetch(store, tmp_path):
    import threading
    import time
    path = descriptor(tmp_path)
    real = FakeStorageDict.get_by_alias.__func__

    def slow(cls, alias):
        time.sleep(0.2)
        return real(cls, alias)

    FakeStorageDict.get_by_alias = classmethod(slow)
    try:
        found, barrier = [], threading.Barrier(4)

        def work():
            barrier.wait()
            found.append(hs.open_snapshot(path))

        threads = [threading.Thread(target=work) for _ in range(4)]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
    finally:
        FakeStorageDict.get_by_alias = classmethod(real)
    assert FakeStorageDict.asked == [ALIAS]                   # one fetch, not four
    assert len({id(s) for s in found}) == 1 and hs._INFLIGHT == {}


def test_a_failed_fetch_reaches_every_thread_that_waited_for_it(store, tmp_path):
    import threading
    FakeStorageDict.stores = {}
    path = descriptor(tmp_path)
    errors, barrier = [], threading.Barrier(3)

    def work():
        barrier.wait()
        try:
            hs.open_snapshot(path)
        except ValueError as exc:
            errors.append(str(exc))

    threads = [threading.Thread(target=work) for _ in range(3)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    assert len(errors) == 3 and all("no readable dict" in e for e in errors)
    assert hs._INFLIGHT == {}
