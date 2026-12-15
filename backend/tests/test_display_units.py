"""Display units of the spectral axis and of brightness (issue #582).

An m/s cube and a km/s cube must show the same spectral axis and moment 1 in
km/s; a Jy/beam map and an mJy/beam one must agree once both are shown in
mJy/beam; what is exported carries the unit it is shown in.
"""

from __future__ import annotations

import base64
import zlib

import numpy as np
import pytest
from astropy.io import fits

from app.compute import worker_moment, worker_pv, worker_pv_save_fits
from app.display_units import (brightness_conversion, brightness_offers, parse_unit,
                               show_moment_payload, spectral_unit_options)
from app.spectral_axis import normalize_choice, spectral_axis

NZ, NY, NX = 61, 3, 4
CENTRE_KMS, SIGMA_KMS = 12.0, 9.0


def _velocity_cube(tmp_path, *, unit, bunit="Jy/beam", name=None, peak=1.0):
    """A VRAD cube with one Gaussian line of known centre and width, the axis
    written in ``unit`` (m/s or km/s) and the brightness in ``bunit``."""
    per_kms = 1000.0 if unit == "m/s" else 1.0
    h = fits.Header()
    h["CTYPE1"], h["CTYPE2"] = "RA---SIN", "DEC--SIN"
    h["CRVAL1"], h["CRVAL2"], h["CRPIX1"], h["CRPIX2"] = 136.9, -0.7, 2.0, 2.0
    h["CDELT1"], h["CDELT2"], h["CUNIT1"], h["CUNIT2"] = -1e-4, 1e-4, "deg", "deg"
    h["CTYPE3"], h["CRPIX3"], h["CUNIT3"] = "VRAD", 1.0, unit
    h["CRVAL3"], h["CDELT3"] = -30.0 * per_kms, 2.0 * per_kms
    h["RESTFRQ"], h["RADESYS"], h["BUNIT"] = 1.420405751e9, "ICRS", bunit
    h["BMAJ"], h["BMIN"], h["BPA"] = 1e-3, 1e-3, 0.0
    v = -30.0 + 2.0 * np.arange(NZ)
    line = peak * np.exp(-0.5 * ((v - CENTRE_KMS) / SIGMA_KMS) ** 2)
    data = np.zeros((NZ, NY, NX), np.float32)
    data[:, 1, 2] = line
    path = tmp_path / (name or f"cube_{unit.replace('/', '')}.fits")
    fits.PrimaryHDU(data, h).writeto(path)
    return path


def _map(result):
    return np.frombuffer(base64.b64decode(result["data_base64"]), np.float32).reshape(
        result["height"], result["width"])


def _moment(path, order, choice=None):
    return worker_moment(str(path), order, 0, NZ - 1, False, 0.0, False, False, None, choice)


# ── The offers ───────────────────────────────────────────────────────────────

def test_jy_per_beam_is_offered_in_jy_mjy_ujy_keeping_the_beam():
    offers = brightness_offers("Jy/beam")
    assert [o["unit"] for o in offers["options"]] == ["Jy/beam", "mJy/beam", "µJy/beam"]
    assert [o["scale"] for o in offers["options"]] == pytest.approx([1.0, 1e3, 1e6])
    # The FITS spelling has no micro sign (a header card is ASCII).
    assert offers["options"][2]["fits"] == "uJy/beam"


def test_an_mjy_file_is_offered_the_other_prefixes_with_the_right_factors():
    options = {o["unit"]: o["scale"] for o in brightness_offers("mJy/beam")["options"]}
    assert options == pytest.approx({"mJy/beam": 1.0, "Jy/beam": 1e-3, "µJy/beam": 1e3})


def test_kelvin_is_offered_in_k_and_mk():
    options = {o["unit"]: o["scale"] for o in brightness_offers("K")["options"]}
    assert options == pytest.approx({"K": 1.0, "mK": 1e3})


def test_the_unit_is_kept_as_the_file_spells_it():
    # "JY/BEAM" is read; the other prefixes are written the way astropy and a
    # header write them, the rest of the unit as the file has it.
    assert [o["unit"] for o in brightness_offers("JY/BEAM")["options"]][:2] == ["JY/BEAM",
                                                                               "mJy/BEAM"]
    assert brightness_offers("Jy beam-1")["options"][1]["unit"] == "mJy beam-1"
    assert brightness_offers("Jy/beam km/s")["options"][1]["unit"] == "mJy/beam km/s"


