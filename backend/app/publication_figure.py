"""Rendering of the publication figure (``POST /v1/products/publication_figure``).

The route and the request model are in ``routers/products.py``, the loader in
``products_advanced.worker_publication_figure``; this module draws. It is the one
place that decides what a figure looks like, for the file and for the low
resolution preview the desktop dialog shows while its options change (issue #41):
both are the same call, the preview only with a smaller picture.

The figure is built on ``matplotlib.figure.Figure``, not ``pyplot``, so it keeps
no global state and may run on a worker thread next to other requests; a lock
still serialises renders because font lookup is shared.
"""
from __future__ import annotations

import base64
import io
import math
import struct
import threading
from typing import Any

import numpy as np

from . import figure_overlays as ov

FORMATS = ("png", "pdf", "svg", "eps")
STRETCHES = ("linear", "sqrt", "squared", "log", "asinh", "sinh", "power")
GENERIC_FONTS = ("sans-serif", "serif", "monospace")
MAX_FIGURE_PIXELS = 120_000_000
# A picture larger than this on a side is decimated for a preview: the preview
# only has to show the layout, and imshow of a 20000-pixel image costs seconds.
PREVIEW_DECIMATE_ABOVE = 4096

_LOCK = threading.Lock()


def format_of(basename: str) -> str:
    """The file format a name asks for (its extension), ``png`` when it has none."""
    ext = basename.rsplit(".", 1)[-1].lower() if "." in basename else ""
    return ext if ext in FORMATS else "png"


# Desktop colour maps whose tables are matplotlib's own (the registry samples them
# from it, src/vtk/ColorMaps.cpp and SequentialColorTables.h), compared in lower
# case. Any other desktop name that matplotlib also spells (Rainbow is an HSV ramp
# in the viewer and a different table in matplotlib) or that has a stand-in
# (render_session/_common.py) is drawn approximately, and is said to be.
_EXACT_LOWER = frozenset(
    ["inferno", "viridis", "magma", "plasma", "cividis", "gray"]
    + [f"{b}{r}" for b in ("purples", "blues", "greens", "reds", "greys", "oranges")
       for r in ("", "_r")])

# Matplotlib maps worth offering besides the viewer's registry (a figure for a
# journal has long used them: hot and cubehelix were in the one-click dialog).
EXTRA_CMAPS = ("hot", "cubehelix", "afmhot", "bone", "copper", "gist_heat", "gnuplot2",
               "turbo", "twilight", "seismic", "Spectral_r", "RdBu_r", "nipy_spectral")


def resolve_cmap_info(name: str):
    """``(colour map, matplotlib name, exact)`` for ``name``, case-insensitively: the
    viewer's registry spells ``Inferno`` and ``CoolWarm`` where matplotlib has
    ``inferno`` and ``coolwarm``. ``exact`` is False when the matplotlib map is only
    close to the viewer's (a stand-in such as ``hot`` for ``Glow``, or a map of the
    same name but another table). Raises ValueError, naming the map, when none matches."""
    import matplotlib  # noqa: PLC0415
    # The desktop names with a matplotlib stand-in (Glow is hot, Default is
    # inferno) are the table the volume renderer already uses.
    from .render_session._common import _DESKTOP_TO_MPL  # noqa: PLC0415
    registry = matplotlib.colormaps
    if name in registry:
        return registry[name], name, True
    spelled = {n.lower(): n for n in registry}.get(name.lower(), "")
    if spelled and name.lower() in _EXACT_LOWER:
        return registry[spelled], spelled, True
    for candidate in (_DESKTOP_TO_MPL.get(name, ""), spelled):
        if candidate in registry:
            return registry[candidate], candidate, False
    raise ValueError(f"Unknown colour map '{name}'.")


def resolve_cmap(name: str):
    """A matplotlib colour map for ``name`` (see ``resolve_cmap_info``)."""
    return resolve_cmap_info(name)[0]


def cmap_from_lut(lut: list[list[float]], name: str = "window"):
    """The window's own colours, as a ``ListedColormap`` of the table the client
    sampled (RGB in 0..1, lowest value first): exact for any viewer map, a
    hand-made one included. Raises ValueError for a table that is not N x 3 numbers
    in 0..1."""
    from matplotlib.colors import ListedColormap  # noqa: PLC0415
    try:
        table = np.asarray(lut, dtype=float)
    except (TypeError, ValueError):
        table = np.empty(0)
    if table.ndim != 2 or table.shape[1] != 3 or table.shape[0] < 2 \
            or not np.isfinite(table).all() or table.min() < 0.0 or table.max() > 1.0:
        raise ValueError("The colour table must be at least two rows of three numbers "
                         "between 0 and 1.")
    return ListedColormap(table, name=name or "window")


def figure_colour_maps(names: list[str]) -> dict[str, Any]:
    """What the dialog's colour-map list needs: for each of ``names`` that a figure
    can set, in the order given, whether it is drawn exactly or approximately and
    with which matplotlib map; and the matplotlib maps of ``EXTRA_CMAPS`` that the
    names do not already cover, so that nothing the one-click dialog offered is lost."""
    import matplotlib  # noqa: PLC0415
    maps = []
    for n in names:
        try:
            _cmap, drawn_as, exact = resolve_cmap_info(n)
        except ValueError:
            continue
        maps.append({"name": n, "exact": exact, "drawn_as": drawn_as})
    covered = {m["name"].lower() for m in maps}
    extra = [n for n in EXTRA_CMAPS if n in matplotlib.colormaps and n.lower() not in covered]
    return {"maps": maps, "extra": extra}


