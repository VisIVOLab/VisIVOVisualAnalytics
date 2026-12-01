"""The ray-traced volume's Map combo (src/vtk/RaytraceMapNames.h) offers only
names the backend resolves to a colormap: none may fall back to Inferno."""
from __future__ import annotations

import re
from pathlib import Path

import pytest

from app.render_session import _common

_HEADER = Path(__file__).resolve().parents[2] / "src" / "vtk" / "RaytraceMapNames.h"


def _offered_names() -> list[str]:
    if not _HEADER.exists():
        pytest.skip("the desktop sources are not next to the backend")
    block = re.search(r"kNames\[\]\s*=\s*\{(.*?)\};", _HEADER.read_text(), re.S)
    assert block, "kNames not found in RaytraceMapNames.h"
    body = re.sub(r"//[^\n]*", "", block.group(1))
    return re.findall(r'"([^"]+)"', body)


def test_the_list_has_the_single_hue_maps_and_their_reverses():
    names = _offered_names()
    for hue in ("Purples", "Blues", "Greens", "Reds", "Greys", "Oranges"):
        assert hue in names and f"{hue}_r" in names
    assert len(names) == len(set(names))


@pytest.mark.parametrize("name", _offered_names() if _HEADER.exists() else [])
def test_every_offered_map_resolves_on_the_backend(name):
    assert _common.resolve_lut_name(name) is not None, f"{name} would be drawn as Inferno"


def test_a_single_hue_map_is_light_to_dark_and_its_reverse_the_other_way():
    # Matplotlib's Blues runs from near white to dark blue.
    forward = _common._build_color_tf("Blues", 0.0, 1.0)
    reverse = _common._build_color_tf("Blues_r", 0.0, 1.0)
    low, high = forward.GetColor(0.0), forward.GetColor(1.0)
    assert sum(low) > sum(high)
    assert reverse.GetColor(0.0) == pytest.approx(high)
    assert reverse.GetColor(1.0) == pytest.approx(low)
    # Not the Inferno fallback, which starts black.
    assert sum(low) > 2.5


def test_an_unknown_name_has_no_colormap_and_a_hand_built_ramp_none_either():
    assert _common.resolve_lut_name("NoSuchMap") is None
    assert _common.resolve_lut_name("AllRed") is None
