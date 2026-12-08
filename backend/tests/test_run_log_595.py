"""Run logs of a Gadget simulation, plotted column against column (issue #595).

The logs are made here, in the layouts the code's source documents (the five
columns of ``sfr.txt``, the six of ``blackholes.txt``) with values of our own;
nothing of a real run is kept in the repository.

``VISIVO_RUN_LOG_SAMPLE`` may point at a log of a real run; the last test reads
it and checks that it parses, without asserting any number of it. It is
skipped when the variable is not set."""
from __future__ import annotations

import math
import os
import time
from pathlib import Path

import numpy as np
import pytest

from app import run_log as rl
from app.star_formation import CosmicClock

SAMPLE_ENV = "VISIVO_RUN_LOG_SAMPLE"
H = 0.7
PARAMETERS = """\
% parameter file of a made-up run
Omega0                   1.0
OmegaLambda              0.0
HubbleParam              0.7
ComovingIntegrationOn    1
UnitLength_in_cm         3.085678e21
UnitMass_in_g            1.989e43
UnitVelocity_in_cm_per_s 1.0e5
"""
ONE_YEAR_S = 365.25 * 86400.0
#: One code time unit (kpc / (km/s)) in years, and a code mass unit (1e10 Msun/h) in Msun.
TIME_YR = 3.085678e21 / 1.0e5 / ONE_YEAR_S
MASS_MSUN = 1.989e43 / 1.989e33 / H


def sfr_line(a: float, k: int) -> str:
    """One line in the layout of sfr.txt: time, stars formed, SFR (Msun/yr) twice, stars."""
    return f"{a:g} {0.001 * k:g} {2.0 * k:g} {1.5 * k:g} {0.5 * k:g}\n"


def write_sfr(folder: Path, steps: int = 10, params: bool = True, name: str = "sfr.txt") -> Path:
    folder.mkdir(parents=True, exist_ok=True)
    if params:
        (folder / "parameters-usedvalues").write_text(PARAMETERS)
    path = folder / name
    path.write_text("".join(sfr_line(0.1 + 0.05 * k, k) for k in range(steps)))
    return path


# ── Names ────────────────────────────────────────────────────────────────────

@pytest.mark.parametrize("name,key", [
    ("sfr.txt", "sfr"), ("SFR.TXT", "sfr"), ("sfr_1.txt", "sfr"), ("sfr", "sfr"),
    ("blackholes.txt", "blackholes"), ("blackholes_0.txt", "blackholes"),
    ("blackhole_details_0.txt", None), ("cpu.txt", None), ("sfr_catalogue.txt", None)])
def test_which_files_are_known_logs(name, key):
    assert rl.preset_key_for(name) == key


def test_a_table_is_not_taken_for_a_log_by_its_numbers_alone(tmp_path):
    table = tmp_path / "masses.txt"
    table.write_text("1 2 3\n4 5 6\n")
    assert not rl.looks_like_run_log(table, table.read_bytes())
    log = write_sfr(tmp_path / "run")
    assert rl.looks_like_run_log(log, log.read_bytes())
    words = tmp_path / "sfr.txt"
    words.write_text("hello world\n")
    assert not rl.looks_like_run_log(words, words.read_bytes())


# ── The layout ───────────────────────────────────────────────────────────────

def test_the_documented_layout_names_the_columns_of_sfr(tmp_path):
    layout = rl.head_layout(write_sfr(tmp_path))
    assert layout.source == "preset" and layout.preset == "sfr" and layout.ncols == 5
    assert [c.name for c in layout.columns] == [
        "time", "stars_formed", "sfr_gas", "sfr_formed", "stellar_mass"]


def test_the_header_of_the_file_wins_over_the_preset(tmp_path):
    path = tmp_path / "sfr.txt"
    path.write_text("# a b c\n# time x_one x_two\n1 2 3\n2 3 4\n")
    layout = rl.head_layout(path)
    assert layout.source == "header"
    assert [c.name for c in layout.columns] == ["time", "x_one", "x_two"]
    assert layout.columns[0].kind == "time" and layout.columns[1].kind == "value"


