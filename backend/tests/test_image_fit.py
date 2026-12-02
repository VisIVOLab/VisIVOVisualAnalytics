"""Several Gaussian components fitted to a region of an image (issue #493).

The synthetic sources are convolved with a known beam: each is a Gaussian whose
covariance is the source's plus the beam's, with a flux in Jy. The fit has to
return that flux, the observed and deconvolved sizes and the position angle
within the errors it reports, and a point source has to deconvolve to a size
consistent with zero.
"""
from __future__ import annotations

import base64

import numpy as np
import pytest
from astropy.io import fits

from app.compute import worker_image_fit

PIX = 1.0                  # arcsec per pixel
BEAM = (6.0, 4.0, 30.0)    # arcsec, arcsec, degrees East of North
FWHM = 2.0 * np.sqrt(2.0 * np.log(2.0))
BEAM_AREA_PX = np.pi * BEAM[0] * BEAM[1] / (4.0 * np.log(2.0)) / PIX ** 2


def _cov(major_fwhm: float, minor_fwhm: float, pa_deg: float) -> np.ndarray:
    """Pixel-frame covariance of a Gaussian of these sky sizes on a north-up,
    east-left image: the major axis points at pixel angle 90 + PA degrees."""
    th = np.radians(90.0 + pa_deg)
    r = np.array([[np.cos(th), -np.sin(th)], [np.sin(th), np.cos(th)]])
    sig = np.diag([(major_fwhm / FWHM / PIX) ** 2, (minor_fwhm / FWHM / PIX) ** 2])
    return r @ sig @ r.T


def _source(shape, x0, y0, flux, intrinsic):
    """A source of ``flux`` Jy with the given intrinsic (major, minor, PA)
    sizes, as seen through the beam, in Jy/beam."""
    c = _cov(*intrinsic) + _cov(*BEAM)
    inv = np.linalg.inv(c)
    yy, xx = np.mgrid[0:shape[0], 0:shape[1]]
    dx, dy = xx - x0, yy - y0
    q = inv[0, 0] * dx * dx + 2 * inv[0, 1] * dx * dy + inv[1, 1] * dy * dy
    # Integral of exp(-q/2) is 2 pi sqrt(det C); the image integrates to
    # flux * beam area (Jy/beam * pixel).
    amp = flux * BEAM_AREA_PX / (2.0 * np.pi * np.sqrt(np.linalg.det(c)))
    return amp * np.exp(-0.5 * q), amp


def _write(tmp_path, array, name="img.fits", beam=True, bunit="Jy/beam"):
    h = fits.Header()
    h["CTYPE1"], h["CTYPE2"] = "RA---SIN", "DEC--SIN"
    h["CRVAL1"], h["CRVAL2"] = 150.0, 2.0
    h["CRPIX1"], h["CRPIX2"] = array.shape[1] / 2 + 0.5, array.shape[0] / 2 + 0.5
    h["CDELT1"], h["CDELT2"] = -PIX / 3600.0, PIX / 3600.0
    h["CUNIT1"] = h["CUNIT2"] = "deg"
    h["BUNIT"] = bunit
    if beam:
        h["BMAJ"], h["BMIN"], h["BPA"] = BEAM[0] / 3600.0, BEAM[1] / 3600.0, BEAM[2]
    path = tmp_path / name
    fits.PrimaryHDU(data=array.astype(np.float32), header=h).writeto(path)
    return str(path)


# A field with room around the sources: the noise is measured on the parts of
# the image that hold none.
FIELD = (420, 420)
OX, OY = 150, 150


def _two_sources(rng, noise=0.02):
    shape = FIELD
    a, amp_a = _source(shape, OX + 60.0, OY + 70.0, 1.0, (8.0, 5.0, 100.0))
    b, amp_b = _source(shape, OX + 100.0, OY + 85.0, 0.6, (5.0, 3.0, 20.0))
    return shape, a + b + rng.normal(0.0, noise, shape), (amp_a, amp_b)


def _box(x0, x1, y0, y1):
    return {"shape": "box", "frame": "image", "unit": "pix",
            "center": [(x0 + x1) / 2, (y0 + y1) / 2], "size": [x1 - x0 + 1, y1 - y0 + 1],
            "angle_deg": 0.0}


def _within(value, truth, err, n=3.5, floor=0.0):
    assert err is not None and err >= 0
    assert abs(value - truth) <= n * err + floor, (value, truth, err)


