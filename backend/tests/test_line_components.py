"""Several Gaussian or Lorentzian lines fitted together (issue #492)."""
from __future__ import annotations

import numpy as np
import pytest
from astropy.io import fits

from app.compute import worker_line_fit
from app.compute.line_components import fit_components, profile

BLEND_TRUTH = (
    {"type": "gaussian", "peak": 8.0, "center": -12.0, "fwhm": 20.0},
    {"type": "lorentzian", "peak": 5.0, "center": 14.0, "fwhm": 16.0},
)


def _blend(noise=0.2, seed=3, base=(1.0, 0.01), n=400):
    rng = np.random.default_rng(seed)
    x = np.linspace(-100.0, 100.0, n)
    y = base[0] + base[1] * x + rng.normal(0.0, noise, x.size) if noise else base[0] + base[1] * x
    for c in BLEND_TRUTH:
        y = y + profile(c["type"], x, c["peak"], c["center"], c["fwhm"])
    return x, y


def _within(value, err, truth, sigmas=3.5):
    assert err is not None and err > 0.0
    assert abs(value - truth) <= sigmas * err, (value, err, truth)


def test_two_blended_lines_are_recovered_within_their_errors():
    # The two lines overlap (centres 26 apart, widths 20 and 16): neither can be
    # read off the profile by eye, and no start is given to the fit.
    x, y = _blend()
    fit = fit_components(y, x, [{"type": "gaussian"}, {"type": "lorentzian"}], "linear")
    assert fit["valid"] and len(fit["components"]) == 2
    first, second = sorted(fit["components"], key=lambda c: c["center"])
    for got, truth in ((first, BLEND_TRUTH[0]), (second, BLEND_TRUTH[1])):
        assert got["type"] == truth["type"]
        _within(got["center"], got["center_err"], truth["center"])
        _within(got["fwhm"], got["fwhm_err"], truth["fwhm"])
        _within(got["peak"], got["peak_err"], truth["peak"])
        area = {"gaussian": np.sqrt(np.pi / (4 * np.log(2))), "lorentzian": np.pi / 2}[truth["type"]]
        _within(got["integrated_flux"], got["integrated_flux_err"],
                area * truth["peak"] * truth["fwhm"])
    base = fit["baseline"]
    _within(base["offset"], base["offset_err"], 1.0)
    _within(base["slope"], base["slope_err"], 0.01)
    # The noise is white: chi2/dof close to 1, and no warning.
    assert 0.6 < fit["reduced_chi2"] < 1.5
    assert fit["dof"] == 400 - 8 and fit["fit_warning"] == ""


def test_the_curves_and_the_residual_describe_the_fit():
    x, y = _blend()
    fit = fit_components(y, x, [{"type": "gaussian"}, {"type": "lorentzian"}], "linear")
    curve = fit["curve"]
    total = np.array(curve["baseline"]) + np.sum(curve["components"], axis=0)
    np.testing.assert_allclose(curve["total"], total, rtol=1e-9)
    res = np.array(fit["residual"]["values"])
    assert len(res) == 400 and np.std(res) == pytest.approx(0.2, rel=0.2)
    # The residual is data minus the model at the channels.
    model_at_x = np.interp(fit["residual"]["x"], curve["x"], curve["total"])
    np.testing.assert_allclose(y - model_at_x, res, atol=5e-3)


def test_noiseless_blend_is_exact():
    x, y = _blend(noise=0.0)
    fit = fit_components(y, x, [{"type": "gaussian"}, {"type": "lorentzian"}], "linear")
    first, second = sorted(fit["components"], key=lambda c: c["center"])
    assert first["center"] == pytest.approx(-12.0, abs=1e-4)
    assert second["fwhm"] == pytest.approx(16.0, abs=1e-4)
    assert second["peak"] == pytest.approx(5.0, abs=1e-4)


