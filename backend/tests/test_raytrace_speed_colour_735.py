"""Colour by Speed |v| in the ray-traced particle view (issue #735): the desktop client offers a
derived column the table does not have; the backend makes it from the velocity columns, as the
client's own colour mapping does, instead of drawing one colour."""
from __future__ import annotations

import numpy as np
import pytest

pytest.importorskip("numba")
pytest.importorskip("scipy")

from app import projected_units  # noqa: E402
from app.particle_raytrace import SPEED_FIELD, colour_values  # noqa: E402
from app.routers import particle_render as router  # noqa: E402

N = 400
RNG = np.random.default_rng(7)
POSITIONS = RNG.normal(0, 1, (3, N))
VELOCITY = RNG.normal(0, 150, (3, N))
TEMPERATURE = RNG.uniform(1, 2, (1, N))


def _vbt(tmp_path):
    cols = np.vstack([POSITIONS, TEMPERATURE, VELOCITY])   # X Y Z T VX VY VZ
    cols.astype("<f4").tofile(tmp_path / "p.bin")
    (tmp_path / "p.bin.head").write_text(f"float\n7\n{N}\nlittle\nX\nY\nZ\nT\nVX\nVY\nVZ\n")
    return {"kind": "catalogue", "format": "vbt", "path": str(tmp_path / "p.bin.head")}


def _speed():
    v = VELOCITY.astype("float32").astype("float64")   # as the table stores it
    return np.sqrt((v * v).sum(axis=0))


def test_speed_is_the_norm_of_the_velocity_columns():
    columns = {"VX": VELOCITY[0], "VY": VELOCITY[1], "VZ": VELOCITY[2]}
    rows = np.array([3, 0, 7])
    got = colour_values(columns, SPEED_FIELD, rows, ("VX", "VY", "VZ"))
    expect = np.sqrt(sum(columns[n][rows] ** 2 for n in ("VX", "VY", "VZ")))
    assert got.dtype == np.float64
    assert np.allclose(got, expect)


def test_a_real_column_named_speed_wins_and_missing_inputs_say_so():
    columns = {SPEED_FIELD: np.array([5.0, 6.0]), "VX": np.ones(2), "VY": np.ones(2),
               "VZ": np.ones(2)}
    assert list(colour_values(columns, SPEED_FIELD, np.array([1, 0]), ("VX", "VY", "VZ"))) \
        == [6.0, 5.0]
    with pytest.raises(ValueError, match="velocity columns"):
        colour_values({"T": np.ones(2)}, SPEED_FIELD, np.arange(2), None)
    with pytest.raises(ValueError, match="Unknown colour field"):
        colour_values({"T": np.ones(2)}, "nothing", np.arange(2), None)


def test_a_3d_view_coloured_by_speed_carries_the_speed_values(tmp_path):
    entry = _vbt(tmp_path)
    req = router.ParticleDataRequest(
        dataset_id="cat_1", colour_values=True, colour={"field": SPEED_FIELD},
        velocity=("VX", "VY", "VZ"))
    value = np.asarray(router._prepare(entry, req)["value"])
    assert value.dtype == np.float32
    assert len(value) == N and np.isfinite(value).all()
    # The same rows, in any order: the speed of each particle, not one grey.
    assert np.allclose(np.sort(value), np.sort(_speed()), rtol=1e-5)


def test_baked_colours_differ_across_the_speed_range(tmp_path):
    """Stills and movies take RGB: fast and slow particles do not share a colour."""
    entry = _vbt(tmp_path)
    req = router.ParticleDataRequest(
        dataset_id="cat_1", colour={"field": SPEED_FIELD, "lut": "Inferno"},
        velocity=("VX", "VY", "VZ"))
    colour = np.asarray(router._prepare(entry, req)["colour"])
    assert colour.shape == (N, 3)
    assert len(np.unique(colour.round(3), axis=0)) > 10


def test_the_speed_finds_the_tables_velocity_columns_when_the_client_names_none(tmp_path):
    entry = _vbt(tmp_path)
    req = router.ParticleDataRequest(dataset_id="cat_1", colour_values=True,
                                       colour={"field": SPEED_FIELD})
    assert np.allclose(np.sort(np.asarray(router._prepare(entry, req)["value"])),
                       np.sort(_speed()), rtol=1e-5)


def test_the_map_names_the_velocity_unit_for_the_speed():
    unit, factor = projected_units._value_unit(
        "colour", SPEED_FIELD, ("VX", "VY", "VZ"), {"VX": {"unit": "km/s", "factor": 1.0}}, {})
    assert (unit, factor) == ("km/s", 1.0)
    # A real column of that name keeps its own.
    unit, _ = projected_units._value_unit(
        "colour", SPEED_FIELD, ("VX", "VY", "VZ"),
        {SPEED_FIELD: {"unit": "m/s", "factor": 2.0}}, {})
    assert unit == "m/s"


def test_a_view_coloured_by_speed_is_prepared_apart_from_one_by_a_column():
    base = {"dataset_id": "cat_1", "colour_values": True}
    speed = router._particle_key_fields(router.ParticleDataRequest(
        colour={"field": SPEED_FIELD}, velocity=("VX", "VY", "VZ"), **base))
    column = router._particle_key_fields(router.ParticleDataRequest(
        colour={"field": "T"}, **base))
    assert speed != column
    assert tuple(speed["velocity"]) == ("VX", "VY", "VZ")
