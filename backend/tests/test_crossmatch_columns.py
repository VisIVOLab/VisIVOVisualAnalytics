"""Cross-match keeps every column of the catalogue's answer (issue #950).

A synthetic astropy Table stands in for the astroquery result: no network.
"""
from __future__ import annotations

import numpy as np
import pytest
from astropy.coordinates import SkyCoord
from astropy.table import MaskedColumn, Table
import astropy.units as u

from app.compute.astrometry import _attach_extra, _sources_from_table, simbad_extra_fields

CENTRE = SkyCoord(10.0, 20.0, unit="deg")


def _table() -> Table:
    t = Table()
    t["RAJ2000"] = [10.0, 10.001, 10.002]
    t["DEJ2000"] = [20.0, 20.001, 20.002]
    t["2MASS"] = ["A", "B", "C"]
    t["Jmag"] = MaskedColumn([12.5, 13.0, 14.0], mask=[False, True, False], unit="mag")
    t["Qflg"] = ["AAA", "AAU", "BBB"]
    t["e_Jmag"] = [0.02, np.nan, 0.05]
    return t


def _run(table, keep=None):
    cands = (("raj2000",), ("dej2000",), ("2mass",))
    out = _sources_from_table(
        table, CENTRE, ra_cands=cands[0], dec_cands=cands[1],
        name_cands=cands[2], catalogue_id="2MASS")
    if keep is not None:
        out = [s for s in out if s["name"] in keep]
    labels = _attach_extra(out, table, *cands)
    return out, labels


def test_every_other_column_is_kept_in_table_order_with_its_unit():
    sources, labels = _run(_table())
    assert labels == ["Jmag [mag]", "Qflg", "e_Jmag"]
    assert [s["name"] for s in sources] == ["A", "B", "C"]
    assert sources[0]["extra"] == ["12.5", "AAA", "0.02"]


def test_masked_and_nan_cells_are_empty_text():
    sources, _ = _run(_table())
    assert sources[1]["extra"] == ["", "AAU", ""]


def test_position_and_name_columns_are_not_repeated():
    _, labels = _run(_table())
    assert not any(label.lower().startswith(("raj2000", "dej2000", "2mass")) for label in labels)


def test_a_table_with_only_position_and_name_has_no_extra():
    t = _table()["RAJ2000", "DEJ2000", "2MASS"]
    sources, labels = _run(t)
    assert labels == []
    assert sources[0]["extra"] == []


def test_a_row_that_does_not_parse_does_not_shift_the_others():
    t = _table()
    t["RAJ2000"] = [10.0, np.nan, 10.002]
    sources, _ = _run(t)
    assert [s["name"] for s in sources] == ["A", "C"]
    assert sources[1]["extra"][1] == "BBB"


def test_only_the_kept_sources_get_their_columns_and_no_row_marker_is_left():
    sources, labels = _run(_table(), keep={"C"})
    assert [s["name"] for s in sources] == ["C"]
    assert sources[0]["extra"] == ["14", "BBB", "0.05"]
    assert "_row" not in sources[0]


def _simbad_output_options():
    """The list of output options SIMBAD offers, as astroquery ships it for its own tests."""
    import re
    from pathlib import Path
    import astroquery.simbad
    path = Path(astroquery.simbad.__file__).parent / "tests" / "data" / "simbad_output_options.xml"
    if not path.exists():
        pytest.skip("this astroquery does not ship its list of SIMBAD output options")
    text = path.read_text()
    return {name: kind for name, _, kind in re.findall(
        r"<TR>\s*<TD>(.*?)</TD>\s*<TD>(.*?)</TD>\s*<TD>(.*?)</TD>", text, re.S)}


def test_every_simbad_field_we_ask_for_exists_in_the_installed_astroquery():
    options = _simbad_output_options()
    for name in simbad_extra_fields():
        if name.startswith("flux("):
            pytest.skip("an astroquery older than 0.4.8: the old notation is its own")
        assert name in options, name
    # The magnitudes are filter names, the rest columns of the basic table.
    assert {options[n] for n in simbad_extra_fields() if n in "VBK"} == {"filter name"}
    assert options["rvz_redshift"] == "column of basic"


