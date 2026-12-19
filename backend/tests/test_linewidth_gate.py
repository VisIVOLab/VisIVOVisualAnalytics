"""The line-width map's gate, blanking, units and the baseline's output (issue #998).

Synthetic cubes only: a disc of identical Gaussian lines in Gaussian noise, with
a width known to the last digit, so the numbers are checked against a truth.
"""
from __future__ import annotations

import base64

import numpy as np
import pytest
from astropy.io import fits

from app.compute import worker_linewidth
from app.compute.spectral import linewidth_notes

C_KMS = 299792.458
FWHM_KMS = 28.26            # sigma 12 km/s
SIGMA_KMS = FWHM_KMS / 2.3548


def _disc_cube(path, *, peak=5.0, noise=1.0, nchan=80, dv_kms=5.0, size=40, radius=10,
               velocity_unit="m/s", seed=7):
    """A disc of identical Gaussian lines (centre mid-band) in white noise."""
    rng = np.random.default_rng(seed)
    v = (np.arange(nchan) - nchan / 2) * dv_kms
    line = peak * np.exp(-0.5 * (v / SIGMA_KMS) ** 2)
    yy, xx = np.mgrid[:size, :size]
    disc = (xx - size / 2) ** 2 + (yy - size / 2) ** 2 <= radius ** 2
    data = rng.normal(0.0, noise, (nchan, size, size))
    data[:, disc] += line[:, None]
    hdr = fits.Header()
    hdr["CTYPE1"], hdr["CRVAL1"], hdr["CRPIX1"], hdr["CDELT1"] = "RA---SIN", 150.0, size / 2, -0.001
    hdr["CTYPE2"], hdr["CRVAL2"], hdr["CRPIX2"], hdr["CDELT2"] = "DEC--SIN", 2.0, size / 2, 0.001
    scale = 1000.0 if velocity_unit == "m/s" else 1.0
    hdr["CTYPE3"], hdr["CUNIT3"] = "VOPT", velocity_unit
    hdr["CRVAL3"], hdr["CRPIX3"], hdr["CDELT3"] = v[0] * scale, 1.0, dv_kms * scale
    hdr["BUNIT"] = "Jy/beam"
    fits.PrimaryHDU(data.astype(np.float32), header=hdr).writeto(path, overwrite=True)
    return disc


def _maps(result):
    h, w = result["height"], result["width"]
    f = np.frombuffer(base64.b64decode(result["fwhm_base64"]), dtype=np.float32).reshape(h, w)
    e = np.frombuffer(base64.b64decode(result["ew_base64"]), dtype=np.float32).reshape(h, w)
    return f, e


@pytest.fixture()
def disc(tmp_path):
    path = tmp_path / "disc.fits"
    return str(path), _disc_cube(path)


def test_gate_keeps_the_disc_and_no_noise_in_km_s(disc):
    path, mask = disc
    r = worker_linewidth(path, 0, 79, False, 0.0)
    fwhm, _ = _maps(r)
    assert r["fwhm_unit"] == "km/s" and r["ew_unit"] == "km/s"   # a m/s axis, reported in km/s
    kept = np.isfinite(fwhm)
    assert np.count_nonzero(kept & ~mask) <= 2
    assert np.count_nonzero(kept & mask) >= 0.97 * np.count_nonzero(mask)
    assert np.nanmedian(fwhm[mask]) == pytest.approx(FWHM_KMS, rel=0.03)
    # Every kept width is inside the band: more than a channel, at most the range.
    assert np.nanmin(fwhm) > 5.0 and np.nanmax(fwhm) <= 80 * 5.0


def test_a_narrow_channel_range_around_the_line_still_keeps_the_disc(disc):
    """The noise comes from every channel, not from the range: a range that holds
    little but the line must not make the line its own noise."""
    path, mask = disc
    r = worker_linewidth(path, 25, 54, False, 0.0)   # about 6 sigma wide
    fwhm, _ = _maps(r)
    kept = np.isfinite(fwhm)
    assert np.count_nonzero(kept & mask) >= 0.9 * np.count_nonzero(mask)
    assert np.count_nonzero(kept & ~mask) <= 2