def test_two_sources_recovered_within_errors(tmp_path):
    rng = np.random.default_rng(7)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img)
    out = worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115), None, auto_components=2,
                           background="constant")
    comps = sorted(out["components"], key=lambda c: c["x"])
    assert len(comps) == 2 and out["converged"]
    assert out["error_method"] == "empirical"
    for comp, (x, y, flux, obs_major, obs_minor, pa, dec_major, dec_minor) in zip(comps, [
            (OX + 60.0, OY + 70.0, 1.0, None, None, 100.0, 8.0, 5.0),
            (OX + 100.0, OY + 85.0, 0.6, None, None, 20.0, 5.0, 3.0)]):
        _within(comp["x"], x, comp["x_err"], floor=0.05)
        _within(comp["y"], y, comp["y_err"], floor=0.05)
        _within(comp["integrated_flux"], flux, comp["integrated_flux_err"])
        # Observed sizes: the intrinsic and the beam added as covariances.
        c = _cov(dec_major, dec_minor, pa) + _cov(*BEAM)
        w, v = np.linalg.eigh(c)
        true_major, true_minor = FWHM * np.sqrt(w[1]), FWHM * np.sqrt(w[0])
        _within(comp["major_fwhm_arcsec"], true_major, comp["major_fwhm_err_arcsec"])
        _within(comp["minor_fwhm_arcsec"], true_minor, comp["minor_fwhm_err_arcsec"])
        obs_pa = float(np.degrees(np.arctan2(v[1, 1], v[0, 1])) - 90.0) % 180.0
        delta = (comp["pa_deg"] - obs_pa + 90.0) % 180.0 - 90.0
        assert abs(delta) <= 3.5 * comp["pa_err_deg"] + 0.5, (comp["pa_deg"], obs_pa)
        dec = comp["deconvolved"]
        assert dec["resolved"]
        _within(dec["major_arcsec"], dec_major, dec["major_err_arcsec"], n=3.5, floor=0.1)
        _within(dec["minor_arcsec"], dec_minor, dec["minor_err_arcsec"], n=3.5, floor=0.1)
    assert out["model"].shape == out["residual"].shape == (
        out["window"]["height"], out["window"]["width"])
    # The residual is noise: no source is left in it.
    assert float(np.nanstd(out["residual"])) < 0.05


def test_point_source_deconvolves_to_zero(tmp_path):
    rng = np.random.default_rng(11)
    shape = (300, 300)
    inside = 0
    for trial in range(6):
        src, _ = _source(shape, 150.3, 149.7, 0.8, (0.01, 0.01, 0.0))
        path = _write(tmp_path, src + rng.normal(0.0, 0.03, shape), name=f"pt{trial}.fits")
        out = worker_image_fit(path, None, _box(125, 175, 125, 175), None, auto_components=1)
        comp = out["components"][0]
        _within(comp["integrated_flux"], 0.8, comp["integrated_flux_err"])
        dec = comp["deconvolved"]
        # Zero is inside the error, or the data allow an upper limit above the
        # fitted size.
        assert dec["major_arcsec"] <= max(2.0 * dec["major_err_arcsec"], 0.5), dec
        assert dec["major_upper_arcsec"] >= dec["major_arcsec"]
        inside += int(dec["major_arcsec"] <= 2.0 * dec["major_err_arcsec"] + 1e-9)
    assert inside >= 5


def test_fixed_parameter_and_refit_from_previous(tmp_path):
    rng = np.random.default_rng(3)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img)
    first = worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115), None, auto_components=2,
                             background="plane", error_method="covariance")
    guess = []
    for c in first["components"]:
        guess.append({k: c[k] for k in ("x", "y", "peak", "major_fwhm_arcsec",
                                        "minor_fwhm_arcsec", "pa_deg")})
    guess[0]["fix_x"] = guess[0]["fix_y"] = True
    second = worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115), guess,
                              background=first["background"], error_method="covariance")
    assert second["error_method"] == "covariance"
    assert second["components"][0]["x"] == pytest.approx(guess[0]["x"], abs=1e-6)
    assert second["components"][0]["x_err"] == 0.0
    assert second["components"][1]["integrated_flux"] == pytest.approx(
        first["components"][1]["integrated_flux"], rel=0.05)
    assert second["background"]["kind"] == "plane" and "cx" in second["background"]