@pytest.mark.parametrize("bunit", ["", "(unknown)", "adu", "counts/s", "W/m2", "nonsense unit"])
def test_an_unknown_or_other_unit_gets_no_conversion(bunit):
    assert brightness_offers(bunit)["options"] == []
    assert parse_unit(bunit) is None or bunit in ("W/m2", "adu", "counts/s")


def test_conversion_refuses_a_unit_the_file_does_not_offer():
    assert brightness_conversion("Jy/beam", "") is None
    assert brightness_conversion("Jy/beam", "Jy/beam") is None
    assert brightness_conversion("Jy/beam", "mJy/beam") == (pytest.approx(1e3), "mJy/beam")
    assert brightness_conversion("Jy/beam", "µJy/beam") == (pytest.approx(1e6), "uJy/beam")
    with pytest.raises(ValueError):
        brightness_conversion("Jy/beam", "K")
    with pytest.raises(ValueError):
        brightness_conversion("adu", "mJy/beam")


def test_spectral_units_by_what_the_axis_measures():
    assert spectral_unit_options("m/s") == ["m/s", "km/s"]
    assert spectral_unit_options("km / s") == ["m/s", "km/s"]
    assert spectral_unit_options("Hz") == ["Hz", "kHz", "MHz", "GHz"]
    assert spectral_unit_options("m") == []          # a wavelength is not converted
    assert spectral_unit_options("") == []
    assert spectral_unit_options("flurb") == []


# ── The spectral axis ────────────────────────────────────────────────────────

def test_m_s_and_km_s_cubes_give_the_same_axis_in_km_s(tmp_path):
    ms = _velocity_cube(tmp_path, unit="m/s")
    kms = _velocity_cube(tmp_path, unit="km/s")
    a = spectral_axis(str(ms), "native", display_unit="km/s")
    b = spectral_axis(str(kms), "native", display_unit="km/s")
    assert a["unit"] == b["unit"] == "km/s"
    np.testing.assert_allclose(a["values"], b["values"], atol=1e-9)
    assert a["unit_options"] == ["m/s", "km/s"]
    # As in the file the axis keeps its own unit; the options are the same.
    own = spectral_axis(str(ms), "native")
    assert own["unit"] == "m/s" and own["values"][1] == pytest.approx(-28000.0)
    assert spectral_axis(str(ms), "native", display_unit="m/s")["values"][1] == pytest.approx(
        -28000.0)


def test_a_frequency_axis_in_each_frequency_unit(tmp_path):
    path = _velocity_cube(tmp_path, unit="km/s")
    hz = spectral_axis(str(path), "frequency")
    assert hz["unit"] == "Hz" and hz["unit_options"] == ["Hz", "kHz", "MHz", "GHz"]
    for unit, per_hz in (("kHz", 1e-3), ("MHz", 1e-6), ("GHz", 1e-9)):
        shown = spectral_axis(str(path), "frequency", display_unit=unit)
        assert shown["unit"] == unit
        np.testing.assert_allclose(shown["values"], np.asarray(hz["values"]) * per_hz, rtol=1e-12)


def test_a_unit_of_the_wrong_kind_is_refused(tmp_path):
    path = _velocity_cube(tmp_path, unit="km/s")
    with pytest.raises(ValueError, match="cannot be shown"):
        spectral_axis(str(path), "native", display_unit="GHz")
    with pytest.raises(ValueError, match="not a spectral display unit"):
        spectral_axis(str(path), "native", display_unit="parsec")


def test_the_unit_makes_a_choice_only_when_it_is_one():
    assert normalize_choice("native", "native", None, None) is None
    assert normalize_choice("native", "native", None, "native") is None
    # Older choices keep their cache key: no "unit" entry unless asked.
    assert normalize_choice("vrad", "native", None) == {"quantity": "vrad", "frame": "native",
                                                        "rest_freq_hz": None}
    assert normalize_choice("native", "native", None, "km/s") == {
        "quantity": "native", "frame": "native", "rest_freq_hz": None, "unit": "km/s"}
    with pytest.raises(ValueError):
        normalize_choice("native", "native", None, "furlongs")


# ── Moments ──────────────────────────────────────────────────────────────────