def test_a_km_s_axis_is_taken_as_it_is(tmp_path):
    path = tmp_path / "disc_kms.fits"
    mask = _disc_cube(path, velocity_unit="km/s")
    r = worker_linewidth(str(path), 0, 79, False, 0.0)
    fwhm, _ = _maps(r)
    assert r["fwhm_unit"] == "km/s"
    assert np.nanmedian(fwhm[mask]) == pytest.approx(FWHM_KMS, rel=0.03)


def test_the_threshold_mask_no_longer_rejects_a_bright_disc(tmp_path):
    """The noise of the gate comes from the unmasked cube: clipping first made it
    so small that a bright source failed its own gate (2.3 % of an S/N-25 disc)."""
    path = tmp_path / "bright.fits"
    mask = _disc_cube(path, peak=25.0)
    for fast in (False, True):
        r = worker_linewidth(str(path), 0, 79, True, 3.0, fast=fast)
        fwhm, _ = _maps(r)
        kept = np.isfinite(fwhm)
        assert np.count_nonzero(kept & mask) >= 0.95 * np.count_nonzero(mask), fast
        assert np.count_nonzero(kept & ~mask) <= 2, fast


def test_blank_counts_name_each_reason(tmp_path):
    path = tmp_path / "reasons.fits"
    _disc_cube(path, size=40)
    v = (np.arange(80) - 40) * 5.0
    with fits.open(path, mode="update") as hdul:
        d = hdul[0].data
        d[40, 2, 2] = 60.0                 # a one-channel spike: narrower than a channel
        d[:, 3, 30] = 20.0 * np.exp(-0.5 * (v / 80.0) ** 2)   # FWHM 188 km/s
    # Whole band: the spike has no usable Gaussian width (the fit fails or the
    # width is under a channel), and it is counted under one of those reasons.
    r = worker_linewidth(str(path), 0, 79, False, 0.0)
    fwhm, ew = _maps(r)
    assert not np.isfinite(fwhm[2, 2])
    spike = r["blanked"]["fwhm"]
    assert spike["fit_failed"] + spike["width_out_of_range"] >= 1
    for key in ("fwhm", "ew"):
        assert set(r["blanked"][key]) == {"below_snr", "fit_failed", "width_out_of_range"}
    assert r["blanked"]["fwhm"]["below_snr"] >= 1000       # the noise pixels
    # A 30-channel range (150 km/s) is narrower than that broad line.
    narrow = worker_linewidth(str(path), 25, 54, False, 0.0)
    nf, _ = _maps(narrow)
    assert not np.isfinite(nf[3, 30])
    assert narrow["blanked"]["fwhm"]["width_out_of_range"] >= 1
    text = " ".join(r["warnings"])
    assert "below S/N 5" in text and "fit failed" in text and "width out of range" in text


def test_equivalent_width_is_blank_on_noise(disc):
    path, mask = disc
    for fast in (False, True):
        r = worker_linewidth(path, 0, 79, False, 0.0, fast=fast)
        _, ew = _maps(r)
        assert np.count_nonzero(np.isfinite(ew) & ~mask) <= 2, fast
        assert np.count_nonzero(np.isfinite(ew) & mask) >= 0.95 * np.count_nonzero(mask), fast


def test_the_fast_path_warns_it_is_biased_without_a_mask(disc):
    path, _ = disc
    unmasked = worker_linewidth(path, 0, 79, False, 0.0, fast=True)
    assert any("biased" in w for w in unmasked["warnings"])
    masked = worker_linewidth(path, 0, 79, True, 3.0, fast=True)
    assert not any("biased" in w for w in masked["warnings"])
    assert not any("biased" in w for w in worker_linewidth(path, 0, 79, False, 0.0)["warnings"])


