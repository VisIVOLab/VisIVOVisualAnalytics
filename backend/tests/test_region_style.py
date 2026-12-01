"""Region style (issue #583): colour, line width, line style and label size as
the desktop sets them, through the ds9 and CRTF files, the publication figure
and the Remote 3-D view's plane. A region set to red, width 3, dashed comes
back from either file identical, and is drawn so everywhere."""
from __future__ import annotations

import pytest

from app import regions as R


def _circle(**props):
    return {"shape": "circle", "frame": "image", "unit": "pix", "center": [20, 20],
            "radius": 5, "props": props}


def _props_of(parsed):
    assert len(parsed) == 1
    return parsed[0]["props"]


STYLE = {"color": "red", "width": 3, "dash": True}


def test_ds9_writes_and_reads_the_style():
    text = R.export_ds9([_circle(**STYLE)])
    assert "color=red" in text and "width=3" in text and "dash=1" in text
    back = _props_of(R.parse_ds9(text))
    assert (back["color"], back["width"], back["dash"]) == ("red", 3, True)
    assert R.line_style(back) == "dashed"


def test_ds9_dotted_is_a_dash_with_a_short_dash_list():
    text = R.export_ds9([_circle(color="red", width=3, dash=True, dashlist=R.DOTTED_DASHLIST)])
    assert "dashlist=2 4" in text and "dash=1" in text
    back = _props_of(R.parse_ds9(text))
    assert back["dash"] is True and back["dashlist"] == "2 4"
    assert R.line_style(back) == "dotted"


def test_ds9_hex_colour_and_font_size_survive():
    text = R.export_ds9([_circle(color="#ff8800", fontsize=14, text="core")])
    # The size goes into ds9's font string, the one place ds9 reads it.
    assert 'font="helvetica 14 normal roman"' in text
    back = _props_of(R.parse_ds9(text))
    assert back["color"] == "#ff8800"
    assert R.label_font_size(back) == 14


def test_crtf_writes_and_reads_the_style():
    text = R.export_crtf([_circle(**STYLE)])
    assert "color=red" in text and "linewidth=3" in text and "linestyle=--" in text
    back = _props_of(R.parse_crtf(text))
    assert (back["color"], back["width"], back["dash"]) == ("red", 3, True)
    assert R.line_style(back) == "dashed"


def test_crtf_dotted_and_solid():
    text = R.export_crtf([_circle(color="red", width=3, dash=True, dashlist=R.DOTTED_DASHLIST)])
    assert "linestyle=:" in text
    back = _props_of(R.parse_crtf(text))
    assert R.line_style(back) == "dotted"
    solid = R.export_crtf([_circle(color="red")])
    assert "linestyle" not in solid
    assert R.line_style(_props_of(R.parse_crtf(solid))) == "solid"


def test_crtf_linestyle_words_and_font_size():
    back = _props_of(R.parse_crtf("circle[[20pix, 20pix], 5pix], linestyle=dotted, fontsize=9\n"))
    assert R.line_style(back) == "dotted" and R.label_font_size(back) == 9
    text = R.export_crtf([_circle(fontsize=11)])
    assert "fontsize=11" in text
    assert R.label_font_size(_props_of(R.parse_crtf(text))) == 11


def test_a_global_dotted_style_does_not_leak_into_a_dashed_region():
    text = ("global color=red\n"
            "circle[[20pix, 20pix], 5pix], linestyle=:\n"
            "circle[[30pix, 30pix], 5pix], linestyle=--\n")
    one, two = (r["props"] for r in R.parse_crtf(text))
    assert R.line_style(one) == "dotted" and R.line_style(two) == "dashed"


def test_the_style_survives_both_formats_in_turn():
    """ds9 to CRTF to ds9: the three attributes of the issue stay identical."""
    start = R.parse_ds9(R.export_ds9([_circle(**STYLE)]))
    via_crtf = R.parse_crtf(R.export_crtf(start))
    end = _props_of(R.parse_ds9(R.export_ds9(via_crtf)))
    assert (end["color"], end["width"], R.line_style(end)) == ("red", 3, "dashed")


@pytest.mark.parametrize("props,expected", [
    ({}, "solid"), ({"dash": False}, "solid"), ({"dash": True}, "dashed"),
    ({"dash": True, "dashlist": "8 3"}, "dashed"), ({"dash": True, "dashlist": "3 5"}, "dotted"),
    ({"dash": True, "dashlist": "1 3"}, "dotted"), ({"dash": True, "dashlist": "x"}, "dashed"),
    ({"dash": False, "dashlist": "2 4"}, "solid"),
])
def test_line_style_rule(props, expected):
    assert R.line_style(props) == expected