def test_dragged_ranges_and_a_fixed_width():
    x, y = _blend()
    fit = fit_components(
        y, x,
        [{"type": "gaussian", "range": [-35.0, 5.0]},
         {"type": "lorentzian", "range": [5.0, 40.0], "fwhm": 16.0, "fix_fwhm": True}],
        "linear")
    second = fit["components"][1]
    assert second["fwhm"] == 16.0 and second["fwhm_err"] == 0.0
    assert second["fixed"]["fwhm"] is True
    _within(second["center"], second["center_err"], 14.0)
    # The integral's error is still finite with a fixed width.
    assert second["integrated_flux_err"] and second["integrated_flux_err"] > 0.0


def test_a_fixed_centre_stays_where_it_was_put():
    x, y = _blend()
    fit = fit_components(y, x, [{"type": "gaussian", "center": -12.0, "fix_center": True},
                                {"type": "lorentzian"}], "linear")
    assert fit["components"][0]["center"] == -12.0
    assert fit["components"][0]["center_err"] == 0.0


@pytest.mark.parametrize("baseline,n_free", [("none", 6), ("constant", 7), ("linear", 8)])
def test_every_baseline_kind(baseline, n_free):
    x = np.linspace(-50.0, 50.0, 300)
    y = profile("gaussian", x, 4.0, -8.0, 10.0) + profile("gaussian", x, 3.0, 9.0, 8.0)
    y = y + (0.0 if baseline == "none" else 0.5)
    fit = fit_components(y, x, [{"type": "gaussian"}, {"type": "gaussian"}], baseline)
    assert fit["n_free"] == n_free and fit["baseline"]["kind"] == baseline
    assert ("offset" in fit["baseline"]) == (baseline != "none")
    assert ("slope" in fit["baseline"]) == (baseline == "linear")


def test_absorption_lines_are_fitted_with_their_sign():
    x = np.linspace(-50.0, 50.0, 300)
    y = 2.0 - profile("gaussian", x, 1.0, -10.0, 6.0) - profile("gaussian", x, 0.7, 12.0, 8.0)
    fit = fit_components(y, x, [{"type": "gaussian"}, {"type": "gaussian"}], "constant")
    assert all(c["peak"] < 0 for c in fit["components"])
    assert sorted(c["center"] for c in fit["components"]) == pytest.approx([-10.0, 12.0], abs=1e-3)


def test_a_frequency_axis_in_hz_is_fitted():
    # 1e11 Hz axis, widths of a few MHz and a flux of mJy: the scales differ by
    # a dozen orders of magnitude, which the fit has to absorb.
    rng = np.random.default_rng(5)
    x = 100e9 + 1e6 * np.arange(200)
    y = (profile("gaussian", x, 2e-3, 100.06e9, 12e6) + profile("gaussian", x, 1.2e-3, 100.1e9, 9e6)
         + rng.normal(0, 5e-5, x.size) + 1e-4)
    fit = fit_components(y, x, [{"type": "gaussian"}, {"type": "gaussian"}], "constant")
    a, b = sorted(fit["components"], key=lambda c: c["center"])
    _within(a["center"], a["center_err"], 100.06e9)
    _within(b["center"], b["center_err"], 100.1e9)
    _within(a["fwhm"], a["fwhm_err"], 12e6)


def test_the_window_limits_the_channels():
    x, y = _blend()
    fit = worker_line_fit(list(y), list(x), True, -60.0, 60.0,
                          [{"type": "gaussian"}, {"type": "lorentzian"}], "linear")
    assert fit["window"][0] >= -60.0 and fit["window"][1] <= 60.0
    assert fit["n_points"] < 400


def test_a_model_that_does_not_fit_says_so():
    x, y = _blend()
    fit = fit_components(y, x, [{"type": "gaussian"}], "linear")
    assert fit["reduced_chi2"] > 3.0 and "chi2/dof" in fit["fit_warning"]


@pytest.mark.parametrize("components,message", [
    ([], "between 1 and 8"),
    ([{"type": "gaussian"}] * 9, "between 1 and 8"),
    ([{"type": "voigt"}], "type must be"),
    ([{"type": "gaussian", "fwhm": -1.0}], "FWHM must be positive"),
    ([{"type": "gaussian", "fix_center": True}], "fixed but has no value"),
    ([{"type": "gaussian", "range": [1.0, 1.0]}], "two different"),
])
def test_bad_components_are_refused(components, message):
    x, y = _blend()
    with pytest.raises(ValueError, match=message):
        fit_components(y, x, components, "linear")


