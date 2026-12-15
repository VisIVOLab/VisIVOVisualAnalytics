"""The archive's "no value" markers in a catalogue CSV (issue #857).

A VLKB band-merged table writes -9999 where a numeric cell has no value and the
word "missing" where a text one has none. Neither may reach a range, a colour
scale or a position; but -9999 in a POSITION column is a coordinate, not a gap.
Synthetic data only.
"""
import numpy as np
import pytest

from app.dependencies import (
    _catalogue_csv_metadata,
    _catalogue_load_dataframe,
)
from app.point_sample import sample_points
from app.point_table import table_from_frame


def _write(tmp_path, text):
    path = tmp_path / "bandmerged.csv"
    path.write_text(text)
    return path


# l/b are the positions; flux70 carries -9999; mass is numbers + "missing".
GALACTIC = """\
glonft,glatft,flux70,mass,name
10.0,0.1,1.5,3.0,a
10.1,0.2,-9999,missing,b
10.2,0.3,2.5,5.0,c
10.3,0.4,-9999.0,missing,missing
"""

# X/Y/Z cartesian: a source genuinely at x = -9999 must be kept.
CARTESIAN = """\
x,y,z,flux
-9999,1.0,2.0,4.0
3.0,4.0,5.0,-9999
6.0,7.0,8.0,6.0
"""


def test_minus_9999_in_a_value_column_is_nan(tmp_path):
    frame = _catalogue_load_dataframe(_write(tmp_path, GALACTIC), "csv")
    flux = frame["flux70"].to_numpy(dtype=float)
    assert np.isnan(flux[1]) and np.isnan(flux[3])
    assert flux[0] == 1.5 and flux[2] == 2.5


def test_a_column_of_numbers_and_missing_is_numeric(tmp_path):
    path = _write(tmp_path, GALACTIC)
    frame = _catalogue_load_dataframe(path, "csv")
    assert frame["mass"].dtype.kind == "f"
    assert np.isnan(frame["mass"].iloc[1])
    # ... and the metadata the desktop reads says so, so it can be coloured by.
    types = {f["name"]: f["type"] for f in _catalogue_csv_metadata(path)["fields"]}
    assert types["mass"] == "float"
    assert types["name"] == "string"
    # A text column keeps its text; only the word itself is dropped.
    assert frame["name"].iloc[0] == "a"
    assert frame["name"].isna().iloc[3]


def test_a_position_column_keeps_minus_9999(tmp_path):
    frame = _catalogue_load_dataframe(_write(tmp_path, CARTESIAN), "csv")
    assert frame["x"].iloc[0] == -9999          # a coordinate, kept
    assert np.isnan(frame["flux"].iloc[1])      # a value, masked


def test_the_colour_range_and_the_positions_ignore_the_markers(tmp_path):
    frame = _catalogue_load_dataframe(_write(tmp_path, CARTESIAN), "csv")
    table = table_from_frame(frame, {"system": "cartesian", "x": "x", "y": "y", "z": "z"})
    sample = sample_points(table, 100, colour_field="flux")
    # Without the mask the range would start at -9999.
    assert sample.data_range == (4.0, 6.0)
    # The row at x = -9999 is a real position and is drawn.
    assert sample.positions.shape[0] == 3

    frame = _catalogue_load_dataframe(_write(tmp_path, GALACTIC), "csv")
    table = table_from_frame(frame, {"system": "cartesian", "x": "glonft", "y": "glatft",
                                     "z": "flux70"})
    # flux70 used as a position: its two gaps are NaN, so those rows are not drawn.
    sample = sample_points(table, 100)
    assert sample.positions.shape[0] == 2


def test_a_file_without_markers_reads_as_before(tmp_path):
    path = _write(tmp_path, "x,y,z,v\n1,2,3,4\n5,6,7,8\n")
    frame = _catalogue_load_dataframe(path, "csv")
    assert frame["v"].dtype.kind == "i"   # untouched: no marker, no conversion
    assert frame["v"].tolist() == [4, 8]


# -- One row per source (issue #864) ------------------------------------------

