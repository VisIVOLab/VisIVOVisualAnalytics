"""Display units for the spectral axis and for brightness (issue #582).

The file's values are never touched: a viewer shows ``value * scale`` and says
so in the unit it prints. The offers and the factors come from astropy, so a
unit it cannot parse gets no conversion at all rather than a guessed one.

* Spectral: a velocity is shown in m/s or km/s, a frequency in Hz, kHz, MHz or
  GHz (``spectral_axis.spectral_axis`` takes the unit; the products computed on
  the axis follow it through the spectral choice).
* Brightness: a unit with Jy in it (``Jy/beam``, ``mJy/beam``, ``Jy/pixel``) is
  shown in Jy, mJy or uJy, what stands next to the Jy (the per beam) kept; a
  unit with K in it in K or mK.
"""

from __future__ import annotations

import re
import warnings
from typing import Any

#: The units a spectral axis can be shown in, by what the axis measures.
SPECTRAL_UNITS = {
    "velocity": ("m/s", "km/s"),
    "frequency": ("Hz", "kHz", "MHz", "GHz"),
}
ALL_SPECTRAL_UNITS = frozenset(u for units in SPECTRAL_UNITS.values() for u in units)

#: Brightness families: the prefixes offered (SI prefix letter, "" for none).
#: The micro sign is spelled "u" in a FITS BUNIT and "µ" on screen.
_FAMILIES = {
    "jy": ("Jy", ("", "m", "u")),
    "k": ("K", ("", "m")),
}
_PREFIX_FACTOR = {"": 1.0, "m": 1e-3, "u": 1e-6}

#: A whole-word Jy / K with an optional SI prefix, inside a unit string.
_JY_TOKEN = re.compile(r"(?<![A-Za-z])([munpkMGTµμ]?)Jy(?![A-Za-z])", re.IGNORECASE)
_K_TOKEN = re.compile(r"(?<![A-Za-z])([mµμu]?)K(?![A-Za-z0-9])")

#: Upper-case spellings pipelines write ("JY/BEAM") to the astropy ones.
_CASE_FIX = {"jy": "Jy", "mjy": "mJy", "ujy": "uJy", "beam": "beam", "k": "K", "mk": "mK",
             "pixel": "pix", "pix": "pix", "sr": "sr", "arcsec2": "arcsec2", "km": "km",
             "m": "m", "s": "s", "hz": "Hz", "khz": "kHz", "mhz": "MHz", "ghz": "GHz"}


def parse_unit(text: str | None):
    """The astropy unit of ``text``, or None when it is empty or not a unit
    astropy knows (a case-only spelling such as ``JY/BEAM`` is tried again in
    the usual case)."""
    import astropy.units as u  # noqa: PLC0415

    raw = (text or "").strip()
    if not raw or raw.startswith("("):
        return None
    fixed = re.sub(r"[A-Za-z]+", lambda m: _CASE_FIX.get(m.group(0).lower(), m.group(0)), raw)
    for candidate in dict.fromkeys((raw, fixed)):
        try:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore")
                unit = u.Unit(candidate, parse_strict="raise")
        except (ValueError, TypeError):
            continue
        if not isinstance(unit, u.UnrecognizedUnit):
            return unit
    return None


def canonical_spectral_unit(unit) -> str:
    """``m/s`` and ``km/s`` for the velocity units, the astropy name otherwise."""
    import astropy.units as u  # noqa: PLC0415

    for name in ALL_SPECTRAL_UNITS:
        if unit == u.Unit(name):
            return name
    return str(unit)


def spectral_unit_spelling(text: str | None) -> str:
    """One spelling of a spectral-axis unit for every route (issue #742): the
    display name of ``SPECTRAL_UNITS`` ('m/s', 'km/s', 'Hz'...) when ``text``
    is one of those in any spelling the header or astropy gives it ('m s-1',
    'M/S', 'm / s'), else ``text`` as it was (a unit astropy does not know, or
    a velocity in another scale, is not re-spelled: nothing is guessed)."""
    unit = parse_unit(text)
    if unit is None:
        return (text or "").strip()
    named = canonical_spectral_unit(unit)
    return named if named in ALL_SPECTRAL_UNITS else (text or "").strip()