def test_names_given_by_the_user_win_and_must_fit(tmp_path):
    path = write_sfr(tmp_path)
    given = [rl.Col("t", "time"), rl.Col("a"), rl.Col("b"), rl.Col("c"), rl.Col("m", "mass")]
    layout = rl.head_layout(path, given)
    assert layout.source == "given" and layout.columns[4].kind == "mass"
    wrong = rl.head_layout(path, given[:3])
    assert wrong.source == "preset" and "do not fit" in wrong.note


def test_an_unknown_layout_gets_generic_names_and_says_so(tmp_path):
    path = tmp_path / "blackholes.txt"
    path.write_text("0.1 1 2 3 4 5 6 7\n0.2 1 2 3 4 5 6 7\n")
    layout = rl.head_layout(path)
    assert layout.source == "generic" and layout.ncols == 8
    assert layout.columns[0].name == "col1" and "name them once" in layout.note
    plain = tmp_path / "other.txt"
    plain.write_text("1 2\n3 4\n")
    assert rl.head_layout(plain).note == ""


def test_a_header_without_the_comment_sign_is_a_header(tmp_path):
    path = tmp_path / "run.log"
    path.write_text("time, sfr\n0.1, 3\n0.2, 4\n")
    layout = rl.head_layout(path)
    assert layout.source == "header" and [c.name for c in layout.columns] == ["time", "sfr"]
    chunk = rl.read_chunk(path, layout)
    assert chunk.rows.shape == (2, 2) and chunk.rows[1, 1] == 4.0


# ── Units ────────────────────────────────────────────────────────────────────

def answer(path: Path, **kw):
    layout = rl.head_layout(path, kw.pop("given", None))
    chunk = rl.read_chunk(path, layout, kw.pop("offset", 0), kw.pop("known", None))
    from app import gadget_snapshot as gs
    return rl.build_answer(path, chunk, layout, parameters=gs.parameter_file(path), **kw)


def test_the_time_is_a_scale_factor_and_redshift_and_cosmic_time_follow(tmp_path):
    a = answer(write_sfr(tmp_path))
    assert a.time_kind == "scale_factor"
    t = np.array(a.data["time"])
    z = np.array(a.data["redshift"])
    np.testing.assert_allclose(z, 1.0 / t - 1.0)
    # Einstein-de Sitter: t = 2/3 H0^-1 a^1.5, with H0^-1 = 9.7779 Gyr / h.
    expected = 2.0 / 3.0 * 9.7779 / H * t ** 1.5
    np.testing.assert_allclose(a.data["time_gyr"], expected, rtol=2e-4)
    clock = CosmicClock(1.0, 0.0, H, a_max=1.0)
    np.testing.assert_allclose(a.data["time_gyr"], clock.time_myr(t) / 1000.0, rtol=1e-9)
    names = [c["name"] for c in a.columns]
    assert names[-2:] == ["redshift", "time_gyr"]
    assert next(c for c in a.columns if c["name"] == "redshift")["derived"] is True


def test_masses_and_rates_go_to_solar_units(tmp_path):
    a = answer(write_sfr(tmp_path))
    # stellar_mass column is 0.5 k in code mass; k = 4 -> 2.0 code mass.
    assert a.data["stellar_mass"][4] == pytest.approx(2.0 * MASS_MSUN, rel=1e-4)
    assert next(c for c in a.columns if c["name"] == "stellar_mass")["unit"] == "Msun"
    # The SFR columns are Msun/yr already: untouched.
    assert a.data["sfr_gas"][4] == pytest.approx(8.0)
    raw = answer(tmp_path / "sfr.txt", physical=False)
    assert raw.data["stellar_mass"][4] == pytest.approx(2.0)
    assert next(c for c in raw.columns if c["name"] == "stellar_mass")["unit"] == "code mass"