def check_font(family: str) -> str:
    """``family`` when matplotlib can set text in it. A name that is not installed
    would fall back silently to the default, and a figure for a journal must not
    say Times and print DejaVu: it is refused instead."""
    if family in GENERIC_FONTS:
        return family
    from matplotlib import font_manager  # noqa: PLC0415
    try:
        font_manager.findfont(family, fallback_to_default=False)
    except ValueError:
        raise ValueError(
            f"Font '{family}' is not installed on the backend: use sans-serif, serif or "
            "monospace, or a family that is.") from None
    return family


def _overlay_color(cmap, requested: str) -> str:
    """White over a dark colour map, black over a light one, unless asked."""
    if requested and requested != "auto":
        from matplotlib.colors import is_color_like  # noqa: PLC0415
        if not is_color_like(requested):
            raise ValueError(f"Unknown overlay colour '{requested}'.")
        return requested
    lum = np.asarray(cmap(np.linspace(0.0, 0.5, 16)))[:, :3] @ np.array([0.299, 0.587, 0.114])
    return "white" if float(lum.mean()) < 0.5 else "black"


def _png_size(png: bytes) -> tuple[int, int]:
    return struct.unpack(">II", png[16:24]) if png[:8] == b"\x89PNG\r\n\x1a\n" else (0, 0)


def _log_stretch(lo: float, hi: float):
    """The window's logarithm on the range [lo, hi] (both positive): colours evenly
    spaced in log10 of the value, ``log(x / lo) / log(hi / lo)``, as VTK's log10
    lookup table gives them. astropy's own ``LogStretch`` is a different curve
    (log(1 + a t) / log(1 + a) of the linear position), which is why it is not used."""
    from astropy.visualization import BaseStretch  # noqa: PLC0415
    span, decades = hi - lo, math.log(hi / lo)

    class _Log10Stretch(BaseStretch):
        def __call__(self, values, clip=True, out=None):
            v = np.asarray(values, dtype=float)
            x = np.maximum(lo + v * span, lo)
            res = np.log(x / lo) / decades
            if clip:
                res = np.clip(res, 0.0, 1.0)
            if out is not None:
                out[...] = res
                return out
            return res

        @property
        def inverse(self):
            class _Inverse(BaseStretch):
                def __call__(self, values, clip=True, out=None):
                    res = (lo * np.exp(np.asarray(values, dtype=float) * decades) - lo) / span
                    if clip:
                        res = np.clip(res, 0.0, 1.0)
                    if out is not None:
                        out[...] = res
                        return out
                    return res
            return _Inverse()

    return _Log10Stretch()


def _log_range(lo: float, hi: float, finite: np.ndarray) -> tuple[float, float]:
    """The range of a log stretch: ``lo`` and ``hi`` with a non-positive ``lo`` raised
    to a positive floor, as the window does (radio data are negative wherever there
    is only noise). The floor is the 1st percentile of the positive pixels, the
    window's own rule, or a millionth of the maximum when there are none."""
    if not hi > 0.0:
        raise ValueError("A log stretch needs a positive maximum: use another stretch "
                         "or raise the maximum.")
    if lo > 0.0:
        return lo, hi
    pos = finite[finite > 0.0]
    floor = float(np.percentile(pos, 1.0)) if pos.size else 0.0
    if not 0.0 < floor < hi:
        floor = hi * 1e-6
    return floor, hi


def _norm(data: np.ndarray, req):
    """The colour normalisation: the range of the window (vmin/vmax) or the
    percentile clip, then the stretch. Built from astropy's ImageNormalize and
    stretch classes, which keep their names across versions (simple_norm renamed
    its range arguments). ``log`` is the window's pure logarithm (``_log_stretch``)."""
    from astropy.visualization import (  # noqa: PLC0415
        AsinhStretch, ImageNormalize, LinearStretch, PercentileInterval,
        PowerStretch, SinhStretch, SqrtStretch)
    stretches = {"linear": LinearStretch, "sqrt": SqrtStretch,
                 "asinh": AsinhStretch, "sinh": SinhStretch,
                 "squared": lambda: PowerStretch(2.0),   # the viewer's Square stretch
                 "power": lambda: PowerStretch(req.gamma)}
    if req.stretch not in stretches and req.stretch != "log":
        raise ValueError(f"Unknown stretch '{req.stretch}': use one of {', '.join(STRETCHES)}.")
    finite = data[np.isfinite(data)]
    if finite.size == 0:
        raise ValueError("The image has no finite pixel to draw.")
    if req.vmin is None and req.vmax is None:
        lo, hi = PercentileInterval(req.percent).get_limits(finite)
    else:
        lo = float(req.vmin) if req.vmin is not None else float(finite.min())
        hi = float(req.vmax) if req.vmax is not None else float(finite.max())
    if not lo < hi:
        raise ValueError("The range needs a minimum below the maximum.")
    if req.stretch == "log":
        lo, hi = _log_range(lo, hi, finite)
        return ImageNormalize(vmin=lo, vmax=hi, stretch=_log_stretch(lo, hi), clip=False)
    # No clip=True here: astropy's clip drops the mask, so a blank pixel (outside the
    # image disc) would come out as the top colour. The data are clipped to the range
    # by ``_masked`` instead, which keeps the blanks blank.
    return ImageNormalize(vmin=lo, vmax=hi, stretch=stretches[req.stretch](), clip=False)


def _masked(data: np.ndarray, norm) -> np.ma.MaskedArray:
    """``data`` as drawn: a pixel below or above the range is the lowest or highest
    colour (not a negative number for a stretch such as sqrt, log or power to turn
    into a hole), and a blank (NaN) pixel stays masked, so it takes the colour map's
    bad colour."""
    # One copy of the picture (a large image is held once more here, not twice): the
    # masked array owns its data, which are clipped in place.
    if data.dtype.kind != "f":
        data = data.astype(np.float32)
    out = np.ma.masked_invalid(data, copy=True)
    np.clip(out.data, norm.vmin, norm.vmax, out=out.data)
    return out


