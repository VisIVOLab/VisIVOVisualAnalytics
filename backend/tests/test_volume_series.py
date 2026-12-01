"""A simulation's volumes as a series of outputs, for the cube window's timeline
(issue #586): a PLUTO run by its dbl.out with the simulation time of each
output, any other volume by the number in its name."""
from __future__ import annotations

import importlib.util
from pathlib import Path

import numpy as np
import pytest

from app import pluto_source as ps
from app.volume_series import volume_series

_GEN = Path(__file__).resolve().parents[1] / "scripts" / "generate_demo_data.py"


def _generator():
    spec = importlib.util.spec_from_file_location("generate_demo_data", _GEN)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


write_pluto = _generator().write_pluto
SHAPE = (3, 4, 5)


def _run(folder: Path, numbers, *, mode="single_file", precision="dbl", omit=None):
    """A run with one output per number, time 10 * number; ``omit``: {number:
    variable names whose file is not written}."""
    fields = {"rho": np.ones(SHAPE), "prs": np.full(SHAPE, 2.0)}
    first = None
    for k, number in enumerate(numbers):
        path = write_pluto(folder, fields, mode=mode, precision=precision, index=number,
                           time=10.0 * number, step=100 * number, append=k > 0,
                           omit=tuple((omit or {}).get(number, ())))
        first = first or path
    return folder


def _ref(folder: Path, number: int, var="rho", ext="dbl", stem="data") -> str:
    return ps.pluto_ref(folder / f"{stem}.{number:04d}.{ext}", var)


def test_a_pluto_run_is_its_outputs_with_their_simulation_time(tmp_path):
    _run(tmp_path, [61, 62, 63, 65])          # 64 was never written
    series = volume_series(_ref(tmp_path, 62))
    assert series["kind"] == "pluto"
    assert series["numbers"] == [61, 62, 63, 65]
    assert series["times"] == pytest.approx([610.0, 620.0, 630.0, 650.0])
    assert series["time_unit"] == "code"
    assert (series["index"], series["count"]) == (1, 4)
    # Each member is the same variable of that output.
    assert series["paths"] == [_ref(tmp_path, n) for n in (61, 62, 63, 65)]


def test_the_variable_is_kept_on_every_member(tmp_path):
    _run(tmp_path, [0, 1, 2])
    series = volume_series(_ref(tmp_path, 1, "prs"))
    assert [ps.split_ref(p)[1] for p in series["paths"]] == ["prs"] * 3


def test_outputs_whose_file_for_the_variable_is_missing_are_left_out(tmp_path):
    # A run copied one variable at a time: output 1 has no rho.
    _run(tmp_path, [0, 1, 2], mode="multiple_files", omit={1: ("rho",)})
    series = volume_series(_ref(tmp_path, 2, stem="rho"))
    assert series["numbers"] == [0, 2]
    assert series["index"] == 1
    # The other variable still has all three.
    assert volume_series(_ref(tmp_path, 2, "prs", stem="prs"))["numbers"] == [0, 1, 2]


def test_flt_runs_and_restarts(tmp_path):
    _run(tmp_path, [0, 1, 2], precision="flt")
    # A restart wrote output 2 again: the last line is the one that counts.
    with open(tmp_path / "flt.out", "a") as fh:
        fh.write("2 9.900000e+02 1.0e-3 500 single_file little rho prs\n")
    series = volume_series(_ref(tmp_path, 0, ext="flt"))
    assert series["numbers"] == [0, 1, 2]
    assert series["times"][2] == pytest.approx(990.0)


def test_a_run_of_one_output_is_a_series_of_one(tmp_path):
    _run(tmp_path, [7])
    series = volume_series(_ref(tmp_path, 7))
    assert (series["count"], series["index"], series["numbers"]) == (1, 0, [7])


def test_a_member_the_data_roots_refuse_is_left_out(tmp_path):
    _run(tmp_path, [0, 1, 2])
    refused = str(tmp_path / "data.0001.dbl")
    series = volume_series(_ref(tmp_path, 0), allowed=lambda p: p != refused)
    assert series["numbers"] == [0, 2]


def test_other_volumes_step_by_the_number_in_their_name(tmp_path):
    for n in (1, 2, 10):
        (tmp_path / f"snap_{n:03d}.bin").write_bytes(b"x")
    (tmp_path / "other_001.bin").write_bytes(b"x")
    ref = str(tmp_path / "snap_002.bin") + "::vbt-field=1::vbt-order=little"
    series = volume_series(ref)
    assert series["kind"] == "files"
    assert series["numbers"] == [1, 2, 10]
    assert series["times"] == [None, None, None]
    assert series["paths"][0] == str(tmp_path / "snap_001.bin") + "::vbt-field=1::vbt-order=little"
    assert series["index"] == 1


def test_a_file_without_a_number_is_a_series_of_one(tmp_path):
    (tmp_path / "cube.fits").write_bytes(b"x")
    series = volume_series(str(tmp_path / "cube.fits"))
    assert (series["count"], series["numbers"]) == (1, [0])


@pytest.mark.asyncio
async def test_the_route_answers_for_an_open_output(client, auth_headers, tmp_path):
    _run(tmp_path, [0, 1, 2, 3])
    resp = await client.post("/v1/datasets/open", json={"path": str(tmp_path / "data.0002.dbl")},
                             headers=auth_headers)
    body = resp.json()
    assert body["valid"], body.get("error")
    headers = {**auth_headers, "X-Visivo-Session": body["session_id"]}
    resp = await client.post("/v1/volumes/series", json={"dataset_id": body["dataset_id"]},
                             headers=headers)
    assert resp.status_code == 200
    series = resp.json()
    assert series["valid"] and series["count"] == 4 and series["index"] == 2
    assert series["times"] == pytest.approx([0.0, 10.0, 20.0, 30.0])
    # The member's reference opens as a dataset of that output.
    resp = await client.post("/v1/datasets/open", json={"path": series["paths"][3]},
                             headers=headers)
    assert resp.json()["valid"]
    # An unknown dataset is a 404.
    resp = await client.post("/v1/volumes/series", json={"dataset_id": "ds_nope"}, headers=headers)
    assert resp.status_code == 404


@pytest.mark.asyncio
async def test_a_stepped_output_is_closed_and_leaves_one_dataset_open(client, auth_headers, tmp_path):
    # What the client does at each step: open the next output, then close the one
    # it replaced. The run must not keep one registered dataset per output.
    _run(tmp_path, [0, 1, 2, 3])
    first = (await client.post("/v1/datasets/open", json={"path": str(tmp_path / "data.0000.dbl")},
                               headers=auth_headers)).json()
    headers = {**auth_headers, "X-Visivo-Session": first["session_id"]}
    current = first["dataset_id"]
    for n in (1, 2, 3):
        nxt = (await client.post("/v1/datasets/open",
                                 json={"path": str(tmp_path / f"data.{n:04d}.dbl")},
                                 headers=headers)).json()
        assert nxt["valid"], nxt.get("error")
        closed = (await client.delete(f"/v1/datasets/{current}", headers=headers)).json()
        assert closed["closed"] is True
        # The closed output is gone from the session; the new one answers.
        gone = await client.post("/v1/volumes/series", json={"dataset_id": current}, headers=headers)
        assert gone.status_code == 404
        current = nxt["dataset_id"]
    live = await client.post("/v1/volumes/series", json={"dataset_id": current}, headers=headers)
    assert live.status_code == 200 and live.json()["index"] == 3
    # Closing it twice is not an error.
    again = (await client.delete(f"/v1/datasets/{first['dataset_id']}", headers=headers)).json()
    assert again["closed"] is False