def test_the_rate_of_the_black_hole_log_is_a_code_rate(tmp_path):
    folder = tmp_path / "bh"
    folder.mkdir()
    (folder / "parameters-usedvalues").write_text(PARAMETERS)
    path = folder / "blackholes.txt"
    path.write_text("0.5 3 1.0 0.02 2.0 0.05\n0.6 3 2.0 0.04 4.0 0.05\n")
    a = answer(path)
    assert a.layout.preset == "blackholes"
    assert a.data["bh_mass"] == [pytest.approx(MASS_MSUN), pytest.approx(2 * MASS_MSUN)]
    # code mass / code time -> Msun/yr: the 1/h cancels, so no h in the factor.
    factor = 1.989e43 / 1.989e33 / TIME_YR
    assert a.data["bh_mdot"][0] == pytest.approx(0.02 * factor, rel=1e-4)
    assert next(c for c in a.columns if c["name"] == "bh_mdot")["unit"] == "Msun/yr"
    assert {s["title"] for s in a.suggested} >= {"Black-hole mass against cosmic time"}


def test_a_run_that_is_not_cosmological_gets_a_time_in_gyr(tmp_path):
    folder = tmp_path / "iso"
    folder.mkdir()
    (folder / "parameters-usedvalues").write_text(
        PARAMETERS.replace("ComovingIntegrationOn    1", "ComovingIntegrationOn    0"))
    path = folder / "sfr.txt"
    path.write_text("".join(sfr_line(0.5 * k, k) for k in range(1, 6)))
    a = answer(path)
    assert a.time_kind == "code_time"
    assert "redshift" not in a.data
    # One code time unit (kpc / (km/s) / h) in Gyr.
    assert a.data["time_gyr"][1] == pytest.approx(1.0 * TIME_YR / H / 1e9, rel=1e-4)


def test_without_a_parameter_file_the_choice_is_said_and_can_be_overridden(tmp_path):
    path = write_sfr(tmp_path, params=False)
    a = answer(path)
    assert a.time_kind == "scale_factor" and "redshift" in a.data
    assert any("No parameter file" in n for n in a.notes)
    # No cosmology, no cosmic time: redshift only, and it is said.
    assert "time_gyr" not in a.data and any("No cosmic time" in n for n in a.notes)
    typed = answer(path, cosmology=(0.3, 0.7, 0.7))
    assert "time_gyr" in typed.data
    late = tmp_path / "sfr.txt"
    late.write_text("1.5 0 0 0 0\n2.5 0 0 0 0\n")
    assert answer(late).time_kind == "code_time"
    assert answer(path, time_kind="code_time").time_kind == "code_time"
    assert "redshift" not in answer(path, time_kind="none").data


def test_a_parameter_file_one_folder_up_is_found(tmp_path):
    (tmp_path / "parameters-usedvalues").write_text(PARAMETERS)
    path = write_sfr(tmp_path / "logs", params=False)
    assert "time_gyr" in answer(path).data


def test_suggested_plots_use_what_the_run_can_give(tmp_path):
    a = answer(write_sfr(tmp_path))
    first = a.suggested[0]
    assert first["x"] == "redshift" and first["y"] == ["sfr_gas"] and first["logy"] is True
    bare = answer(write_sfr(tmp_path / "x", params=False), time_kind="none")
    assert all(s["x"] == "time" for s in bare.suggested)


# ── Following a run ──────────────────────────────────────────────────────────

def test_only_the_new_lines_are_read_and_a_started_line_is_waited_for(tmp_path):
    path = write_sfr(tmp_path, steps=4)
    layout = rl.head_layout(path)
    first = rl.read_chunk(path, layout)
    assert first.rows.shape == (4, 5) and first.next_offset == path.stat().st_size
    with open(path, "a") as fh:
        fh.write(sfr_line(0.5, 4))
        fh.write("0.55 0.005 10.0 7")      # the code is part-way through this line
    second = rl.read_chunk(path, layout, first.next_offset, first.fingerprint, now=time.time())
    assert second.rows.shape == (1, 5) and second.rows[0, 0] == pytest.approx(0.5)
    assert second.waiting_bytes > 0 and not second.reset
    with open(path, "a") as fh:
        fh.write(" 4.5\n")
    third = rl.read_chunk(path, layout, second.next_offset, second.fingerprint)
    assert third.rows.shape == (1, 5) and third.rows[0, 4] == pytest.approx(4.5)
    assert third.waiting_bytes == 0
    nothing = rl.read_chunk(path, layout, third.next_offset, third.fingerprint)
    assert nothing.rows.shape == (0, 5) and nothing.next_offset == third.next_offset