def _with_blank_colour(cmap):
    """A copy of ``cmap`` whose bad colour is transparent: blank pixels leave the
    background (white) of the page, in the raster and in the vector files, instead
    of the colour map's own bad colour or its top colour. A copy, because the
    registry's maps are shared."""
    return cmap.with_extremes(bad=(1.0, 1.0, 1.0, 0.0))


# Text stays text in the vector files: SVG keeps <text> elements (editable in a
# journal's or an editor's tools), PDF and EPS embed TrueType (42), not Type 3 glyph
# outlines. Set around the save, not in the global rc.
_VECTOR_TEXT_RC = {"svg.fonttype": "none", "pdf.fonttype": 42, "ps.fonttype": 42}


def _shorten_horizontal_ticks(cbar, fig, tick_size: float, family: str) -> None:
    """Fewer, shorter tick labels on a horizontal colour bar. Its labels sit side by
    side, so a range such as -1.4e-4..1.75e-4 printed in full (-0.00015, -0.00010) runs
    them together at the ends: the number of ticks follows the bar's length and the
    common power of ten moves to one multiplier at the end of the bar."""
    from astropy.visualization import LinearStretch  # noqa: PLC0415
    from matplotlib.ticker import FixedLocator, MaxNLocator, ScalarFormatter  # noqa: PLC0415
    length_pt = cbar.ax.get_position().width * fig.get_figwidth() * 72.0
    # A label of a short number is about six characters of 0.6 em; keep a gap as wide.
    nbins = int(max(2, min(8, length_pt // (8.0 * tick_size))))
    fmt = ScalarFormatter()   # plain text, so the family asked for applies to it
    fmt.set_powerlimits((-3, 4))
    stretch = getattr(cbar.norm, "stretch", None)
    if stretch is None or isinstance(stretch, LinearStretch):
        cbar.locator = MaxNLocator(nbins=nbins)
    else:
        # The bar's axis is stretched (log, sqrt, ...): ticks evenly spaced in data
        # would crowd at one end, so they are evenly spaced along the bar instead.
        n = max(2, min(nbins, 5))
        cbar.locator = FixedLocator(cbar.norm.inverse(np.linspace(0.0, 1.0, n)))
    cbar.formatter = fmt
    cbar.update_ticks()
    cbar.ax.xaxis.get_offset_text().set(fontsize=tick_size, fontfamily=family)


def _space_vertical_ticks(cbar, fig, tick_size: float) -> None:
    """Tick labels of a vertical colour bar whose axis is stretched (power, sqrt, log...):
    evenly spaced in data they crowd at one end of the bar, where two labels run into
    each other. Their number follows the bar's height and they are evenly spaced along
    the bar instead, as on a horizontal one (``_shorten_horizontal_ticks``)."""
    from astropy.visualization import LinearStretch  # noqa: PLC0415
    from matplotlib.ticker import FixedLocator, ScalarFormatter  # noqa: PLC0415
    stretch = getattr(cbar.norm, "stretch", None)
    if stretch is None or isinstance(stretch, LinearStretch):
        return   # a linear bar's own locator already follows its height
    height_pt = cbar.ax.get_position().height * fig.get_figheight() * 72.0
    # A label is a line of text high; keep a gap as tall.
    n = int(max(2, min(6, height_pt // (3.0 * tick_size))))
    fmt = ScalarFormatter()
    fmt.set_powerlimits((-3, 4))
    cbar.locator = FixedLocator(cbar.norm.inverse(np.linspace(0.0, 1.0, n)))
    cbar.formatter = fmt
    cbar.update_ticks()


def _set_ticks(coords, native: str, req) -> None:
    """Tick label format of a WCSAxes coordinate pair (longitude, latitude)."""
    if req.tick_format == "auto":
        return
    equatorial = native in ("fk5", "icrs", "fk4")
    if req.tick_format == "degrees":
        fmts = ("d.dd", "d.dd")
    else:
        fmts = ("hh:mm:ss" if equatorial else "dd:mm:ss", "dd:mm:ss")
    for c, f in zip((coords[0], coords[1]), fmts):
        c.set_major_formatter(f)


_SCALE_BLOCK_ROWS = 512


def scaled_values(data: np.ndarray, req) -> np.ndarray:
    """``data`` in the unit the window shows: the file's values times the request's
    ``value_scale`` (1 draws them as they are, without a copy). One rounding, in
    double, in blocks of rows, so the only whole-image allocation is the result
    (the dtype of ``data`` when it is floating, else float64)."""
    scale = float(getattr(req, "value_scale", 1.0) or 1.0)
    if scale == 1.0:
        return data
    out = np.empty(data.shape, dtype=data.dtype if data.dtype.kind == "f" else np.float64)
    for r0 in range(0, data.shape[0], _SCALE_BLOCK_ROWS):
        rows = slice(r0, r0 + _SCALE_BLOCK_ROWS)
        np.multiply(data[rows], scale, out=out[rows], dtype=np.float64, casting="same_kind")
    return out


def colorbar_text(req, header) -> str:
    """The colour bar's label: the one typed, else the unit the window shows (when it
    is not the file's), else BUNIT."""
    if req.colorbar_label:
        return req.colorbar_label
    scale = float(getattr(req, "value_scale", 1.0) or 1.0)
    shown = str(getattr(req, "value_unit", "") or "").strip()
    if scale != 1.0:
        # Never name the file's unit over values in another one.
        return shown or "value"
    return shown or str(header.get("BUNIT", "")).strip() or "value"


#: The most pixels a composite may have before it is read (a PNG that large would
#: cost more memory than the figure can use).
MAX_RGB_PIXELS = 150_000_000


def decode_rgb(req, drawn_side: int) -> np.ndarray | None:
    """The composite the window sent, as an H x W x 4 uint8 array in the image's own
    orientation (row 0 at the bottom, for ``origin="lower"``), or None.

    A picture larger than the figure draws it (``drawn_side`` pixels on the longest
    side) is reduced before it is converted, so a big composite costs no more than
    the figure needs.
    """
    text = getattr(req, "rgb_png_base64", "") or ""
    if not text:
        return None
    from PIL import Image  # noqa: PLC0415
    try:
        with Image.open(io.BytesIO(base64.b64decode(text))) as picture:
            if picture.width * picture.height > MAX_RGB_PIXELS:
                raise ValueError(f"the picture has {picture.width} x {picture.height} pixels, "
                                 f"more than {MAX_RGB_PIXELS // 10**6} million")
            side = max(int(drawn_side), 200)
            if max(picture.size) > side:
                picture.thumbnail((side, side), Image.Resampling.BILINEAR)
            return np.asarray(picture.convert("RGBA"))[::-1]   # a view: the PNG starts at the top
    except Exception as exc:  # noqa: BLE001 - a bad picture is the caller's to hear about
        raise ValueError(f"The RGB composite could not be read: {exc}") from exc


def _level_with_image(ax, bars, side: str) -> None:
    """Make each colour bar as long as the image beside it, not as long as the slot the
    axes were given. A picture that is wider than tall in a slot (or taller than wide) is
    drawn smaller than its axes box, and a bar laid along the whole box runs past the
    picture, under the x axis and over its labels. The bar keeps its place across the
    figure and takes the picture's extent along it."""
    ax.apply_aspect()   # the picture's own position, which matplotlib settles only at draw time
    pic = ax.get_position()
    for bar_ax in bars:
        # fig.colorbar gives the bar a 20:1 box aspect, which would shrink it again inside
        # the position set here when the figure is drawn.
        bar_ax.set_box_aspect(None)
        box = bar_ax.get_position()
        if side in ("left", "right"):
            bar_ax.set_position([box.x0, pic.y0, box.width, pic.height])
        else:
            bar_ax.set_position([pic.x0, box.y0, pic.width, box.height])


_TITLE_FLOOR = 0.6   # a colour-bar title shrinks to this share of its size, no further


_MIN_LINE = 12   # characters: a word this long or shorter is never cut inside


def _title_pieces(text: str, room: int) -> list[str]:
    """``text`` cut into the pieces a line may be broken between: its words, each with the
    space after it. Only a word longer than ``room`` (the room a line has) is cut further: first
    after its ``_``, ``-`` and ``.`` (a file-style name has no spaces), and a piece that is
    still longer is cut every ``room`` characters, as a last resort. A word that fits a line
    is never cut, whatever the number of lines asked for."""
    import re  # noqa: PLC0415
    pieces: list[str] = []
    for word in re.findall(r"\S+\s*", text):
        if len(word.rstrip()) <= room:
            pieces.append(word)
            continue
        for part in re.findall(r"[^_.\-\s]*[_.\-\s]+|[^_.\-\s]+", word):
            while len(part.rstrip()) > room:
                pieces.append(part[:room])
                part = part[room:]
            pieces.append(part)
    return pieces


def _balanced_lines(text: str, count: int) -> str:
    """``text`` broken into at most ``count`` lines of about one length, at its spaces. Only a
    word too long for a line (more than the target length, and than ``_MIN_LINE``) is broken
    inside, after its ``_``, ``-`` or ``.`` and then, last of all, mid-word."""
    count = max(count, 1)
    target = len(text) / count
    pieces = _title_pieces(text, max(int(math.ceil(target)), _MIN_LINE))
    if count < 2 or len(pieces) < 2:
        return text
    lines: list[str] = []
    current = ""
    for piece in pieces:
        grown = len((current + piece).rstrip())
        # Break where the line is closer to the target than it would be with the piece added
        # (a space at a line's end is not part of its length).
        if current and len(lines) < count - 1 and grown - target > target - len(current.rstrip()):
            lines.append(current.strip())
            current = piece
        else:
            current += piece
    lines.append(current.strip())
    return "\n".join(line for line in lines if line)


def _fit_bar_title(cbar, fig, size: float, side: str) -> None:
    """Make a colour bar's title fit the figure. A bar is levelled with the picture, so
    beside a wide, short picture it is short, and its vertical "name (unit)" is longer than
    the figure is tall: it ran off the top and the bottom. The title is set on two lines
    (name, then unit); if that is still too long, the whole title is wrapped (at its spaces, then
    after any ``_``, ``-`` or ``.``, then inside a word); as a
    last resort the font shrinks, down to a floor. The room is what the figure leaves on
    both sides of the bar's centre, since the title is centred on the bar."""
    label = cbar.long_axis.label
    # Fitted again after the bars have moved, so it starts from the title as it was set.
    if not hasattr(label, "_visivo_title"):
        label._visivo_title = label.get_text()
    text = label._visivo_title
    if not text:
        return
    label.set_text(text)
    label.set_fontsize(size)
    renderer = _text_renderer(fig)
    horizontal = side in ("top", "bottom")
    bar = cbar.ax.get_window_extent(renderer)
    span = fig.bbox.width if horizontal else fig.bbox.height
    centre = (bar.x0 + bar.x1) / 2.0 if horizontal else (bar.y0 + bar.y1) / 2.0
    room = 0.98 * max(0.0, min(span, 2.0 * min(centre, span - centre)))

    def length() -> float:
        extent = label.get_window_extent(renderer)
        return extent.width if horizontal else extent.height

    name, sep, unit = text.rpartition(" (")
    has_unit = bool(sep) and text.endswith(")") and "\n" not in text
    if not has_unit:
        name, unit = text, ""
    candidates = [text]
    if has_unit:
        candidates.append(f"{name}\n({unit}")
    # The whole title wrapped, the unit kept with the name where it fits.
    candidates += [_balanced_lines(text, count) for count in (2, 3, 4, 6)]
    shortest, shortest_length = text, float("inf")
    for candidate in dict.fromkeys(candidates):
        label.set_text(candidate)
        measured = length()
        if measured <= room:
            return
        if measured < shortest_length:
            shortest, shortest_length = candidate, measured
    label.set_text(shortest)
    if shortest_length > 0.0:
        label.set_fontsize(max(size * _TITLE_FLOOR, size * room / shortest_length))


def _bar_titles_overflow(fig, cbars) -> bool:
    """Whether any colour bar, after the bars are laid out, still leaves the figure: its title
    (too long even at its smallest size, or several lines thick past the figure's edge when
    there is no room left to bring it back) or the bar itself with its tick labels (a row of
    bars wider than the figure). The renderer is the one the figure is saved with, and the
    check runs on the layout that is saved, so the note and the file cannot disagree."""
    renderer = _text_renderer(fig)
    figure = fig.bbox
    for cbar in cbars:
        # The bar with its ticks and its label, which settles the label's place beside the ticks.
        box = cbar.ax.get_tightbbox(renderer)
        # Within a pixel of the edge counts: ink drawn there reaches the file's edge row.
        if (box.x0 < figure.x0 + 1.0 or box.x1 > figure.x1 - 1.0
                or box.y0 < figure.y0 + 1.0 or box.y1 > figure.y1 - 1.0):
            return True
    return False


_TITLE_OVERFLOW_NOTE = ("A colour bar or its title does not fit the figure (a title is shrunk "
                        "to 60 % of its size at most): make the figure larger or the title "
                        "shorter.")


def _save_kwargs(fig, dpi: int, fmt: str, crop: bool) -> dict[str, Any]:
    """How the figure is saved. With Crop the canvas is the tight box of what is drawn, and
    matplotlib trims a vertical title to the length of its bar when it counts the layout, so a
    title longer than its bar would be cut at both ends: the titles are named as extra artists,
    which are counted whole. Naming extra artists replaces matplotlib's own list (every visible
    child of the figure), so that list is kept and the titles are added to it: otherwise the
    crop ignores imported text and region labels and cuts them (#1016)."""
    kwargs: dict[str, Any] = {"dpi": dpi, "format": fmt}
    if crop:
        kwargs["bbox_inches"] = "tight"
        # Notes are kept out of the layout (so they never move the axes), which also keeps
        # them out of the default list: a note past the picture's edge is named here (#1019).
        notes = [t for ax in fig.axes for t in ax.texts if t.get_visible()]
        extras = [*fig.get_default_bbox_extra_artists(), *getattr(fig, "_visivo_bar_titles", [])]
        kwargs["bbox_extra_artists"] = [*extras, *(t for t in notes if t not in extras)]
    return kwargs


def _text_renderer(fig):
    """A renderer to measure text and boxes with. A raster figure has its own (the one it is
    saved with). A vector figure (SVG, PDF) must not get a page-sized pixel buffer only to be
    measured: a one-pixel Agg renderer measures the same text at the figure's dpi."""
    from matplotlib.backends.backend_agg import FigureCanvasAgg, RendererAgg  # noqa: PLC0415
    if isinstance(fig.canvas, FigureCanvasAgg):
        return fig.canvas.get_renderer()
    return RendererAgg(1, 1, fig.dpi)


def _settle_bar_titles(fig, ax, cbars, size: float, side: str) -> None:
    """Fit every bar title, move the bars clear of the labels, and fit again: the room a
    title has is what the figure leaves on both sides of the bar's centre, and bringing
    the block back inside the figure moves that centre. A few rounds settle it."""
    bars = [cbar.ax for cbar in cbars]
    fig._visivo_bar_titles = [*getattr(fig, "_visivo_bar_titles", []),
                              *(cbar.long_axis.label for cbar in cbars)]
    for _ in range(3):
        for cbar in cbars:
            _fit_bar_title(cbar, fig, size, side)
        _clear_of_labels(fig, ax, bars, side)
    # The last move may have shifted the bars again: the titles are fitted to where they are.
    for cbar in cbars:
        _fit_bar_title(cbar, fig, size, side)


def _clear_of_labels(fig, ax, bars, side: str, gap_pt: float = 5.0) -> None:
    """Move each colour bar outward until it is clear of the axes' tick labels and axis
    label on its side (and of the bars nearer the picture, with their own labels). The gap
    matplotlib leaves is a fraction of the slot, which a long y label or sexagesimal ticks
    can exceed: the "Galactic latitude" label ran through a bar on the left. The title is
    left out: above a top bar it is placed beyond the bar on purpose."""
    renderer = _text_renderer(fig)
    to_fig = fig.transFigure.inverted()

    def extent(artist_ax):
        title_shown = ax.title.get_visible()
        ax.title.set_visible(False)
        try:
            return to_fig.transform_bbox(artist_ax.get_tightbbox(renderer))
        finally:
            ax.title.set_visible(title_shown)

    fw, fh = fig.get_size_inches() * 72.0
    boundary = extent(ax)
    for bar_ax in bars:
        box = bar_ax.get_position()
        if side == "left":
            shift = boundary.x0 - gap_pt / fw - box.x1
            if shift < 0.0:
                bar_ax.set_position([box.x0 + shift, box.y0, box.width, box.height])
        elif side == "right":
            shift = boundary.x1 + gap_pt / fw - box.x0
            if shift > 0.0:
                bar_ax.set_position([box.x0 + shift, box.y0, box.width, box.height])
        elif side == "top":
            shift = boundary.y1 + gap_pt / fh - box.y0
            if shift > 0.0:
                bar_ax.set_position([box.x0, box.y0 + shift, box.width, box.height])
        else:
            shift = boundary.y0 - gap_pt / fh - box.y1
            if shift < 0.0:
                bar_ax.set_position([box.x0, box.y0 + shift, box.width, box.height])
        boundary = to_fig.transform_bbox(bar_ax.get_tightbbox(renderer))   # the next bar clears its labels

    # What moving the bars out took of the margin: the whole block (picture, labels, bars and
    # their labels, the title too) is brought back into the figure when it has the room.
    block = to_fig.transform_bbox(ax.get_tightbbox(renderer))
    for bar_ax in bars:
        block = type(block).union([block, to_fig.transform_bbox(bar_ax.get_tightbbox(renderer))])
    # With a little margin: a title that only just fits would touch the edge of the file.
    mx, my = 3.0 / fw, 3.0 / fh
    dx = mx - block.x0 if block.x0 < mx else min(0.0, 1.0 - mx - block.x1)
    dy = my - block.y0 if block.y0 < my else min(0.0, 1.0 - my - block.y1)
    # Not past the room the other side has.
    dx = min(dx, 1.0 - block.x1) if dx > 0.0 else max(dx, -block.x0)
    dy = min(dy, 1.0 - block.y1) if dy > 0.0 else max(dy, -block.y0)
    if dx or dy:
        for target in [ax, *bars]:
            at = target.get_position()
            target.set_position([at.x0 + dx, at.y0 + dy, at.width, at.height])


def _channel_norm(channel):
    """The colour normalisation of one RGB channel's bar: its range and stretch through
    ``_norm``, the figure's own, so a log or asinh layer has a log or asinh legend.
    ``_norm`` takes the data for a percentile clip and for the floor of a log range
    whose minimum is not positive; a channel has no pixels here, only its range, so a
    sample that spans the range stands in for them. A range or stretch that cannot be
    drawn (an unusable range, a log of a negative maximum) falls back to the linear bar
    over 0..1 that the channel got before it carried a stretch."""
    from types import SimpleNamespace  # noqa: PLC0415

    lo, hi = float(channel.vmin), float(channel.vmax)
    if not (np.isfinite(lo) and np.isfinite(hi)) or lo >= hi:
        lo, hi = 0.0, 1.0
    spec = SimpleNamespace(stretch=channel.stretch, gamma=channel.gamma,
                           vmin=lo, vmax=hi, percent=100.0)
    try:
        return _norm(np.linspace(lo, hi, 1025), spec)
    except ValueError:
        return _norm(np.linspace(lo, hi, 1025), SimpleNamespace(
            stretch="linear", gamma=1.0, vmin=lo, vmax=hi, percent=100.0))


def _channel_bars(fig, ax, channels, req, family: str, notes: list[str] | None = None) -> None:
    """One small colour bar per channel, side by side to the right of the plot (or on
    the side the figure's colour bar is set to), outside the axes: never over the data."""
    from matplotlib.cm import ScalarMappable  # noqa: PLC0415
    from matplotlib.colors import LinearSegmentedColormap  # noqa: PLC0415

    side = req.colorbar_position
    parents = [ax]   # each bar is placed beyond the plot and the bars already there
    placed = []
    for index, channel in enumerate(channels):
        cmap = LinearSegmentedColormap.from_list(
            f"rgb_channel_{index}", [channel.low_color, channel.high_color])
        mappable = ScalarMappable(norm=_channel_norm(channel), cmap=cmap)
        # The first bar leaves the room the axes' labels take; the next ones leave the
        # room of the previous bar's tick labels and title.
        pad = ({"right": 0.04, "left": 0.16, "bottom": 0.14, "top": 0.04}[side]
               if index == 0 else {"right": 0.16, "left": 0.16, "bottom": 0.2, "top": 0.14}[side])
        cbar = fig.colorbar(mappable, ax=parents, location=side, fraction=0.04, pad=pad)
        parents.append(cbar.ax)
        placed.append(cbar)
        label = channel.name or f"Channel {index + 1}"
        if channel.unit:
            label = f"{label} ({channel.unit})"
        cbar.set_label(label, fontsize=req.colorbar_label_size, fontfamily=family)
        cbar.ax.tick_params(labelsize=req.tick_size)
    # Level first: a horizontal bar's ticks are chosen for its length, and levelling
    # changes it.
    _level_with_image(ax, [cbar.ax for cbar in placed], side)
    for cbar in placed:
        if side in ("bottom", "top"):
            _shorten_horizontal_ticks(cbar, fig, req.tick_size, family)
        else:
            _space_vertical_ticks(cbar, fig, req.tick_size)
        for lab in cbar.ax.get_yticklabels() + cbar.ax.get_xticklabels():
            lab.set_fontfamily(family)
    _settle_bar_titles(fig, ax, placed, req.colorbar_label_size, side)
    # With Crop the canvas grows to hold the titles, so only an uncropped figure can lose them.
    if (notes is not None and not getattr(req, "crop", False)
            and _bar_titles_overflow(fig, placed)):
        notes.append(_TITLE_OVERFLOW_NOTE)


def render(data: np.ndarray, header, wcs, beam, req, *, output_path: str | None,
           preview: bool) -> dict[str, Any]:
    """Draw the figure of ``req`` for ``data``. With ``output_path`` it is written
    there in the format of the extension; with None the PNG is returned in the
    result as ``png_base64`` (the preview)."""
    from matplotlib.figure import Figure  # noqa: PLC0415

    fmt = format_of(output_path) if output_path else "png"
    notes: list[str] = []
    if req.lut:
        base = cmap_from_lut(req.lut, req.cmap)
    else:
        base, drawn_as, exact = resolve_cmap_info(req.cmap)
        if not exact:
            notes.append(f"Colour map '{req.cmap}' is drawn with matplotlib's '{drawn_as}', "
                         "close to but not the same as the window's map.")
    cmap = _with_blank_colour(base)
    family = check_font(req.font_family)
    # The raster's pixels along its longest side, for reducing a composite to what
    # the figure can show.
    figure_dpi = float(req.dpi)
    if preview:
        figure_dpi = max(20.0, min(figure_dpi, req.preview_px / max(req.width_in, req.height_in)))
    rgb = decode_rgb(req, int(max(req.width_in, req.height_in) * figure_dpi))
    # Over a composite the marks are white, as over any dark picture; the dialog's
    # colour map and stretch do not apply to it (the dialog lists the channels instead).
    color = "white" if (rgb is not None and req.overlay_color == "auto") \
        else _overlay_color(cmap, req.overlay_color)
    height, width = data.shape
    # A very large image is decimated for a preview before anything is measured on
    # it: the layout is what a preview shows, and percentiles of 400 Mpixel cost
    # seconds. The axes stay in the full image's pixels (extent).
    shown, extent = data, None
    if preview and max(data.shape) > PREVIEW_DECIMATE_ABOVE:
        step = int(np.ceil(max(data.shape) / PREVIEW_DECIMATE_ABOVE))
        shown, extent = data[::step, ::step], (-0.5, width - 0.5, -0.5, height - 0.5)
    # The values as the window shows them: in the unit it was asked to show, which is
    # not the file's when Units > Show as is set (issue #856); the range (vmin/vmax)
    # the client sends is in that unit too. Only what is drawn is scaled, after the
    # preview's decimation.
    if rgb is None:
        shown = scaled_values(shown, req)
        norm = _norm(shown, req)
    else:
        norm = None

    dpi = figure_dpi
    # The cap is on the raster that is held in memory; a vector file is as large as
    # its content, not its size.
    if fmt == "png" and req.width_in * req.height_in * dpi * dpi > MAX_FIGURE_PIXELS:
        raise ValueError(
            f"{req.width_in:g} x {req.height_in:g} in at {int(dpi)} dpi is more than "
            f"{MAX_FIGURE_PIXELS // 1_000_000} megapixels: lower the size or the dpi.")

    has_celestial = bool(wcs.has_celestial)
    native = ""
    if has_celestial:
        from .regions import native_frame_name  # noqa: PLC0415
        try:
            native = native_frame_name(wcs.celestial)
        except ValueError:
            native = ""
    frame = req.frame if req.frame != "native" else native
    overlay_frame = frame if (has_celestial and frame and frame != native) else ""

    with _LOCK:
        fig = Figure(figsize=(req.width_in, req.height_in), dpi=dpi)
        ax = fig.add_subplot(1, 1, 1, projection=wcs) if has_celestial else fig.add_subplot(1, 1, 1)
        shown_frame = overlay_frame or native
        lon_name, lat_name = {
            "galactic": ("Galactic longitude", "Galactic latitude"),
            "ecliptic": ("Ecliptic longitude", "Ecliptic latitude"),
        }.get(shown_frame, ("Right Ascension", "Declination"))
        if has_celestial:
            ax.set_xlabel(req.xlabel or lon_name, fontsize=req.label_size, fontfamily=family)
            ax.set_ylabel(req.ylabel or lat_name, fontsize=req.label_size, fontfamily=family)
            _set_ticks(ax.coords, native, req)
            for c in (ax.coords[0], ax.coords[1]):
                c.set_ticklabel(size=req.tick_size, family=family)
            if overlay_frame:
                # The native ticks give way to those of the frame asked for, which
                # are drawn on the same edges (astropy's coordinate overlay).
                # An instance, not the name: astropy has no frame called "ecliptic".
                from .regions import sky_frame  # noqa: PLC0415
                ov_axes = ax.get_coords_overlay(sky_frame(overlay_frame))
                for c in (ax.coords[0], ax.coords[1]):
                    c.set_ticks_visible(False)
                    c.set_ticklabel_visible(False)
                    c.set_axislabel("")
                ov_axes[0].set_axislabel(req.xlabel or lon_name, size=req.label_size,
                                         family=family)
                ov_axes[1].set_axislabel(req.ylabel or lat_name, size=req.label_size,
                                         family=family)
                _set_ticks(ov_axes, overlay_frame, req)
                # Longitude along the bottom and latitude up the left, where the
                # native labels were, whatever the angle between the two grids.
                for c, side in ((ov_axes[0], "b"), (ov_axes[1], "l")):
                    c.set_ticklabel(size=req.tick_size, family=family)
                    c.set_ticks_position(side)
                    c.set_ticklabel_position(side)
                    c.set_axislabel_position(side)
                    c.set_axislabel_visibility_rule("always")
                if req.add_grid:
                    ov_axes.grid(color=color, ls=":", alpha=0.5)
            elif req.add_grid:
                ax.coords.grid(True, color=color, ls=":", alpha=0.5)
        else:
            ax.set_xlabel(req.xlabel or "X (pixels)", fontsize=req.label_size, fontfamily=family)
            ax.set_ylabel(req.ylabel or "Y (pixels)", fontsize=req.label_size, fontfamily=family)
            ax.tick_params(labelsize=req.tick_size)
            for lab in (*ax.get_xticklabels(), *ax.get_yticklabels()):
                lab.set_fontfamily(family)

        if rgb is not None:
            # The composite is on the same sky as the image, whatever its pixel count
            # (a preview is decimated): the extent puts it on the image's own pixels.
            im = ax.imshow(rgb, origin="lower", extent=(-0.5, width - 0.5, -0.5, height - 0.5))
        else:
            im = ax.imshow(_masked(shown, norm), origin="lower", cmap=cmap, norm=norm,
                           extent=extent)
        # The limits are the image's from here on: overlays that leave it (a contour
        # of a larger map) must not widen them, and the corners the beam, scale bar
        # and compass are put in are the image's.
        ax.set_xlim(-0.5, width - 0.5)
        ax.set_ylim(-0.5, height - 0.5)
        ax.set_autoscale_on(False)
        if req.title:
            ax.set_title(req.title, fontsize=req.title_size, fontfamily=family)

        drawn_regions = 0
        if req.regions:
            drawn_regions = _draw_overlays(ax, req.regions, wcs, has_celestial, color,
                                           req.label_size, notes)
        if req.beam:
            ov.draw_beam(ax, wcs, beam, req.beam_position, color, notes)
        if req.scale_bar:
            ov.draw_scale_bar(ax, wcs, req.scale_bar_length, req.scale_bar_unit,
                              req.scale_bar_position, color, req.label_size, notes)
        if req.compass:
            ov.draw_compass(ax, wcs, overlay_frame, req.compass_position, color, req.label_size, notes)

        if req.add_colorbar and rgb is not None:
            # One bar per channel instead of the single bar of a colour map.
            _channel_bars(fig, ax, req.rgb_channels, req, family, notes)
            if req.colorbar_position == "top" and req.title:
                ax.set_title(req.title, fontsize=req.title_size, fontfamily=family,
                             pad=0.046 * req.height_in * 72
                             + 2.4 * (req.tick_size + req.colorbar_label_size) + 8)
        elif req.add_colorbar:
            # The gap to the axes holds that side's tick labels and axis label.
            pad = {"right": 0.04 if has_celestial and not overlay_frame else 0.07,
                   "left": 0.16, "bottom": 0.14, "top": 0.04}[req.colorbar_position]
            cbar = fig.colorbar(im, ax=ax, location=req.colorbar_position, fraction=0.046, pad=pad)
            if req.colorbar_position == "top" and req.title:
                # The title goes above the bar, its ticks and its label.
                ax.set_title(req.title, fontsize=req.title_size, fontfamily=family,
                             pad=0.046 * req.height_in * 72
                             + 2.4 * (req.tick_size + req.colorbar_label_size) + 8)
            cbar.set_label(colorbar_text(req, header),
                           fontsize=req.colorbar_label_size, fontfamily=family)
            cbar.ax.tick_params(labelsize=req.tick_size)
            # Level first: a horizontal bar's ticks are chosen for its length.
            _level_with_image(ax, [cbar.ax], req.colorbar_position)
            if req.colorbar_position in ("bottom", "top"):
                _shorten_horizontal_ticks(cbar, fig, req.tick_size, family)
            for lab in cbar.ax.get_yticklabels() + cbar.ax.get_xticklabels():
                lab.set_fontfamily(family)
            _settle_bar_titles(fig, ax, [cbar], req.colorbar_label_size, req.colorbar_position)
            if not req.crop and _bar_titles_overflow(fig, [cbar]):
                notes.append(_TITLE_OVERFLOW_NOTE)

        # The notes are sized last, from the picture's final size in the figure.
        ov.scale_annotations(ax)
        buf = io.BytesIO()
        kwargs = _save_kwargs(fig, dpi, fmt, bool(req.crop))
        import matplotlib  # noqa: PLC0415
        with matplotlib.rc_context(_VECTOR_TEXT_RC):
            if output_path:
                fig.savefig(output_path, **kwargs)
            else:
                fig.savefig(buf, **kwargs)
        # Figure() is not in pyplot's registry, so there is nothing to close.

    out: dict[str, Any] = {"format": fmt, "notes": notes, "regions_drawn": drawn_regions,
                           "width": int(width), "height": int(height), "has_wcs": has_celestial}
    if output_path is None:
        png = buf.getvalue()
        out["png_base64"] = base64.b64encode(png).decode("ascii")
        out["png_width"], out["png_height"] = _png_size(png)
    return out


def _draw_overlays(ax, regions: list[dict[str, Any]], wcs, has_celestial: bool, color: str,
                   font_size: float, notes: list[str]) -> int:
    """Bring sky regions to image pixels (``regions.convert_regions``) and draw all."""
    from . import regions as R  # noqa: PLC0415
    if ov.count_points(regions) > ov.MAX_OVERLAY_POINTS:
        raise ValueError(
            f"The overlays have more than {ov.MAX_OVERLAY_POINTS // 1_000_000} million vertices: "
            "raise the lowest contour level or smooth the image.")
    diags: list = []
    px = R.convert_regions(regions, to_frame="image", wcs=wcs if has_celestial else None,
                           origin=1, diagnostics=diags,
                           no_wcs_reason="the image has no sky coordinates")
    if diags:
        notes.append(f"{len(diags)} overlay(s) could not be placed on the image.")
    n = ov.draw_regions(ax, px, default_color=color, font_size=font_size)
    if n < len(px):
        notes.append(f"{len(px) - n} overlay(s) were not drawn (malformed or unsupported).")
    return n