def test_moment1_of_an_m_s_cube_and_a_km_s_cube_agree_in_km_s(tmp_path):
    choice = normalize_choice("native", "native", None, "km/s")
    out = {}
    for unit in ("m/s", "km/s"):
        path = _velocity_cube(tmp_path, unit=unit)
        out[unit] = {o: _moment(path, o, choice) for o in (0, 1, 2)}
    for order in (1, 2):
        assert out["m/s"][order]["moment_unit"] == "km/s"
        np.testing.assert_allclose(_map(out["m/s"][order])[1, 2], _map(out["km/s"][order])[1, 2],
                                   rtol=1e-6)
    assert _map(out["m/s"][1])[1, 2] == pytest.approx(CENTRE_KMS, abs=0.05)
    assert _map(out["m/s"][2])[1, 2] == pytest.approx(SIGMA_KMS, rel=0.01)
    # M0 is the integral over km/s whatever the file wrote.
    assert out["m/s"][0]["moment_unit"] == "Jy/beam km/s"
    np.testing.assert_allclose(_map(out["m/s"][0])[1, 2], _map(out["km/s"][0])[1, 2], rtol=1e-6)


def test_moment0_in_mjy_per_beam_km_s_is_a_thousand_times_the_jy_one(tmp_path):
    jy = _velocity_cube(tmp_path, unit="km/s", name="jy.fits")
    mjy = _velocity_cube(tmp_path, unit="km/s", bunit="mJy/beam", name="mjy.fits", peak=1000.0)
    choice = normalize_choice("native", "native", None, "km/s")
    shown_jy = show_moment_payload(_moment(jy, 0, choice), 0, brightness_conversion(
        "Jy/beam", "mJy/beam"))
    shown_mjy = show_moment_payload(_moment(mjy, 0, choice), 0, brightness_conversion(
        "mJy/beam", "mJy/beam"))
    assert shown_jy["moment_unit"] == shown_mjy["moment_unit"] == "mJy/beam km/s"
    assert shown_jy["bunit"] == "mJy/beam"
    np.testing.assert_allclose(_map(shown_jy), _map(shown_mjy), rtol=1e-5)
    assert shown_jy["range_max"] == pytest.approx(shown_mjy["range_max"], rel=1e-5)


def test_the_moments_without_a_brightness_are_not_scaled(tmp_path):
    path = _velocity_cube(tmp_path, unit="km/s")
    payload = _moment(path, 1)
    shown = show_moment_payload(payload, 1, brightness_conversion("Jy/beam", "mJy/beam"))
    assert shown["data_base64"] == payload["data_base64"]
    assert shown["moment_unit"] == "km/s" and shown["bunit"] == "mJy/beam"
    # The cached payload itself stays the file's.
    assert payload["bunit"] == "Jy/beam"


def test_the_mask_threshold_comes_back_in_the_unit_shown(tmp_path):
    path = _velocity_cube(tmp_path, unit="km/s")
    payload = worker_moment(str(path), 0, 0, NZ - 1, True, 0.1, False, False, None, None)
    shown = show_moment_payload(payload, 0, brightness_conversion("Jy/beam", "mJy/beam"))
    assert shown["threshold_used"] == pytest.approx(100.0)


# ── PV and exports ───────────────────────────────────────────────────────────

_PATH = [[0.0, 1.0], [3.0, 1.0]]


def test_the_pv_diagram_is_shown_in_mjy_and_says_so(tmp_path):
    path = _velocity_cube(tmp_path, unit="m/s")
    choice = normalize_choice("native", "native", None, "km/s")
    own = worker_pv(str(path), _PATH, 1, None, choice, None)
    shown = worker_pv(str(path), _PATH, 1, None, choice, None, "mJy/beam")
    assert own["bunit"] == "Jy/beam" and shown["bunit"] == "mJy/beam"
    assert shown["spectral_axis_unit"] == "km/s"
    def decode(payload):   # qCompress: a 4-byte length, then the zlib stream
        return np.frombuffer(zlib.decompress(base64.b64decode(payload["data_base64"])[4:]),
                             np.float32)
    a, b = decode(own), decode(shown)
    np.testing.assert_allclose(b, a * 1000.0, rtol=1e-5, atol=1e-6)


def test_the_exported_pv_fits_carries_the_displayed_units(tmp_path):
    path = _velocity_cube(tmp_path, unit="m/s")
    choice = normalize_choice("native", "native", None, "km/s")
    out = tmp_path / "pv.fits"
    result = worker_pv_save_fits(str(path), str(out), _PATH, 1, None, choice, None, "mJy/beam")
    assert result["bunit"] == "mJy/beam"
    with fits.open(out) as hdul:
        assert hdul[0].header["BUNIT"] == "mJy/beam"
        assert hdul[0].header["CUNIT2"] == "km/s"
        assert np.nanmax(hdul[0].data) == pytest.approx(1000.0, rel=0.05)


# ── One spelling of a spectral unit on every route (issue #742) ──────────────

import pytest as _pytest