def test_the_last_line_of_a_finished_file_without_newline_is_taken(tmp_path):
    path = write_sfr(tmp_path, steps=3)
    with open(path, "a") as fh:
        fh.write("0.9 0.01 1.0 2.0 3.0")
    layout = rl.head_layout(path)
    old = path.stat().st_mtime + 60.0
    done = rl.read_chunk(path, layout, now=old)
    assert done.rows.shape == (4, 5) and done.waiting_bytes == 0
    # Still being written (the file changed a moment ago): waited for.
    live = rl.read_chunk(path, layout, now=path.stat().st_mtime + 0.1)
    assert live.rows.shape == (3, 5) and live.waiting_bytes > 0
    # A short last line is never taken, however still the file is.
    path.write_text(path.read_text().rsplit("\n", 1)[0] + "\n0.9 0.01 1.0")
    short = rl.read_chunk(path, layout, now=old + 3600)
    assert short.rows.shape == (3, 5)


def test_a_replaced_file_is_read_again_from_its_start(tmp_path):
    path = write_sfr(tmp_path, steps=6)
    layout = rl.head_layout(path)
    first = rl.read_chunk(path, layout)
    # A rerun overwrites the log with a longer one that starts differently.
    path.write_text("".join(sfr_line(0.2 + 0.01 * k, 9 + k) for k in range(30)))
    again = rl.read_chunk(path, layout, first.next_offset, first.fingerprint)
    assert again.reset and again.rows.shape == (30, 5)
    # Shorter than the offset: also from the start, whatever the fingerprint.
    path.write_text(sfr_line(0.2, 1))
    short = rl.read_chunk(path, layout, again.next_offset, again.fingerprint)
    assert short.reset and short.rows.shape == (1, 5)


def test_a_grown_file_that_starts_the_same_is_not_a_reset(tmp_path):
    path = tmp_path / "sfr.txt"
    path.write_text(sfr_line(0.1, 1))                    # shorter than the fingerprint window
    layout = rl.head_layout(path)
    first = rl.read_chunk(path, layout)
    with open(path, "a") as fh:
        fh.write(sfr_line(0.2, 2))
    second = rl.read_chunk(path, layout, first.next_offset, first.fingerprint)
    assert not second.reset and second.rows.shape == (1, 5)


def test_a_comment_or_a_bad_line_in_the_middle_is_skipped_and_counted(tmp_path):
    path = write_sfr(tmp_path, steps=2)
    with open(path, "a") as fh:
        fh.write("# restart at step 2\n")
        fh.write("garbage here\n")
        fh.write("0.3 1 2\n")                              # not five columns
        fh.write(sfr_line(0.3, 3))
    layout = rl.head_layout(path)
    chunk = rl.read_chunk(path, layout)
    assert chunk.rows.shape == (3, 5) and chunk.skipped == 2


def test_a_long_log_is_thinned_and_keeps_its_last_line(tmp_path):
    path = write_sfr(tmp_path, steps=1000)
    layout = rl.head_layout(path)
    chunk = rl.read_chunk(path, layout, max_rows=100)
    assert chunk.stride == 10 and len(chunk.rows) <= 101
    assert chunk.rows[-1, 0] == pytest.approx(0.1 + 0.05 * 999)
    assert chunk.next_offset == path.stat().st_size


def test_nonfinite_values_become_null(tmp_path):
    path = tmp_path / "sfr.txt"
    path.write_text("0.5 0 nan 1 2\n0.6 0 inf 1 2\n")
    a = answer(path)
    assert a.data["sfr_gas"] == [None, None]


def test_an_empty_log_gives_no_rows_and_no_error(tmp_path):
    path = tmp_path / "sfr.txt"
    path.write_text("")
    layout = rl.head_layout(path)
    assert layout.ncols == 0
    chunk = rl.read_chunk(path, layout)
    assert chunk.rows.shape[0] == 0 and chunk.next_offset == 0