# The band-merged view lists a source once per band detection: S1 twice (70 um on
# one row, 160 um on the other), S2 once, an unnamed row twice (never merged).
REPEATED = """\
designationft,glonft,glatft,flux70,flux160
S1,10.0,0.1,1.5,-9999
S2,10.5,0.2,2.0,3.0
S1,10.0,0.1,-9999,4.5
missing,11.0,0.3,1.0,1.0
missing,11.0,0.3,1.0,1.0
"""


def test_repeated_designations_become_one_row_per_source(tmp_path):
    frame = _catalogue_load_dataframe(_write(tmp_path, REPEATED), "csv")
    assert list(frame["designationft"].iloc[:2]) == ["S1", "S2"]       # first appearance orders
    assert len(frame) == 4                                             # S1, S2, two unnamed
    s1 = frame.iloc[0]
    assert s1["flux70"] == 1.5 and s1["flux160"] == 4.5                 # each band kept
    assert frame["designationft"].isna().sum() == 2                     # unnamed never merged


def test_the_merge_is_reported_and_absent_when_nothing_repeats(tmp_path):
    notes = _catalogue_csv_metadata(_write(tmp_path, REPEATED))["notes"]
    assert len(notes) == 1 and "2 rows repeat 1 sources" in notes[0]
    assert _catalogue_csv_metadata(_write(tmp_path, GALACTIC))["notes"] == []


def test_a_repeated_name_in_another_table_is_not_merged(tmp_path):
    # Epochs, lines or components of one object are separate rows, not duplicates.
    text = "designation,ra,dec,flux\nA,10,1,1.0\nA,10,1,2.0\nB,11,2,3.0\n"
    frame = _catalogue_load_dataframe(_write(tmp_path, text), "csv")
    assert len(frame) == 3
    assert _catalogue_csv_metadata(_write(tmp_path, text))["notes"] == []


def test_disagreeing_values_of_a_merged_source_are_named_in_the_note(tmp_path):
    text = ("designationft,glonft,glatft,flux70,flux160\n"
            "S1,10.0,0.1,1.5,-9999\nS1,10.2,0.1,-9999,4.5\nS2,10.5,0.2,2.0,3.0\n")
    notes = _catalogue_csv_metadata(_write(tmp_path, text))["notes"]
    assert len(notes) == 1 and "1 column had different values" in notes[0] and "glonft" in notes[0]
    # Band columns that only one row fills, and positions that agree, are not conflicts.
    clean = _catalogue_csv_metadata(_write(tmp_path, REPEATED))["notes"]
    assert "different values" not in clean[0]


def test_the_merge_takes_the_first_valid_position_not_a_marker(tmp_path):
    # The first row of S1 carries the archive's -9999 in its position (issue #922):
    # the source must sit where its second row says, longitude and latitude together.
    text = ("designationft,glonft,glatft,flux70\n"
            "S1,-9999,-9999,1.5\nS1,10.2,0.15,2.5\nS2,10.5,0.2,2.0\n")
    frame = _catalogue_load_dataframe(_write(tmp_path, text), "csv")
    s1 = frame[frame["designationft"] == "S1"].iloc[0]
    assert (s1["glonft"], s1["glatft"]) == (10.2, 0.15)
    assert s1["flux70"] == 1.5                       # the other columns still keep the first value
    assert len(frame) == 2


def test_a_pair_is_not_mixed_from_two_rows(tmp_path):
    # Longitude valid in the first row, latitude only in the second: the pair of
    # the second row, never longitude from one and latitude from the other.
    text = ("designationft,glonft,glatft\n"
            "S1,10.0,-9999\nS1,10.2,0.15\nS2,10.5,0.2\n")
    frame = _catalogue_load_dataframe(_write(tmp_path, text), "csv")
    s1 = frame[frame["designationft"] == "S1"].iloc[0]
    assert (s1["glonft"], s1["glatft"]) == (10.2, 0.15)


def test_a_source_with_no_valid_position_keeps_what_the_archive_wrote(tmp_path):
    text = "designationft,glonft,glatft\nS1,-9999,-9999\nS1,-9999,-9999\nS2,10.5,0.2\n"
    frame = _catalogue_load_dataframe(_write(tmp_path, text), "csv")
    s1 = frame[frame["designationft"] == "S1"].iloc[0]
    assert (s1["glonft"], s1["glatft"]) == (-9999, -9999)
    assert len(frame) == 2