def test_too_few_channels_are_refused():
    with pytest.raises(ValueError, match="Need at least"):
        fit_components([1.0, 2.0, 3.0, 2.0, 1.0], [0, 1, 2, 3, 4], [{"type": "gaussian"}], "linear")


async def test_the_route_returns_the_multi_component_answer(client, auth_headers):
    x, y = _blend()
    resp = await client.post(
        "/v1/spectral/linefit",
        json={"values": list(y), "axis": list(x), "baseline": "linear",
              "components": [{"type": "gaussian"}, {"type": "lorentzian", "fix_fwhm": True, "fwhm": 16.0}]},
        headers=auth_headers)
    assert resp.status_code == 200, resp.text
    data = resp.json()
    assert len(data["components"]) == 2 and data["components"][1]["fwhm"] == 16.0
    # Nine lines are refused by the model, not by the worker.
    bad = await client.post(
        "/v1/spectral/linefit",
        json={"values": list(y), "axis": list(x), "components": [{}] * 9}, headers=auth_headers)
    assert bad.status_code == 422
    unfit = await client.post(
        "/v1/spectral/linefit",
        json={"values": list(y), "axis": list(x), "components": [{"type": "gaussian", "fwhm": -3}]},
        headers=auth_headers)
    assert unfit.status_code == 422


def test_the_single_gaussian_answer_is_unchanged():
    x = np.linspace(-50, 50, 200)
    y = 2.0 + 10.0 * np.exp(-((x - 5.0) ** 2) / (2 * 4.0 ** 2))
    fit = worker_line_fit(list(y), list(x))
    assert "components" not in fit and fit["center"] == pytest.approx(5.0, abs=0.05)


# ── A fit on a cube region, saved as a recipe and replayed ──────────────────

REGION = {"shape": "circle", "frame": "image", "unit": "pix", "center": [10.0, 8.0], "radius": 4.0}


def _line_cube(tmp_path):
    nz, ny, nx = 160, 20, 24
    rng = np.random.default_rng(11)
    f = np.arange(nz, dtype=float)
    spectrum = (profile("gaussian", f, 3.0, 60.0, 14.0) + profile("lorentzian", f, 2.0, 84.0, 12.0)
                + 0.2)
    data = np.broadcast_to(spectrum[:, None, None], (nz, ny, nx)).astype(np.float32).copy()
    data += rng.normal(0, 0.05, data.shape).astype(np.float32)
    h = fits.Header()
    h["CTYPE1"], h["CTYPE2"] = "RA---SIN", "DEC--SIN"
    h["CRVAL1"], h["CRVAL2"], h["CRPIX1"], h["CRPIX2"] = 10.0, -20.0, 12.0, 10.0
    h["CDELT1"], h["CDELT2"], h["CUNIT1"], h["CUNIT2"] = -1e-4, 1e-4, "deg", "deg"
    for key, value in {"CTYPE": "FREQ", "CRVAL": 100e9, "CRPIX": 1.0, "CDELT": 1e6, "CUNIT": "Hz"}.items():
        h[f"{key}3"] = value
    h["BUNIT"], h["RESTFRQ"] = "Jy/beam", 100.2e9
    path = tmp_path / "lines.fits"
    fits.PrimaryHDU(data, h).writeto(path)
    return path


# What the desktop records for a fit on a region (src/app/LineFitRequest.h,
# lineFitReplay): the extraction, then the fit; the fit's values and axis are
# the extraction's answer.
def _recipe(path):
    return {
        "dataset": {"path": str(path)},
        "product": {"kind": "linefit", "replay": [
            {"route": "/v1/spectral/region", "request": {"region": REGION}},
            {"route": "/v1/spectral/linefit",
             "request": {"baseline": "linear", "x_min": 100.02e9, "x_max": 100.15e9,
                         "components": [{"type": "gaussian", "range": [100.05e9, 100.07e9]},
                                        {"type": "lorentzian"}]},
             "body": "values and axis: the answer of the previous step (values, spectral_axis)"},
        ]},
    }