#: Radio frequencies land in Hz between 10 MHz and 1 THz; a value far outside that says a
#: header with no CUNIT is in some other unit (GHz), and guessing would be worse than
#: stopping (the RM synthesis reads the same bounds).
PLAUSIBLE_FREQUENCY_HZ = (1e7, 1e12)


#: CTYPE prefixes of a frequency axis: FREQ, and SPECLNMF, the MFImage sub-band axis that
#: WCSLIB does not know (so astropy gives it neither a unit nor a spectral type).
FREQUENCY_CTYPES = ("FREQ", "SPECLNMF")


def is_frequency_ctype(ctype: str | None) -> bool:
    return (ctype or "").strip().upper().startswith(FREQUENCY_CTYPES)


def default_spectral_unit(ctype: str | None, coordinates) -> str:
    """``Hz`` for a frequency axis (FREQ, or SPECLNMF, which is what Obit MFImage
    writes for the sub-band axis and WCSLIB does not know) that has no CUNIT, when its
    values are plausible frequencies in Hz; otherwise empty, the unit is not guessed.
    Without it a moment 0 of such a cube came out in the bare brightness unit
    although it is a sum over the channel width in Hz (issue #916)."""
    import numpy as np  # noqa: PLC0415

    if not is_frequency_ctype(ctype):
        return ""
    values = np.abs(np.asarray(coordinates, dtype=np.float64))
    if values.size == 0 or not np.isfinite(values).any():
        return ""
    median = float(np.nanmedian(values[np.isfinite(values)]))
    low, high = PLAUSIBLE_FREQUENCY_HZ
    return "Hz" if low <= median <= high else ""


def spectral_unit_options(unit) -> list[str]:
    """The units a spectral axis in ``unit`` (an astropy unit, or its text) can
    be shown in; empty when it is neither a velocity nor a frequency."""
    import astropy.units as u  # noqa: PLC0415

    if isinstance(unit, str):
        unit = parse_unit(unit)
    if unit is None:
        return []
    for kind, units in SPECTRAL_UNITS.items():
        if unit.is_equivalent(u.Unit(units[0])):
            return list(units)
    return []


def check_spectral_unit(unit: str | None) -> str | None:
    """``unit`` as it is, None for "as in the file"; ValueError for any other."""
    text = (unit or "").strip()
    if not text or text.lower() == "native":
        return None
    if text not in ALL_SPECTRAL_UNITS:
        raise ValueError(f"'{text}' is not a spectral display unit; one of "
                         f"{', '.join(sorted(ALL_SPECTRAL_UNITS))}.")
    return text


def _split(unit) -> tuple[str, Any] | None:
    """``(family, the Jy or K factor)`` of a brightness unit, or None."""
    import astropy.units as u  # noqa: PLC0415

    for base, power in zip(unit.bases, unit.powers):
        if power != 1:
            continue
        if base.is_equivalent(u.Jy):
            return "jy", base
        if base.is_equivalent(u.K):
            return "k", base
    return None


def _respell(text: str, family: str, prefix: str) -> str | None:
    """``text`` with its Jy (or K) written with ``prefix`` instead, everything
    else as the file spells it; None when the unit has no such whole word."""
    letter = "µ" if prefix == "u" else prefix
    name = _FAMILIES[family][0]
    pattern = _JY_TOKEN if family == "jy" else _K_TOKEN
    new, n = pattern.subn(lambda m: f"{letter}{name}", text, count=1)
    return new if n else None


def _fits_spelling(text: str) -> str:
    """The unit as a FITS BUNIT writes it (micro as u)."""
    return text.replace("µ", "u").replace("μ", "u")