from app.display_units import spectral_unit_spelling


@_pytest.mark.parametrize("text, spelling", [
    ("m/s", "m/s"), ("m s-1", "m/s"), ("m / s", "m/s"), ("M/S", "m/s"), ("km/s", "km/s"),
    ("km s-1", "km/s"), ("Hz", "Hz"), ("HZ", "Hz"), ("GHz", "GHz"),
    ("", ""), ("furlong/fortnight", "furlong/fortnight"), ("(unknown)", "(unknown)"),
    ("cm/s", "cm/s"),                 # a velocity unit the display does not offer is left as written
])
def test_spectral_unit_spelling(text, spelling):
    assert spectral_unit_spelling(text) == spelling


def _speclnmf_cube(tmp_path, *, cunit=None):
    """An MFImage-style sub-band cube: CTYPE3 = SPECLNMF in Hz, no CUNIT3 unless
    ``cunit`` says one (WCSLIB does not know the axis, so it gives no unit)."""
    h = fits.Header()
    h["CTYPE1"], h["CTYPE2"] = "GLON-SIN", "GLAT-SIN"
    h["CRVAL1"], h["CRVAL2"], h["CRPIX1"], h["CRPIX2"] = 0.0, 2.5, 2.0, 2.0
    h["CDELT1"], h["CDELT2"], h["CUNIT1"], h["CUNIT2"] = -1e-4, 1e-4, "deg", "deg"
    h["CTYPE3"], h["CRPIX3"] = "SPECLNMF", 1.0
    if cunit:
        h["CUNIT3"] = cunit
    h["CRVAL3"], h["CDELT3"] = 1.2e9, 5.0e7
    h["BUNIT"] = "JY/BEAM"
    path = tmp_path / "speclnmf.fits"
    fits.PrimaryHDU(np.ones((4, 3, 4), np.float32), header=h).writeto(path)
    return str(path)


def test_default_spectral_unit_is_hz_only_for_plausible_frequencies():
    from app.display_units import default_spectral_unit
    assert default_spectral_unit("SPECLNMF", [1.2e9, 1.25e9]) == "Hz"
    assert default_spectral_unit("freq-obs", [1.4e9]) == "Hz"
    # A GHz header with no CUNIT must not be read as Hz.
    assert default_spectral_unit("SPECLNMF", [1.28, 1.34]) == ""
    assert default_spectral_unit("WAVE", [1.2e9]) == ""      # not a frequency CTYPE
    assert default_spectral_unit("VRAD", [1.2e9]) == ""
    assert default_spectral_unit("SPECLNMF", []) == ""


def test_moment0_of_a_speclnmf_cube_without_cunit_is_per_hertz(tmp_path):
    """Issue #916: a SPECLNMF axis with no CUNIT3 gave moment 0 the bare brightness
    unit although the map is a sum over the channel width in Hz."""
    result = worker_moment(_speclnmf_cube(tmp_path), 0, 0, 3, False, 0.0)
    assert result["spectral_axis_unit"] == "Hz"
    assert result["moment_unit"] == "JY/BEAM Hz"
    # 4 channels of 1 Jy/beam times 5e7 Hz
    assert result["range_max"] == pytest.approx(4 * 5.0e7, rel=1e-5)


def test_a_cunit_in_the_header_still_wins_over_the_default(tmp_path):
    result = worker_moment(_speclnmf_cube(tmp_path, cunit="kHz"), 0, 0, 3, False, 0.0)
    assert result["spectral_axis_unit"] == "kHz"


def test_a_speclnmf_axis_in_ghz_without_cunit_stays_unitless(tmp_path):
    """The unit is not guessed when the values are not plausible Hz."""
    path = _speclnmf_cube(tmp_path)
    with fits.open(path, mode="update") as hdul:
        hdul[0].header["CRVAL3"], hdul[0].header["CDELT3"] = 1.28, 0.0575
    result = worker_moment(path, 0, 0, 3, False, 0.0)
    assert result["spectral_axis_unit"] == ""


def test_a_speclnmf_axis_can_be_shown_in_another_frequency_unit(tmp_path):
    """The Spectral Axis display unit (kHz, MHz, GHz) works on a SPECLNMF cube, which
    WCSLIB does not know as a spectral axis (issue #916)."""
    path = _speclnmf_cube(tmp_path)
    axis = spectral_axis(path, display_unit="GHz")
    assert axis["unit"] == "GHz"
    assert axis["ctype"] == "FREQ"
    assert axis["values"][0] == pytest.approx(1.2)
    assert axis["values"][1] - axis["values"][0] == pytest.approx(0.05)
    native = spectral_axis(path)
    assert native["unit"] == "Hz"
    assert "MHz" in native["unit_options"]