def test_a_frequency_axis_uses_the_optical_velocity_of_the_app(tmp_path):
    """The width follows the app's (optical) velocity axis, not c*dnu/nu0 (radio),
    which is smaller by (1+z)^2 = 1.21 at z = 0.1."""
    rest, z, nchan, size = 1.420405752e9, 0.1, 80, 24
    nu_c = rest / (1 + z)
    dnu = -nu_c * 10.0 / C_KMS                         # ~12 km/s per channel, descending
    nu = nu_c + (np.arange(nchan) - nchan / 2) * dnu
    vopt = C_KMS * (rest - nu) / nu
    sigma = 100.0 / 2.3548
    line = 6.0 * np.exp(-0.5 * ((vopt - vopt[nchan // 2]) / sigma) ** 2)
    rng = np.random.default_rng(3)
    data = rng.normal(0.0, 1.0, (nchan, size, size))
    yy, xx = np.mgrid[:size, :size]
    disc = (xx - size / 2) ** 2 + (yy - size / 2) ** 2 <= 6 ** 2
    data[:, disc] += line[:, None]
    hdr = fits.Header()
    hdr["CTYPE1"], hdr["CRVAL1"], hdr["CRPIX1"], hdr["CDELT1"] = "RA---SIN", 150.0, size / 2, -0.001
    hdr["CTYPE2"], hdr["CRVAL2"], hdr["CRPIX2"], hdr["CDELT2"] = "DEC--SIN", 2.0, size / 2, 0.001
    hdr["CTYPE3"], hdr["CUNIT3"] = "FREQ", "Hz"
    hdr["CRVAL3"], hdr["CRPIX3"], hdr["CDELT3"] = nu[0], 1.0, dnu
    hdr["RESTFRQ"] = rest
    path = tmp_path / "freq.fits"
    fits.PrimaryHDU(data.astype(np.float32), header=hdr).writeto(path)
    r = worker_linewidth(str(path), 0, nchan - 1, False, 0.0)
    fwhm, _ = _maps(r)
    assert r["fwhm_unit"] == "km/s"
    median = np.nanmedian(fwhm[disc])
    assert median == pytest.approx(100.0, rel=0.05)
    assert abs(median - 100.0 / 1.21) > 8.0                  # not the radio width


def test_a_frequency_axis_without_a_rest_frequency_stays_in_hz(tmp_path):
    path = tmp_path / "nofreq.fits"
    nchan, size = 40, 12
    rng = np.random.default_rng(5)
    data = rng.normal(0.0, 1.0, (nchan, size, size))
    data[:, 4:8, 4:8] += 8.0 * np.exp(-0.5 * ((np.arange(nchan) - 20) / 3.0) ** 2)[:, None, None]
    hdr = fits.Header()
    for ax, (t, c) in enumerate((("RA---SIN", 150.0), ("DEC--SIN", 2.0)), 1):
        hdr[f"CTYPE{ax}"], hdr[f"CRVAL{ax}"], hdr[f"CRPIX{ax}"] = t, c, size / 2
        hdr[f"CDELT{ax}"] = (-1 if ax == 1 else 1) * 0.001
    hdr["CTYPE3"], hdr["CUNIT3"], hdr["CRVAL3"], hdr["CRPIX3"], hdr["CDELT3"] = (
        "FREQ", "Hz", 1.4e9, 1.0, 1.0e4)
    fits.PrimaryHDU(data.astype(np.float32), header=hdr).writeto(path)
    r = worker_linewidth(str(path), 0, nchan - 1, False, 0.0)
    assert r["fwhm_unit"] == "Hz"
    assert any("no rest frequency" in w for w in r["warnings"])


def test_notes_are_one_ascii_line_per_map():
    notes = linewidth_notes(
        {"fwhm": {"below_snr": 10, "fit_failed": 2, "width_out_of_range": 3},
         "ew": {"below_snr": 10, "fit_failed": 0, "width_out_of_range": 1}},
        fast=False, mask_enabled=False, snr_cutoff=5.0)
    assert notes[0] == ("FWHM: 15 pixels blanked: 10 below S/N 5; 2: fit failed; "
                        "3: width out of range (1 channel to the selected range).")
    assert all(n.isascii() for n in notes)


# ── The baseline cube goes to Workspace Exports (issue #998) ──────────────────

@pytest.mark.asyncio
async def test_baseline_is_written_to_workspace_exports(client, opened_cube, _isolated_exports):
    """The subtracted cube lands in the exports directory under a readable name, not
    in the temp folder. The same run again replaces that file; another run gets the
    next number."""
    from pathlib import Path

    from astropy.io import fits

    stem = Path((await _dataset_path(client, opened_cube))).name.split(".")[0]
    body = {"session_id": opened_cube["session_id"], "dataset_id": opened_cube["dataset_id"],
            "channel_start": 0, "channel_end": 31, "poly_order": 1, "method": "polynomial",
            "line_free_channels": [[0, 10], [22, 31]]}
    url = f"/v1/spectral/baseline/{opened_cube['session_id']}/{opened_cube['dataset_id']}"
    first = (await client.post(url, json=body, headers=opened_cube["headers"])).json()
    assert first["valid"], first.get("error")
    one = Path(first["output_path"])
    assert one.parent == _isolated_exports
    assert one.name == f"{stem}_baseline_poly1_1.fits"
    assert "temporary" not in (first["warning"] or "").lower()
    stamp = fits.getheader(one)["VSBLKEY"]

    # The identical run again: the same file, replaced, and no second one.
    again = (await client.post(url, json=body, headers=opened_cube["headers"])).json()
    assert again["valid"], again.get("error")
    assert Path(again["output_path"]) == one
    assert fits.getheader(one)["VSBLKEY"] == stamp
    assert sorted(p.name for p in _isolated_exports.iterdir() if p.is_file()) == [one.name]
    assert not list((_isolated_exports / ".partial").iterdir())      # nothing left half written

    # The same ranges written another way are the same run.
    flat = dict(body, line_free_channels=list(range(0, 11)) + list(range(22, 32)))
    assert Path((await client.post(url, json=flat, headers=opened_cube["headers"])).json()
                ["output_path"]) == one

    # Another channel range with the same fit and line-free channels is another run.
    ranged = (await client.post(url, json=dict(body, channel_end=29),
                                headers=opened_cube["headers"])).json()
    assert ranged["valid"], ranged.get("error")
    ranged_path = Path(ranged["output_path"])
    assert ranged_path != one and ranged_path.name == f"{stem}_baseline_poly1_2.fits"
    again_ranged = (await client.post(url, json=dict(body, channel_end=29),
                                      headers=opened_cube["headers"])).json()
    assert Path(again_ranged["output_path"]) == ranged_path

    # Other line-free channels, or another fit: another file.
    other = dict(body, line_free_channels=[[0, 9], [22, 31]])
    two = Path((await client.post(url, json=other, headers=opened_cube["headers"])).json()["output_path"])
    assert two.name == f"{stem}_baseline_poly1_3.fits"
    third = (await client.post(url, json=dict(body, poly_order=0, method="median"),
                               headers=opened_cube["headers"])).json()
    # One series per cube: the number names one result whatever its fit.
    assert Path(third["output_path"]).name == f"{stem}_baseline_median_4.fits"

    # A run that fails (no line-free channels) leaves no placeholder and keeps the others.
    before = sorted(p.name for p in _isolated_exports.iterdir() if p.is_file())
    bad = (await client.post(url, json=dict(body, line_free_channels=[]),
                             headers=opened_cube["headers"])).json()
    assert bad["valid"] is False
    assert sorted(p.name for p in _isolated_exports.iterdir() if p.is_file()) == before
    assert fits.getheader(one)["VSBLKEY"] == stamp

    # An identical run that fails keeps the file of the run before.
    import app.compute as compute

    def broken(*args, **kwargs):
        raise RuntimeError("the fit blew up")

    real = compute.worker_baseline
    compute.worker_baseline = broken
    try:
        failed = (await client.post(url, json=body, headers=opened_cube["headers"])).json()
    finally:
        compute.worker_baseline = real
    assert failed["valid"] is False
    assert fits.getheader(one)["VSBLKEY"] == stamp and one.stat().st_size > 0
    assert not list((_isolated_exports / ".partial").iterdir())


async def _dataset_path(client, opened_cube) -> str:
    listed = await client.get(f"/v1/sessions/{opened_cube['session_id']}/datasets",
                              headers=opened_cube["headers"])
    for d in listed.json()["datasets"]:
        if d["dataset_id"] == opened_cube["dataset_id"]:
            return d["path"]
    raise AssertionError("the opened cube is not listed")


def test_numbered_workspace_names_are_one_series_per_cube(_isolated_exports):
    from app.dependencies import make_numbered_workspace_path

    reserved = make_numbered_workspace_path("cube", "baseline", "poly1", reserve=True)
    assert reserved.is_file() and reserved.name == "cube_baseline_poly1_1.fits"
    # Another fit continues the series; another cube starts its own.
    assert make_numbered_workspace_path("cube", "baseline", "median").name == "cube_baseline_median_2.fits"
    assert make_numbered_workspace_path("other", "baseline", "poly1").name == "other_baseline_poly1_1.fits"
    # A glob character in the name is just a character.
    (_isolated_exports / "a[1]_baseline_poly1_1.fits").touch()
    assert make_numbered_workspace_path("a[1]", "baseline", "poly1").name == "a[1]_baseline_poly1_2.fits"
    assert make_numbered_workspace_path("a1", "baseline", "poly1").name == "a1_baseline_poly1_1.fits"


def test_the_start_up_sweep_removes_only_stale_partial_files(_isolated_exports):
    import os
    import time

    from app.dependencies import sweep_partial_exports

    folder = _isolated_exports / ".partial"
    folder.mkdir()
    old, fresh = folder / "old.fits", folder / "fresh.fits"
    old.write_bytes(b"x")
    fresh.write_bytes(b"x")
    stale = time.time() - 7200
    os.utime(old, (stale, stale))
    assert sweep_partial_exports() == 1
    assert not old.exists() and fresh.exists()


def test_a_gaussian_fit_works_on_a_descending_axis(tmp_path):
    path = tmp_path / "down.fits"
    mask = _disc_cube(path)
    with fits.open(path, mode="update") as hdul:   # the same cube, the axis running the other way
        hdul[0].data = hdul[0].data[::-1].copy()
        hdul[0].header["CDELT3"] = -hdul[0].header["CDELT3"]
        hdul[0].header["CRVAL3"] = -hdul[0].header["CRVAL3"] - 79 * hdul[0].header["CDELT3"] * -1
    r = worker_linewidth(str(path), 0, 79, False, 0.0)
    fwhm, _ = _maps(r)
    assert np.nanmedian(fwhm[mask]) == pytest.approx(FWHM_KMS, rel=0.05)


@pytest.mark.asyncio
async def test_a_rename_that_fails_never_costs_the_old_file(client, opened_cube, _isolated_exports,
                                                            monkeypatch):
    """Windows refuses to replace a file another process has open. The identical run
    then keeps the old file (same content), another run takes the next number."""
    import os
    from pathlib import Path

    body = {"session_id": opened_cube["session_id"], "dataset_id": opened_cube["dataset_id"],
            "channel_start": 0, "channel_end": 31, "poly_order": 1, "method": "polynomial",
            "line_free_channels": [[0, 10], [22, 31]]}
    url = f"/v1/spectral/baseline/{opened_cube['session_id']}/{opened_cube['dataset_id']}"
    first = (await client.post(url, json=body, headers=opened_cube["headers"])).json()
    one = Path(first["output_path"])
    before = one.read_bytes()

    real = os.replace
    calls = []

    def refusing(src, dst):
        calls.append(dst)
        raise PermissionError("in use")

    monkeypatch.setattr(os, "replace", refusing)
    same = (await client.post(url, json=body, headers=opened_cube["headers"])).json()
    assert same["valid"] and Path(same["output_path"]) == one and not calls   # nothing to replace
    assert one.read_bytes() == before

    other = dict(body, line_free_channels=[[0, 9], [22, 31]])
    refused = (await client.post(url, json=other, headers=opened_cube["headers"])).json()
    assert refused["valid"] is False                       # the fallback fails too, cleanly
    monkeypatch.setattr(os, "replace", real)
    assert one.read_bytes() == before
    assert sorted(p.name for p in _isolated_exports.iterdir() if p.is_file()) == [one.name]
    assert not list((_isolated_exports / ".partial").iterdir())

    # Fails once, then works: the result takes the next number, the old file stays.
    state = {"n": 0}

    def once(src, dst):
        state["n"] += 1
        if state["n"] == 1:
            raise PermissionError("in use")
        return real(src, dst)

    monkeypatch.setattr(os, "replace", once)
    moved = (await client.post(url, json=other, headers=opened_cube["headers"])).json()
    assert moved["valid"], moved.get("error")
    assert Path(moved["output_path"]).name.endswith("_baseline_poly1_3.fits")
    assert one.read_bytes() == before
    assert sorted(p.name for p in _isolated_exports.iterdir() if p.is_file()) == sorted(
        [one.name, Path(moved["output_path"]).name])