def test_the_flux_notation_follows_the_astroquery_version(monkeypatch):
    import astroquery
    monkeypatch.setattr(astroquery, "__version__", "0.4.7")
    assert "flux(V)" in simbad_extra_fields()
    monkeypatch.setattr(astroquery, "__version__", "0.4.11")
    assert simbad_extra_fields()[-3:] == ("V", "B", "K")


def test_a_column_that_cannot_be_written_leaves_the_positions_alone(synthetic_fits_image):
    from astropy.io import fits
    from astropy.wcs import WCS
    from unittest.mock import MagicMock, patch
    from app.compute.astrometry import worker_crossmatch

    header = fits.getheader(str(synthetic_fits_image))
    wcs = WCS(header).celestial
    ra, dec = wcs.all_pix2world([[header["NAXIS1"] / 2, header["NAXIS2"] / 2]], 0).T
    t = Table()
    t["RAJ2000"] = ra
    t["DEJ2000"] = dec
    t["2MASS"] = ["A"]

    def fake_vizier(host, row_limit):
        client = MagicMock()
        client.query_region.return_value = [t]
        return client

    with patch("app.compute.astrometry.vizier_client", fake_vizier), \
            patch("app.compute.astrometry._attach_extra", side_effect=TypeError("odd column")):
        result = worker_crossmatch(str(synthetic_fits_image), 600.0, "2MASS", 50)
    assert [s["name"] for s in result["sources"]] == ["A"]
    assert result["sources"][0]["extra"] == [] and result["extra_fields"] == []


def test_the_columns_stay_with_their_sources_through_the_sort_and_the_sub_sample(synthetic_fits_image):
    from astropy.io import fits
    from astropy.wcs import WCS
    from unittest.mock import MagicMock, patch
    from app.compute.astrometry import worker_crossmatch

    header = fits.getheader(str(synthetic_fits_image))
    wcs = WCS(header).celestial
    nx, ny = header["NAXIS1"], header["NAXIS2"]
    rng = np.random.default_rng(7)
    # 30 sources at shuffled distances from the centre, each named for its own row.
    xs = nx / 2 + rng.permutation(30) - 15
    ys = np.full(30, ny / 2)
    ra, dec = wcs.all_pix2world(np.column_stack([xs, ys]), 0).T
    t = Table()
    t["RAJ2000"] = ra
    t["DEJ2000"] = dec
    t["2MASS"] = [f"S{i}" for i in range(30)]
    t["Jmag"] = [float(i) for i in range(30)]

    def fake_vizier(host, row_limit):
        client = MagicMock()
        client.query_region.return_value = [t]
        return client

    with patch("app.compute.astrometry.vizier_client", fake_vizier):
        result = worker_crossmatch(str(synthetic_fits_image), 3600.0, "2MASS", 7)
    assert result["truncated"] and len(result["sources"]) == 7
    seps = [s["separation_arcsec"] for s in result["sources"]]
    assert seps == sorted(seps)
    for s in result["sources"]:
        assert s["extra"] == [f"{float(s['name'][1:]):.8g}"]
        assert "_row" not in s


def test_the_response_carries_the_columns_through_the_footprint_crop(synthetic_fits_image):
    from astropy.io import fits
    from astropy.wcs import WCS
    from unittest.mock import MagicMock, patch
    from app.compute.astrometry import worker_crossmatch

    header = fits.getheader(str(synthetic_fits_image))
    wcs = WCS(header).celestial
    ny, nx = header["NAXIS2"], header["NAXIS1"]
    ra, dec = wcs.all_pix2world([[nx / 2, ny / 2], [nx / 2 + 1, ny / 2]], 0).T
    t = Table()
    t["RAJ2000"] = ra
    t["DEJ2000"] = dec
    t["2MASS"] = ["A", "B"]
    t["Jmag"] = MaskedColumn([11.0, 12.0], mask=[False, True], unit="mag")

    def fake_vizier(host, row_limit):
        client = MagicMock()
        client.query_region.return_value = [t]
        return client

    with patch("app.compute.astrometry.vizier_client", fake_vizier):
        result = worker_crossmatch(str(synthetic_fits_image), 600.0, "2MASS", 50)
    assert result["extra_fields"] == ["Jmag [mag]"]
    by_name = {s["name"]: s for s in result["sources"]}
    assert by_name["A"]["extra"] == ["11"]
    assert by_name["B"]["extra"] == [""]