async def _replay(client, headers, recipe):
    opened = await client.post("/v1/datasets/open", json={"path": recipe["dataset"]["path"]},
                               headers=headers)
    session = opened.json()
    hdr = {**headers, "X-Visivo-Session": session["session_id"]}
    answer = {}
    for step in recipe["product"]["replay"]:
        request = dict(step["request"])
        if step["route"] == "/v1/spectral/region":
            request["dataset_id"] = session["dataset_id"]
        else:
            # What a script does: drop the blank channels the extraction reports.
            keep = [i for i, v in enumerate(answer["values"]) if v is not None]
            request["values"] = [answer["values"][i] for i in keep]
            request["axis"] = [answer["spectral_axis"][i] for i in keep]
        resp = await client.post(step["route"], json=request, headers=hdr)
        assert resp.status_code == 200, resp.text
        answer = resp.json()
    return answer


async def test_a_region_fit_replays_from_its_recipe(client, auth_headers, tmp_path):
    recipe = _recipe(_line_cube(tmp_path))
    first = await _replay(client, auth_headers, recipe)
    again = await _replay(client, auth_headers, recipe)
    comps = sorted(first["components"], key=lambda c: c["center"])
    # Channel k sits at 100e9 + k MHz: truth is 60 and 84 channels.
    _within(comps[0]["center"], comps[0]["center_err"], 100.06e9)
    _within(comps[1]["center"], comps[1]["center_err"], 100.084e9)
    _within(comps[0]["fwhm"], comps[0]["fwhm_err"], 14e6)
    assert comps[0]["type"] == "gaussian" and comps[1]["type"] == "lorentzian"
    # A recipe replayed gives the same numbers.
    assert again["components"] == first["components"]
    assert again["chi2"] == first["chi2"]


# ── Fixed parameters stay as typed, whatever is left to fit ──────────────────

def test_a_fixed_width_below_a_channel_is_kept_as_typed():
    x = np.linspace(-10.0, 10.0, 101)
    y = profile("gaussian", x, 2.0, 0.0, 1.0)
    fit = fit_components(y, x, [{"center": 0.0, "fwhm": 0.1, "fix_fwhm": True}], "constant")
    assert fit["components"][0]["fwhm"] == pytest.approx(0.1, rel=1e-9)


def test_a_fixed_zero_amplitude_stays_zero():
    x = np.linspace(-10.0, 10.0, 101)
    y = 0.5 + profile("gaussian", x, 2.0, 0.0, 1.0)
    fit = fit_components(y, x, [{"center": 0.0, "amplitude": 0.0, "fix_amplitude": True}], "constant")
    assert fit["components"][0]["peak"] == 0.0


def test_every_line_parameter_fixed_still_fits_the_baseline():
    x = np.linspace(-10.0, 10.0, 101)
    y = 0.3 + profile("gaussian", x, 2.0, 0.0, 1.0)
    line = {"center": 0.0, "fwhm": 1.0, "amplitude": 2.0,
            "fix_center": True, "fix_fwhm": True, "fix_amplitude": True}
    fit = fit_components(y, x, [line], "constant")
    assert fit["baseline"]["offset"] == pytest.approx(0.3, abs=1e-6)
    # Nothing at all left to fit: the model is evaluated, with its chi2.
    nothing = fit_components(y - 0.3, x, [line], "none")
    assert nothing["n_free"] == 0 and max(abs(v) for v in nothing["residual"]["values"]) < 1e-9
    # A noiseless spectrum has no noise to measure chi2 against: the residual's own.
    assert nothing["noise_source"] == "residual" and np.isfinite(nothing["chi2"])


def test_a_fixed_parameter_costs_no_channel():
    x = np.array([-1.0, 0.0, 1.0])
    y = profile("gaussian", x, 2.0, 0.0, 1.0)
    fit = fit_components(y, x, [{"center": 0.0, "fwhm": 1.0, "fix_center": True, "fix_fwhm": True}],
                         "none")
    assert fit["components"][0]["peak"] == pytest.approx(2.0, rel=1e-6)