def brightness_offers(bunit: str | None) -> dict[str, Any]:
    """What the brightness of a file in ``bunit`` can be shown in.

    ``{"file_unit": bunit, "options": [{"unit", "fits", "scale"}, ...]}``: the
    file's own unit first (scale 1), then the other prefixes of its Jy or K.
    ``unit`` is the text shown, ``fits`` the BUNIT an export carries, and
    ``scale`` what a value in the file is multiplied by to be shown in it. No
    options when astropy cannot read the unit or it holds neither Jy nor K."""
    text = (bunit or "").strip()
    result: dict[str, Any] = {"file_unit": text, "options": []}
    unit = parse_unit(text)
    split = _split(unit) if unit is not None else None
    if split is None:
        return result
    family, base = split
    options = [{"unit": text, "fits": _fits_spelling(text), "scale": 1.0}]
    seen = {text}
    for prefix in _FAMILIES[family][1]:
        label = _respell(text, family, prefix)
        if label is None or label in seen:
            continue
        scale = _scale_between(unit, family, base, prefix)
        if scale is None or scale == 1.0:   # the file's own unit, spelt another way
            continue
        seen.add(label)
        options.append({"unit": label, "fits": _fits_spelling(label), "scale": scale})
    result["options"] = options if len(options) > 1 else []
    return result


def _target_base(family: str, prefix: str):
    import astropy.units as u  # noqa: PLC0415

    return u.Unit(f"{prefix}{_FAMILIES[family][0]}")


def _scale_between(unit, family: str, base, prefix: str) -> float | None:
    """What a value in ``unit`` is multiplied by when its Jy (or K) factor
    ``base`` becomes ``prefix`` Jy (or K)."""
    try:
        return float(base.to(_target_base(family, prefix)))
    except Exception:   # noqa: BLE001  astropy raises several kinds
        return None


def brightness_conversion(file_bunit: str | None, display_unit: str | None
                          ) -> tuple[float, str] | None:
    """``(scale, bunit written)`` for showing a file in ``file_bunit`` as
    ``display_unit``; None when the display unit is empty or the file's own;
    ValueError when the file offers no such unit."""
    shown = (display_unit or "").strip()
    if not shown or shown == (file_bunit or "").strip():
        return None
    for option in brightness_offers(file_bunit)["options"]:
        if shown in (option["unit"], option["fits"]):
            if option["scale"] == 1.0:
                return None
            return option["scale"], option["fits"]
    raise ValueError(f"'{shown}' is not a display unit of data in '{(file_bunit or '').strip()}'.")


def relabel_product_unit(product_unit: str, file_bunit: str | None, shown_bunit: str) -> str:
    """The unit of a product built from the brightness (a moment 0 in
    ``Jy/beam km/s``, a peak map in ``Jy/beam``) once the brightness is shown
    as ``shown_bunit``: the file's unit at the front of ``product_unit``,
    replaced."""
    text = (file_bunit or "").strip()
    if text and product_unit.startswith(text):
        return shown_bunit + product_unit[len(text):]
    return product_unit


#: The moments whose values carry the brightness unit: the integrated intensity
#: and the peak, RMS and minimum maps. The others are in the spectral unit or
#: have none.
_BRIGHTNESS_MOMENTS = (0, 6, 8, 10)


def show_moment_payload(payload: dict[str, Any], order: int,
                        conversion: tuple[float, str] | None) -> dict[str, Any]:
    """``payload`` (the dict of ``worker_moment``, in the file's brightness) with
    its map shown in the brightness unit ``conversion`` names
    (``brightness_conversion``): the moments that carry the brightness are
    multiplied and say so in ``moment_unit`` and ``bunit``; the threshold the
    mask used is given back in the unit shown. Another dict, so the cached one
    stays the file's."""
    if conversion is None:
        return payload
    import base64  # noqa: PLC0415

    import numpy as np  # noqa: PLC0415

    scale, shown = conversion
    out = dict(payload)
    file_unit = str(payload.get("bunit") or "")
    out["bunit"] = shown
    if out.get("threshold_used") is not None:
        out["threshold_used"] = float(out["threshold_used"]) * scale
    if int(order) not in _BRIGHTNESS_MOMENTS:
        return out
    values = np.frombuffer(base64.b64decode(payload["data_base64"]), dtype="<f4").astype(np.float64)
    out["data_base64"] = base64.b64encode(
        (values * scale).astype("<f4").tobytes()).decode("ascii")
    out["range_min"] = float(payload["range_min"]) * scale
    out["range_max"] = float(payload["range_max"]) * scale
    out["moment_unit"] = relabel_product_unit(str(payload.get("moment_unit") or ""), file_unit, shown)
    return out