def test_a_nonfinite_time_gives_nulls_not_an_error(tmp_path):
    folder = tmp_path / "r"
    folder.mkdir()
    (folder / "parameters-usedvalues").write_text(PARAMETERS)
    path = folder / "sfr.txt"
    path.write_text("0.5 0 1 1 1\nnan 0 1 1 1\ninf 0 1 1 1\n0.6 0 1 1 1\n")
    a = answer(path)
    assert a.data["redshift"][0] == pytest.approx(1.0)
    assert a.data["redshift"][1] is None and a.data["time_gyr"][1] is None
    assert a.data["time_gyr"][3] is not None


def test_a_fingerprint_cannot_ask_for_more_than_it_covers(tmp_path):
    path = write_sfr(tmp_path, steps=4)
    layout = rl.head_layout(path)
    first = rl.read_chunk(path, layout)
    for bad in ("-1:abc", "99999999:abc", "x:y"):
        again = rl.read_chunk(path, layout, first.next_offset, bad)
        assert again.reset and again.rows.shape == (4, 5)


def test_a_new_file_of_the_same_start_is_another_file(tmp_path):
    path = write_sfr(tmp_path, steps=4)
    layout = rl.head_layout(path)
    first = rl.read_chunk(path, layout)
    # The run is restarted: the old log is moved away and a longer one with the same first
    # lines is written in its place (another inode).
    text = path.read_text()
    path.rename(tmp_path / "sfr.old")
    path.write_text(text + "".join(sfr_line(0.9 + 0.01 * k, 20 + k) for k in range(8)))
    again = rl.read_chunk(path, layout, first.next_offset, first.fingerprint)
    assert again.reset and again.rows.shape == (12, 5)


def test_a_row_taken_without_its_newline_is_read_again_when_the_line_is_finished(tmp_path):
    path = write_sfr(tmp_path, steps=3)
    with open(path, "a") as fh:
        fh.write("0.9 0.01 1.0 2.0 3")        # all five numbers, the last one unfinished
    layout = rl.head_layout(path)
    late = path.stat().st_mtime + 3600
    first = rl.read_chunk(path, layout, now=late)
    assert first.rows.shape == (4, 5) and first.rows[3, 4] == 3.0
    assert first.tentative_start == path.stat().st_size - len("0.9 0.01 1.0 2.0 3")
    # The writer finishes the number ("3" was the start of "30"): the caller asks again from
    # the start of that row and gets the finished line, not "0" skipped as a fragment.
    with open(path, "a") as fh:
        fh.write("0\n")
    again = rl.read_chunk(path, layout, first.tentative_start, first.fingerprint,
                          now=late)
    assert not again.reset and again.rows.shape == (1, 5)
    assert again.rows[0, 4] == 30.0 and again.tentative_start == -1
    assert again.next_offset == path.stat().st_size
    # Still unfinished at the next look: the same row again, still tentative.
    path.write_text(path.read_text()[:-3] + "3")
    same = rl.read_chunk(path, layout, first.tentative_start, first.fingerprint, now=late)
    assert same.rows.shape == (1, 5) and same.tentative_start == first.tentative_start


def test_a_tentative_row_inside_the_first_bytes_is_not_a_reset(tmp_path):
    path = tmp_path / "sfr.txt"
    path.write_text("0.5 0 1 1 1\n0.6 0 1 1 1")           # well inside the fingerprint window
    layout = rl.head_layout(path)
    late = path.stat().st_mtime + 3600
    first = rl.read_chunk(path, layout, now=late)
    assert first.rows.shape == (2, 5) and first.tentative_start == 12
    with open(path, "a") as fh:
        fh.write("5\n")
    again = rl.read_chunk(path, layout, first.tentative_start, first.fingerprint, now=late)
    assert not again.reset and again.rows.shape == (1, 5) and again.rows[0, 4] == 15.0