def test_a_speclnmf_axis_of_implausible_values_is_not_converted(tmp_path):
    path = _speclnmf_cube(tmp_path)
    with fits.open(path, mode="update") as hdul:
        hdul[0].header["CRVAL3"], hdul[0].header["CDELT3"] = 1.28, 0.0575
    with pytest.raises(ValueError, match="no unit"):
        spectral_axis(path)


def test_speclnmf_cube_with_restfrq_converts_to_kms(tmp_path):
    """With the Hz default a SPECLNMF cube that has RESTFRQ and no CUNIT3 reads as a
    frequency axis, so the kinematic fit and the line-width helpers convert it (#916)."""
    from app.compute._common import frequency_width_to_kms
    from app.compute.kinematic_fit import velocity_axis_kms
    from app.fits_dataset import ScientificFitsDataset

    c_kms, rest = 299792.458, 1.420405751e9
    path = _speclnmf_cube(tmp_path)
    with fits.open(path, mode="update") as hdul:
        hdul[0].header["RESTFRQ"] = rest
    meta = ScientificFitsDataset(path).spectral_axis_metadata(0, 3)
    assert meta["axis_unit"] == "Hz"

    freqs = 1.2e9 + 5.0e7 * np.arange(4)
    values, unit, mode = velocity_axis_kms(meta["coordinates"], meta["axis_unit"],
                                           meta["axis_type"], rest)
    assert (unit, mode) == ("km/s", "velocity")
    assert values == pytest.approx(c_kms * (rest / freqs - 1.0), rel=1e-9)

    factor, width_unit = frequency_width_to_kms(meta["axis_type"], meta["axis_unit"], rest)
    assert width_unit == "km/s"
    assert factor * 5.0e7 == pytest.approx(c_kms * 5.0e7 / rest, rel=1e-12)   # ~10 553 km/s per 50 MHz channel
    # Without a rest frequency nothing is converted and the width keeps its unit.
    assert frequency_width_to_kms(meta["axis_type"], meta["axis_unit"], None) == (1.0, "Hz")


def _speclnmf_16_channels(tmp_path):
    """16 channels from 1.4 GHz in 50 MHz steps (1.4-2.15 GHz) of positive random values."""
    path = _speclnmf_cube(tmp_path)
    h = fits.getheader(path)
    h["CRVAL3"], h["CDELT3"] = 1.4e9, 5.0e7
    data = (1.0 + np.random.default_rng(0).random((16, 3, 4))).astype(np.float32)
    fits.PrimaryHDU(data, header=h).writeto(path, overwrite=True)
    return path


@pytest.mark.parametrize("path_name", ["in_memory", "streamed", "dask"])
def test_moment_values_and_label_agree_for_a_ghz_display_unit(tmp_path, monkeypatch, path_name):
    """Issue #916: with the spectral display unit set to GHz the moments are COMPUTED in GHz
    (M1 about 1.8, not 1.8e9) and the label says GHz; the same cube in Hz is 1e9 times the
    values with the label Hz. Values and label cannot disagree on any compute path."""
    from app.compute import moment as moment_module
    path = _speclnmf_16_channels(tmp_path)
    ghz = normalize_choice("native", "native", None, "GHz")

    def run(order, choice):
        if path_name == "streamed":
            monkeypatch.setattr(moment_module, "_moment_stream_bytes", lambda: 1)
        if path_name == "dask":
            return moment_module._moment_map_dask(
                path, order, 0, 15, 0.0, False, 64, None, False, False, None, choice)
        return worker_moment(path, order, 0, 15, False, 0.0, spectral_choice=choice)

    if path_name == "dask" and not moment_module._DASK_OK:
        pytest.skip("dask is not installed")
    for order, native_label, ghz_label in (
            (0, "JY/BEAM Hz", "JY/BEAM GHz"), (1, "Hz", "GHz"), (2, "Hz", "GHz")):
        in_hz, in_ghz = run(order, None), run(order, ghz)
        assert in_hz["moment_unit"] == native_label
        assert in_ghz["moment_unit"] == ghz_label
        for key in ("range_min", "range_max"):
            assert in_ghz[key] == pytest.approx(in_hz[key] * 1e-9, rel=1e-5)
        if order == 1:
            assert 1.4 < in_ghz["range_min"] <= in_ghz["range_max"] < 2.15   # GHz, not 1.8e9
            assert in_hz["range_min"] > 1e9