def test_a_fixed_width_stays_with_its_axis_when_the_axes_swap(tmp_path):
    """The widths are reported major first. A width held at 4 arcsec that the
    free one outgrows is the minor axis of the answer, and flagged as such, so a
    refit from the answer holds the same axis."""
    rng = np.random.default_rng(21)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img)
    region = _box(OX + 30, OX + 130, OY + 40, OY + 115)
    guess = {"x": OX + 60.0, "y": OY + 70.0, "major_fwhm_arcsec": 4.0,
             "minor_fwhm_arcsec": 3.0, "pa_deg": 100.0, "fix_major": True}
    first = worker_image_fit(path, None, region, [guess], error_method="covariance")
    c = first["components"][0]
    assert c["major_fwhm_arcsec"] > 6.0 and c["minor_fwhm_arcsec"] == pytest.approx(4.0, abs=1e-6)
    assert c["fixed"]["minor_fwhm_arcsec"] is True
    assert c["fixed"]["major_fwhm_arcsec"] is False
    assert c["minor_fwhm_err_arcsec"] == 0.0
    # Refit from the answer: the same axis stays at 4 arcsec.
    again = {k: c[k] for k in ("x", "y", "peak", "major_fwhm_arcsec", "minor_fwhm_arcsec",
                               "pa_deg")}
    again["fix_minor"] = True
    second = worker_image_fit(path, None, region, [again], error_method="covariance")
    s = second["components"][0]
    assert s["minor_fwhm_arcsec"] == pytest.approx(4.0, abs=1e-6)
    assert s["major_fwhm_arcsec"] == pytest.approx(c["major_fwhm_arcsec"], rel=0.02)
    # Given the other way round, the axes are put in order with their flags.
    swapped = {"x": OX + 60.0, "y": OY + 70.0, "major_fwhm_arcsec": 3.0,
               "minor_fwhm_arcsec": 9.0, "pa_deg": 10.0, "fix_major": True}
    third = worker_image_fit(path, None, region, [swapped], error_method="covariance")
    t = third["components"][0]
    assert t["fixed"]["minor_fwhm_arcsec"] is True and t["fixed"]["major_fwhm_arcsec"] is False
    assert t["minor_fwhm_arcsec"] == pytest.approx(3.0, abs=1e-6)


@pytest.mark.parametrize("bunit,flux_unit", [
    ("Jy/beam", "Jy"), ("JY/BEAM", "Jy"), ("Jy beam-1", "Jy"), ("JY BEAM-1", "Jy"),
    ("Jy/beam m/s", "Jy m/s"), ("JY/BEAM*KM/S", "JY*KM/S")])
def test_the_flux_unit_has_the_beam_taken_out_whatever_the_case(tmp_path, bunit, flux_unit):
    rng = np.random.default_rng(8)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img, name="u.fits", bunit=bunit)
    out = worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115), None,
                           auto_components=1, error_method="covariance")
    assert out["flux_unit"] == flux_unit
    assert out["components"][0]["integrated_flux_unit"] == flux_unit


def test_without_beam_there_is_no_deconvolution_and_flux_is_raw(tmp_path):
    rng = np.random.default_rng(5)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img, beam=False)
    out = worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115), None, auto_components=2,
                           error_method="covariance")
    assert out["beam"] is None
    assert all(c["deconvolved"] is None for c in out["components"])
    assert out["flux_unit"].endswith("pixel^2")


def test_world_position_and_ellipse_for_regions(tmp_path):
    rng = np.random.default_rng(9)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img)
    out = worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115), None, auto_components=2,
                           error_method="covariance")
    c = sorted(out["components"], key=lambda c: c["x"])[0]
    # Pixel (OX+60, OY+70) of an image whose reference pixel is 210.5 (1-based).
    dec_expected = 2.0 + (OY + 70.0 - 209.5) / 3600.0
    assert c["world"]["dec_deg"] == pytest.approx(dec_expected, abs=1.0 / 3600.0)
    assert c["world"]["frame"] == "icrs"
    e = c["ellipse"]
    assert e["center"] == [c["x"], c["y"]]
    assert e["semi_axes"][0] >= e["semi_axes"][1] > 0
    assert 0.0 <= e["angle_deg"] < 180.0


def test_refuses_what_it_cannot_fit(tmp_path):
    rng = np.random.default_rng(1)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img)
    with pytest.raises(ValueError, match="components"):
        worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115), None, auto_components=0)
    with pytest.raises(ValueError, match="fixed but has no value"):
        worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115),
                         [{"x": 60.0, "y": 70.0, "fix_peak": True}])
    with pytest.raises(ValueError, match="outside"):
        worker_image_fit(path, None, _box(500, 520, 500, 520), None, auto_components=1)
    with pytest.raises(ValueError, match="background"):
        worker_image_fit(path, None, _box(OX + 30, OX + 130, OY + 40, OY + 115), None, auto_components=1,
                         background="cubic")


def test_a_window_of_a_large_image_is_all_that_is_read(tmp_path, monkeypatch):
    """The plane selection is asked for the region (plus a noise margin), not the
    whole image."""
    rng = np.random.default_rng(2)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img)
    from app.compute import image_components as ic
    seen = {}
    real = ic._select_image_plane

    def spy(dataset, raw, channel, window=None):
        seen["window"] = window
        return real(dataset, raw, channel, window=window)

    monkeypatch.setattr(ic, "_select_image_plane", spy)
    worker_image_fit(path, None, _box(OX + 50, OX + 110, OY + 55, OY + 100), None, auto_components=1,
                     error_method="covariance")
    assert seen["window"] == (OX + 50, OX + 111, OY + 55, OY + 101)