def test_an_isolated_run_keeps_its_initial_time_of_zero(tmp_path):
    folder = tmp_path / "iso"
    folder.mkdir()
    (folder / "parameters-usedvalues").write_text(
        PARAMETERS.replace("ComovingIntegrationOn    1", "ComovingIntegrationOn    0"))
    path = folder / "sfr.txt"
    path.write_text(sfr_line(0.0, 0) + sfr_line(1.0, 1))
    a = answer(path)
    assert a.data["time_gyr"][0] == 0.0
    assert a.data["time_gyr"][1] == pytest.approx(TIME_YR / H / 1e9, rel=1e-4)
    # A scale factor stays above zero: a = 0 has no redshift and no cosmic time.
    cosmo = tmp_path / "cosmo"
    cosmo.mkdir()
    (cosmo / "parameters-usedvalues").write_text(PARAMETERS)
    (cosmo / "sfr.txt").write_text(sfr_line(0.0, 0) + sfr_line(0.5, 1))
    c = answer(cosmo / "sfr.txt")
    assert c.data["redshift"][0] is None and c.data["time_gyr"][0] is None
    assert c.data["redshift"][1] == pytest.approx(1.0)


# ── The route and the classifier ─────────────────────────────────────────────

@pytest.mark.asyncio
async def test_the_route_follows_a_growing_log(client, auth_headers, tmp_path):
    path = write_sfr(tmp_path, steps=5)
    body = {"path": str(path)}
    first = (await client.post("/v1/simulations/run_log/read", json=body,
                               headers=auth_headers)).json()
    assert first["valid"] and first["n_rows"] == 5 and first["layout_source"] == "preset"
    assert first["preset"] == "sfr" and first["suggested"] and "redshift" in first["rows"]
    with open(path, "a") as fh:
        fh.write(sfr_line(0.9, 5))
    body.update(offset=first["next_offset"], fingerprint=first["fingerprint"],
                time_kind=first["time_kind"])
    second = (await client.post("/v1/simulations/run_log/read", json=body,
                                headers=auth_headers)).json()
    assert second["valid"] and second["n_rows"] == 1 and not second["reset"]
    assert second["rows"]["time"] == [pytest.approx(0.9)]
    named = (await client.post("/v1/simulations/run_log/read", headers=auth_headers, json={
        "path": str(path), "columns": [{"name": n, "kind": k} for n, k in (
            ("a", "time"), ("p", "value"), ("q", "value"), ("r", "value"), ("m", "mass"))]})).json()
    assert named["layout_source"] == "given" and "m" in named["rows"]
    missing = (await client.post("/v1/simulations/run_log/read", headers=auth_headers,
                                 json={"path": str(tmp_path / "nope.txt")})).json()
    assert missing["valid"] is False and "not there" in missing["error"]
    bad = await client.post("/v1/simulations/run_log/read", headers=auth_headers,
                            json={"path": str(path), "columns": [{"name": "x", "kind": "weird"}]})
    assert bad.status_code == 422


@pytest.mark.asyncio
async def test_a_path_outside_the_data_roots_is_refused(client, auth_headers, monkeypatch):
    from app.routers import run_logs

    def refuse(raw):
        raise PermissionError("Path is outside the backend's allowed data roots.")

    monkeypatch.setattr(run_logs, "_normalize_path", refuse)
    out = (await client.post("/v1/simulations/run_log/read", headers=auth_headers,
                             json={"path": "/etc/passwd"})).json()
    assert out["valid"] is False and "outside" in out["error"]


def test_the_classifier_offers_the_logs_by_name_and_leaves_tables_alone(tmp_path):
    from app.classify import classify_path

    log = write_sfr(tmp_path)
    verdict = classify_path(log)
    assert verdict["kind"] == "run_log" and verdict["opener"] == "run_log"
    table = tmp_path / "table.txt"
    table.write_text("1 2 3\n4 5 6\n")
    assert classify_path(table)["opener"] != "run_log"


# ── A real log, when there is one ───────────────────────────────────────────

@pytest.mark.skipif(not os.environ.get(SAMPLE_ENV), reason=f"{SAMPLE_ENV} is not set")
def test_a_real_log_parses_completely():
    path = Path(os.environ[SAMPLE_ENV])
    layout = rl.head_layout(path)
    assert layout.ncols >= 2
    chunk = rl.read_chunk(path, layout, max_rows=0)
    assert chunk.rows.shape[1] == layout.ncols and len(chunk.rows) > 0
    # Every line is a row or a comment: nothing is skipped on a log the code wrote.
    assert chunk.skipped == 0
    assert math.isfinite(float(np.nanmax(chunk.rows[:, 0])))