def test_the_figure_draws_the_style():
    from matplotlib.figure import Figure
    from app.figure_overlays import draw_regions
    ax = Figure().add_subplot(1, 1, 1)
    poly = {"shape": "polygon", "frame": "image", "unit": "pix",
            "points": [[1, 1], [9, 1], [9, 9]], "props": dict(STYLE)}
    dotted = {"shape": "polygon", "frame": "image", "unit": "pix",
              "points": [[11, 11], [19, 11], [19, 19]],
              "props": {"color": "blue", "width": 2, "dash": True, "dashlist": "2 4"}}
    circle = _circle(**STYLE)
    assert draw_regions(ax, [poly, dotted, circle]) == 3
    patch = ax.patches[0]
    assert patch.get_linewidth() == 3 and patch.get_linestyle() == (0, (4, 3))
    from matplotlib.colors import to_rgb
    assert tuple(patch.get_edgecolor()[:3]) == to_rgb("red")
    # The polygons are collected by style: red dashed and blue dotted.
    patterns = sorted(str(c.get_linestyle()[0]) for c in ax.collections)
    assert len(ax.collections) == 2 and patterns[0] != patterns[1]


def test_the_figure_writes_a_label_only_when_the_desktop_says_so():
    from matplotlib.figure import Figure
    from app.figure_overlays import draw_regions
    shown = _circle(color="red", text="core", show_label=True, fontsize=14)
    hidden = _circle(color="red", text="core", show_label=False)
    ax = Figure().add_subplot(1, 1, 1)
    draw_regions(ax, [shown, hidden, _circle(text="old")])
    assert [t.get_text() for t in ax.texts] == ["core"]
    assert ax.texts[0].get_fontsize() == 14
    # Above the top of the circle (centre 20 and radius 5, 0-based: 19 + 5).
    assert ax.texts[0].get_position() == (19.0, 24.0)


def test_the_plane_reads_each_regions_own_style():
    from app.render_session._regions import parse_regions
    first, second = parse_regions({"regions": [
        {"rgb": [255, 0, 0], "width": 3, "style": "dotted", "label_size": 16},
        {"rgb": [0, 255, 0]}]})
    assert (first["width"], first["style"], first["label_size"]) == (3.0, "dotted", 16)
    assert (second["width"], second["style"], second["label_size"]) == (None, "solid", None)


@pytest.mark.parametrize("bad", [
    {"width": 0}, {"width": -1}, {"width": 500}, {"width": True}, {"width": "3"},
    {"width": float("nan")}, {"style": "wavy"}, {"style": 3}, {"label_size": 0},
    {"label_size": 3.5}, {"label_size": 500}, {"label_size": True},
])
def test_the_plane_refuses_a_bad_style(bad):
    from app.render_session._regions import parse_regions
    with pytest.raises(ValueError):
        parse_regions({"regions": [{"rgb": [0, 0, 0], **bad}]})


def test_the_plane_cuts_a_dashed_outline_into_dashes():
    """VTK's OpenGL backend has no line stipple: the dashes are geometry. The
    same cuts as the desktop's dashPolyline (tests/test_region_model.cpp)."""
    from app.render_session._regions import dash_lengths, dash_polyline
    dashes = dash_polyline([(0.0, 0.0), (100.0, 0.0)], False, 10.0, 5.0)
    assert len(dashes) == 7
    assert dashes[0][0][0] == 0.0 and dashes[0][-1][0] == 10.0 and dashes[1][0][0] == 15.0
    assert dashes[-1][-1][0] == 100.0
    square = [(0, 0), (10, 0), (10, 10), (0, 10)]
    around = dash_polyline(square, True, 4.0, 2.0)
    assert len(around) == 7 and len(around[1]) == 3 and around[1][1] == (10, 0)
    assert around[-1][-1] == (0, 0)
    whole = dash_polyline(square, True, 0.0001, 0.0001)
    assert len(whole) == 1 and len(whole[0]) == 5 and whole[0][-1] == whole[0][0]
    assert dash_lengths("solid", 2.0) == (0.0, 0.0)
    assert dash_lengths("dashed", 4.0)[0] > dash_lengths("dashed", 2.0)[0]
    assert dash_lengths("dotted", 2.0)[0] < dash_lengths("dashed", 2.0)[0]


def test_a_text_region_in_the_figure_takes_its_own_font_size():
    from matplotlib.figure import Figure
    from app.figure_overlays import draw_regions
    ax = Figure().add_subplot(1, 1, 1)
    draw_regions(ax, [{"shape": "text", "frame": "image", "unit": "pix", "center": [5, 5],
                       "text": "x", "props": {"fontsize": 24}}], font_size=10.0)
    assert ax.texts[0].get_fontsize() == 24