@pytest.mark.asyncio
async def test_route_returns_components_and_products(client, auth_headers, tmp_path):
    rng = np.random.default_rng(4)
    shape, img, _ = _two_sources(rng)
    path = _write(tmp_path, img, name="route.fits")
    opened = await client.post("/v1/datasets/open", json={"path": path}, headers=auth_headers)
    data = opened.json()
    assert data["valid"], data
    headers = {**auth_headers, "X-Visivo-Session": data["session_id"]}
    resp = await client.post(
        f"/v1/photometry/image_fit/{data['dataset_id']}",
        json={"region": _box(OX + 30, OX + 130, OY + 40, OY + 115), "auto_components": 2,
              "background": "constant", "error_method": "covariance"},
        headers=headers)
    assert resp.status_code == 200, resp.text
    body = resp.json()
    assert body["valid"] and len(body["components"]) == 2
    win = body["window"]
    model = np.frombuffer(base64.b64decode(body["model_base64"]), dtype=np.float32)
    residual = np.frombuffer(base64.b64decode(body["residual_base64"]), dtype=np.float32)
    assert model.size == residual.size == win["width"] * win["height"]
    bad = await client.post(
        f"/v1/photometry/image_fit/{data['dataset_id']}",
        json={"region": _box(OX + 30, OX + 130, OY + 40, OY + 115)}, headers=headers)
    assert bad.status_code == 422


def _pegged_fit(tmp_path):
    """A ramp with noise and no source: one Gaussian has nothing to find, so
    its widths run to the largest the fit allows."""
    rng = np.random.default_rng(7)
    yy, xx = np.mgrid[0:120, 0:120]
    img = 50.0 + 0.8 * xx + 0.3 * yy + rng.normal(0.0, 2.0, (120, 120))
    path = _write(tmp_path, img, name="ramp.fits", beam=False)
    return worker_image_fit(path, None, None, [{"x": 60.0, "y": 60.0, "major_fwhm_arcsec": 20.0}],
                            background="none")


def test_a_parameter_on_a_fit_limit_has_no_error(tmp_path):
    """Refits that all stop on the same limit spread by nothing: the error must
    be absent, not 1e-13, and the component and the fit say why."""
    res = _pegged_fit(tmp_path)
    comp = res["components"][0]
    assert {"major", "minor"} <= set(comp["at_limit"])
    for key in ("x_err", "y_err", "peak_err", "integrated_flux_err", "major_fwhm_err_arcsec",
                "minor_fwhm_err_arcsec", "pa_err_deg", "position_err_arcsec"):
        assert comp[key] is None, key
    assert any("component 1" in n and "width at the fit limit" in n and "did not converge" in n
               for n in res["notes"]), res["notes"]


@pytest.mark.parametrize("sig_x,sig_y", [(2.0, 0.2), (0.2, 2.0)])
def test_the_limit_flag_names_the_axis_it_is_reported_as(tmp_path, sig_x, sig_y):
    """A line thinner than the narrowest width allowed is stuck on that limit
    whichever of the fit's two width slots holds it: the flag says "minor"."""
    yy, xx = np.mgrid[0:40, 0:40]
    img = 10.0 * np.exp(-0.5 * ((xx - 20) / sig_x) ** 2 - 0.5 * ((yy - 20) / sig_y) ** 2)
    path = _write(tmp_path, img, name="thin.fits", beam=False)
    res = worker_image_fit(path, None, None, [{"x": 20.0, "y": 20.0, "major_fwhm_arcsec": 3.0,
                                               "minor_fwhm_arcsec": 2.0, "pa_deg": 0.0}],
                           background="none", error_method="covariance")
    comp = res["components"][0]
    assert comp["at_limit"] == ["minor"]
    assert comp["major_fwhm_arcsec"] > comp["minor_fwhm_arcsec"]
    assert any("minor width at the fit limit" in n for n in res["notes"]), res["notes"]


def test_a_source_that_is_found_has_no_limit_flag(tmp_path):
    rng = np.random.default_rng(3)
    shape, img, _ = _two_sources(rng)
    res = worker_image_fit(_write(tmp_path, img), None,
                           _box(OX + 30, OX + 130, OY + 40, OY + 115), None, auto_components=2)
    for comp in res["components"]:
        assert comp["at_limit"] == []
        assert comp["x_err"] is not None and comp["peak_err"] is not None
    assert not any("fit limit" in n for n in res["notes"])
