"""A snapshot's components in the headset (issue #662): the desktop's layer
set rides the hub's ``show``, the app launch and a pairing code to the VR page,
bounded in shape and size, and the page gets the composed picture's colour
tables for its layers (synthetic layer sets only)."""
from __future__ import annotations

import pytest
from pydantic import ValidationError

LAYER_SET = {
    "version": 1, "gamma": 1.0,
    "layers": [
        {"name": "Gas", "reference": "/d/snap_010.hdf5::gadget-type=0", "kind": "particles",
         "colormap": "afmhot", "intensity": 1.0, "visible": True},
        {"name": "Dark matter", "reference": "/d/snap_010.hdf5::gadget-type=1",
         "colormap": [[0, 0, 0, 0], [0.5, 0.18, 0.26, 0.5], [1, 0.82, 0.88, 1]]},
        {"name": "Black holes", "reference": "/d/snap_010.hdf5::gadget-type=5", "kind": "markers"},
    ],
}


async def _session_with_page(client, auth_headers):
    r = await client.post("/v1/sessions/new", json={}, headers=auth_headers)
    h = {**auth_headers, "X-Visivo-Session": r.json()["session_id"]}
    r = await client.post("/v1/vr/headset/hello",
                          json={"client": "page-1", "transport": "pair", "label": "Quest"}, headers=h)
    assert r.status_code == 200, r.text
    return h


@pytest.mark.asyncio
async def test_the_hub_show_and_the_launch_carry_the_layer_set(client, auth_headers):
    h = await _session_with_page(client, auth_headers)
    show = {"type": "show", "dataset_id": "snap_1", "path": LAYER_SET["layers"][0]["reference"],
            "kind": "points", "layers": LAYER_SET}
    r = await client.post("/v1/vr/headset/command", json=show, headers=h)
    assert r.status_code == 200, r.text
    cmds = (await client.get("/v1/vr/headset/commands", params={"client": "page-1"},
                             headers=h)).json()["commands"]
    assert cmds[-1]["layers"] == LAYER_SET
    # A show without one is as before: no key at all.
    r = await client.post("/v1/vr/headset/command", json={**show, "layers": None}, headers=h)
    cmds = (await client.get("/v1/vr/headset/commands", params={"client": "page-1"},
                             headers=h)).json()["commands"]
    assert "layers" not in cmds[-1]
    cube = {"dataset_id": "snap_1", "path": show["path"], "kind": "points", "layers": LAYER_SET}
    r = await client.post("/v1/vr/launch", json={"cube": cube}, headers=h)
    assert r.status_code == 200, r.text
    out = (await client.post("/v1/vr/launch/exchange", json={"ticket": r.json()["ticket"]})).json()
    assert out["cube"]["layers"] == LAYER_SET
    # A cube's launch carries no layers key (the records stay as they were).
    r = await client.post("/v1/vr/launch", json={"cube": {"dataset_id": "c", "path": "/d/c.fits"}}, headers=h)
    out = (await client.post("/v1/vr/launch/exchange", json={"ticket": r.json()["ticket"]})).json()
    assert "layers" not in out["cube"]


@pytest.mark.asyncio
@pytest.mark.parametrize("bad", [
    {"layers": []},
    {"layers": [{"name": "no reference"}]},
    {"layers": [{"reference": f"s::gadget-type={i % 6}"} for i in range(17)]},
    {"layers": [{"reference": "s::gadget-type=0", "colormap": "x" * 40000}]},
    # Under 32 Ki characters but over 32 KiB as UTF-8, as it travels.
    {"layers": [{"reference": "s::gadget-type=0", "name": "é" * 20000}]},
    {"version": 1},
])
async def test_a_malformed_or_oversized_layer_set_is_refused(client, auth_headers, bad):
    h = await _session_with_page(client, auth_headers)
    r = await client.post("/v1/vr/headset/command", json={
        "type": "show", "dataset_id": "snap_1", "path": "/d/s::gadget-type=0", "kind": "points", "layers": bad},
        headers=h)
    assert r.status_code == 422, r.text


def test_a_pairing_code_carries_the_layer_set_as_text():
    import json

    from app.routers.vr_pair import MAX_LAYERS_CHARS, MAX_PARAM_CHARS, PairRequest
    text = json.dumps(LAYER_SET, separators=(",", ":"))
    padded = json.dumps({**LAYER_SET, "pad": "x" * (MAX_PARAM_CHARS + 10)})
    assert len(padded) > MAX_PARAM_CHARS
    req = PairRequest(session="s1", dataset="d1", path="/d/snap", kind="points", layers=padded)
    assert req.params()["layers"] == padded
    assert PairRequest(session="s1", layers=text).params()["layers"] == text
    with pytest.raises(ValidationError):
        PairRequest(session="s1", layers="x" * (MAX_LAYERS_CHARS + 1))
    # The same check as the launch and the hub's show: parsed, counted, and
    # sized in UTF-8 bytes, so a code never opens a set refused elsewhere.
    seventeen = json.dumps({"layers": [{"reference": f"s::gadget-type={i % 6}"} for i in range(17)]})
    wide = json.dumps({"layers": [{"reference": "s::gadget-type=0", "name": "é" * 20000}]},
                      ensure_ascii=False)
    assert len(wide) < MAX_LAYERS_CHARS < len(wide.encode("utf-8"))
    for bad in (seventeen, wide, "not json", json.dumps({"layers": [{"name": "no reference"}]}), "[1, 2]"):
        with pytest.raises(ValidationError):
            PairRequest(session="s1", layers=bad)
    # Any other parameter keeps the old limit.
    with pytest.raises(ValidationError):
        PairRequest(session="s1", kind="x" * (MAX_PARAM_CHARS + 1))


@pytest.mark.asyncio
async def test_the_colour_tables_are_the_composed_pictures(client, auth_headers):
    pytest.importorskip("vtk")
    import numpy as np

    from app.particle_layers import colour_table
    maps = [LAYER_SET["layers"][0]["colormap"], LAYER_SET["layers"][1]["colormap"]]
    r = await client.post("/v1/particle_layers/colour_tables", json={"colormaps": maps}, headers=auth_headers)
    assert r.status_code == 200, r.text
    tables = r.json()["tables"]
    assert len(tables) == 2 and all(len(t) == 256 and len(t[0]) == 3 for t in tables)
    for got, cmap in zip(tables, maps):
        assert np.allclose(got, colour_table(cmap), atol=1e-4)
    # Control points interpolated: the middle one exactly at t = 0.5.
    assert np.allclose(tables[1][0], [0, 0, 0])
    assert np.allclose(tables[1][255], [0.82, 0.88, 1.0])
    bad = await client.post("/v1/particle_layers/colour_tables", json={"colormaps": [[[0, 1]]]},
                            headers=auth_headers)
    assert bad.status_code == 422
    noauth = await client.post("/v1/particle_layers/colour_tables", json={"colormaps": ["afmhot"]})
    assert noauth.status_code == 401
