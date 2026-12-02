"""VOTable BINARY and BINARY2 serializations through the catalogue path (issue
#553). astropy reads both, and the catalogue reader hands the file to it, so no
reader was added: these tests pin that the existing path opens them, with
their units, nulls and column types, and that the importer's XML table (also a
VOTable) is not mistaken for one."""
from __future__ import annotations

import numpy as np
import pytest
from astropy.table import Table

from app.classify import classify_path
from app.dependencies import _catalogue_load_dataframe

N = 25


def _table() -> Table:
    rng = np.random.default_rng(3)
    t = Table({"ra": rng.uniform(0, 360, N), "dec": rng.uniform(-30, 30, N),
               "flux": rng.lognormal(size=N).astype(np.float32),
               "id": np.arange(N, dtype=np.int64),
               "name": np.array([f"src{i}" for i in range(N)])})
    t["flux"] = np.ma.masked_array(t["flux"], mask=np.arange(N) == 4)    # a null
    t["flux"].unit = "Jy"
    return t


@pytest.mark.parametrize("serialization", ["tabledata", "binary", "binary2"])
def test_every_votable_serialization_reads_through_the_catalogue_reader(tmp_path, serialization):
    path = tmp_path / f"cat_{serialization}.vot"
    _table().write(path, format="votable", tabledata_format=serialization)
    if serialization != "tabledata":
        assert b"<STREAM" in path.read_bytes()          # the data is a base64 stream
    frame = _catalogue_load_dataframe(path, "votable")
    assert list(frame.columns) == ["ra", "dec", "flux", "id", "name"]
    assert len(frame) == N
    np.testing.assert_allclose(frame["ra"], _table()["ra"], rtol=1e-12)
    assert frame["id"].tolist() == list(range(N))
    assert np.isnan(frame["flux"].iloc[4]) and frame["flux"].notna().sum() == N - 1
    assert frame["name"].iloc[7] == "src7"
    assert frame.attrs["units"].get("flux") == "Jy"
    verdict = classify_path(path)
    assert (verdict["kind"], verdict["opener"]) == ("catalogue", "catalogue")


@pytest.mark.asyncio
@pytest.mark.parametrize("serialization", ["binary", "binary2"])
async def test_a_binary_votable_opens_through_the_catalogue_route(client, auth_headers, tmp_path,
                                                                  serialization):
    path = tmp_path / "cat.vot"
    _table().write(path, format="votable", tabledata_format=serialization)
    body = (await client.post("/v1/catalogue/open", json={"path": str(path), "format": "votable"},
                              headers=auth_headers)).json()
    assert body["valid"], body["error"]
    assert body["num_rows"] == N
    assert [f["name"] for f in body["fields"]] == ["ra", "dec", "flux", "id", "name"]
