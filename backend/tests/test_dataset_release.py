"""Closing datasets frees what a session holds (issue #683).

The desktop client closes each dataset a layer, field, product or window
opened (DELETE /v1/datasets/{id}). The measure it uses is the session's
dataset listing, so the contract tested here is that opening and closing a
number of datasets, opened by the open route and registered by the routes that
write a derived cube, brings that listing back to where it started, and that
closing twice is harmless.
"""
from __future__ import annotations

import pytest

N = 10


async def _listed(client, headers, session_id) -> set[str]:
    resp = await client.get(f"/v1/sessions/{session_id}/datasets", headers=headers)
    assert resp.status_code == 200, resp.text
    return {d["dataset_id"] for d in resp.json()["datasets"]}


@pytest.mark.asyncio
async def test_open_and_close_ten_datasets_leaves_the_listing_as_it_was(
        client, auth_headers, synthetic_fits_cube, synthetic_fits_image):
    new = await client.post("/v1/sessions/new", headers=auth_headers)
    assert new.status_code == 200, new.text
    session_id = new.json()["session_id"]
    headers = {**auth_headers, "X-Visivo-Session": session_id}

    first = await client.post("/v1/datasets/open", json={"path": str(synthetic_fits_cube)},
                              headers=headers)
    cube_id = first.json()["dataset_id"]
    before = await _listed(client, headers, session_id)
    assert before == {cube_id}

    opened = []
    for i in range(N):
        path = synthetic_fits_image if i % 2 else synthetic_fits_cube
        resp = await client.post("/v1/datasets/open", json={"path": str(path)}, headers=headers)
        assert resp.json()["valid"], resp.text
        opened.append(resp.json()["dataset_id"])
    # A derived cube, registered by the route that writes it (a masked cube is
    # what the lasso and the mask tool make): one more per box.
    derived = []
    for i in range(N):
        resp = await client.post("/v1/cube/mask", json={
            "dataset_id": cube_id, "x0": 0, "x1": 20 + i, "y0": 0, "y1": 20, "z0": 0, "z1": 10,
            "output_basename": f"release_test_{i}.fits"}, headers=headers)
        assert resp.status_code == 200, resp.text
        derived.append(resp.json()["new_dataset_id"])
    during = await _listed(client, headers, session_id)
    assert len(during) == len(before) + 2 * N

    for dataset_id in opened + derived:
        resp = await client.delete(f"/v1/datasets/{dataset_id}", headers=headers)
        assert resp.status_code == 200 and resp.json()["closed"] is True
    assert await _listed(client, headers, session_id) == before

    # The window that held the first one closes it last; a second close of any
    # of them (a retry, a window and a dialog both letting go) is not an error.
    again = await client.delete(f"/v1/datasets/{opened[0]}", headers=headers)
    assert again.status_code == 200 and again.json()["closed"] is False
    resp = await client.delete(f"/v1/datasets/{cube_id}", headers=headers)
    assert resp.json()["closed"] is True
    assert await _listed(client, headers, session_id) == set()
