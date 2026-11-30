"""The figure of an object's projected maps side by side (issue #393).

The maps themselves are ``particle_raytrace.projected_maps`` in physical units
(``projected_units``); this module draws them as one row: each in its own
colour map on a logarithmic scale, a colour bar in the quantity's unit, the
redshift in the title and a scale bar in physical kpc. It builds on
``matplotlib.figure.Figure`` (no ``pyplot``, no global state), as
``publication_figure`` does, and shares its lock: font lookup is shared.
"""
from __future__ import annotations

import io
import math

import numpy as np

from . import publication_figure as pf

#: Colour map by the quantity's name (a Gadget gas component's own names), else
#: the map's kind. Matplotlib's names: the desktop's registry samples the same
#: tables, so a pane and the figure agree on the look.
_CMAPS = {"temperature": "magma", "temp": "magma", "entropy": "viridis",
          "sound_speed": "cividis"}
_KIND_CMAP = {"surface_density": "inferno", "weighted_mean": "viridis"}

#: What a unit is written as on a colour bar (mathtext).
_UNIT_TEX = {"Msun/kpc^2": r"M$_\odot$ kpc$^{-2}$", "kpc^-2": r"kpc$^{-2}$",
             "keV cm^2": r"keV cm$^2$", "K": "K", "km/s": r"km s$^{-1}$",
             "g/cm^3": r"g cm$^{-3}$", "erg/g": r"erg g$^{-1}$"}

#: A panel's title: what the quantity is and how it was averaged.
_TITLES = {"surface_density": "Surface density", "temperature": "Temperature",
           "entropy": "Entropy", "sound_speed": "Sound speed", "n_h": "Hydrogen density"}


def default_cmap(kind: str, field: str | None) -> str:
    return _CMAPS.get((field or "").lower()) or _KIND_CMAP.get(kind, "viridis")


def panel_title(kind: str, field: str | None, weighting: str) -> str:
    """"Surface density", or "Temperature (mass-weighted)" for a weighted mean."""
    if kind == "surface_density":
        return _TITLES["surface_density"]
    name = _TITLES.get((field or "").lower(), (field or "Quantity").replace("_", " ").capitalize())
    return f"{name} ({weighting}-weighted)"


def nice_length(target: float) -> float:
    """The 1, 2 or 5 × 10^n at or just under ``target`` (a scale bar's length);
    0 for a target that is not a positive number."""
    if not (target > 0.0) or not math.isfinite(target):
        return 0.0
    exponent = math.floor(math.log10(target))
    for step in (5.0, 2.0, 1.0):
        if step * 10.0 ** exponent <= target:
            return step * 10.0 ** exponent
    return 10.0 ** exponent


def colour_limits(data: np.ndarray, *, low: float = 1.0, high: float = 99.9) -> tuple[float, float]:
    """The logarithmic scale of a map: the ``low``-th to ``high``-th percentile
    of its lit (finite, positive) pixels. A flat or empty map gets a decade."""
    lit = data[np.isfinite(data) & (data > 0)]
    if not lit.size:
        return 1.0, 10.0
    lo, hi = (float(v) for v in np.percentile(lit, [low, high]))
    if not hi > lo:
        hi = lo * 10.0
    return lo, hi


def unit_label(quantity: str, unit: str) -> str:
    """The colour bar's label: the quantity with its unit when it has one."""
    tex = _UNIT_TEX.get(unit, unit if unit and unit not in ("relative", "none") else "")
    return f"{quantity} [{tex}]" if tex else f"{quantity} (relative units)"


def figure_png(panels: list[dict], *, title: str, redshift: float | None,
               kpc_per_pixel: float | None, footer: str,
               dpi: int = 150) -> bytes:
    """The maps in a row. Each panel: ``data`` (2-D, physical units, row 0 at the
    top), ``title``, ``unit``, ``quantity`` (the colour bar's name), ``cmap``.
    ``kpc_per_pixel``: the pixel in physical kpc (None: no scale bar, the table
    has no lengths); ``footer``: the provenance line."""
    from matplotlib.backends.backend_agg import FigureCanvasAgg  # noqa: PLC0415
    from matplotlib import patheffects as pe  # noqa: PLC0415
    from matplotlib.colors import LogNorm  # noqa: PLC0415
    from matplotlib.figure import Figure  # noqa: PLC0415
    from matplotlib.ticker import FuncFormatter, NullLocator  # noqa: PLC0415

    n = len(panels)
    height, width = panels[0]["data"].shape
    panel_w = 3.6
    with pf._LOCK:
        fig = Figure(figsize=(panel_w * n + 0.4, panel_w * height / width + 1.7), dpi=dpi)
        FigureCanvasAgg(fig)
        heading = title + (f"   z = {redshift:.3f}" if redshift is not None else "")
        fig.suptitle(heading.strip(), fontsize=12, y=0.985)
        axes = fig.subplots(1, n, squeeze=False)[0]
        fig.subplots_adjust(left=0.02, right=0.98, top=0.86, bottom=0.2, wspace=0.12)
        for ax, panel in zip(axes, panels):
            data = np.asarray(panel["data"], dtype=np.float64)
            lo, hi = colour_limits(data)
            cmap = pf.resolve_cmap(panel["cmap"])
            shown = np.where(np.isfinite(data) & (data > 0), data, np.nan)
            image = ax.imshow(shown, cmap=cmap, norm=LogNorm(vmin=lo, vmax=hi),
                              origin="upper", interpolation="nearest", aspect="equal")
            ax.set_title(panel["title"], fontsize=10)
            ax.set_xticks([])
            ax.set_yticks([])
            cbar = fig.colorbar(image, ax=ax, orientation="horizontal", pad=0.04, fraction=0.05)
            cbar.set_label(unit_label(panel["quantity"], panel["unit"]), fontsize=9)
            cbar.ax.tick_params(labelsize=8)
            if hi / lo < 30.0:
                # A narrow range: decade labels would crowd; three plain numbers.
                ticks = np.geomspace(lo, hi, 3)
                cbar.set_ticks(ticks)
                cbar.ax.xaxis.set_minor_locator(NullLocator())
                cbar.ax.xaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{v:.3g}"))
                # The end labels lean inward, so neighbouring bars' labels do not touch.
                cbar.ax.set_xticklabels([f"{v:.3g}" for v in ticks])
                labels = cbar.ax.get_xticklabels()
                labels[0].set_ha("left")
                labels[-1].set_ha("right")
            length = nice_length(0.2 * width * kpc_per_pixel) if kpc_per_pixel else 0.0
            if length:
                span = length / kpc_per_pixel
                y = height * 0.94
                # White over a dark line: it reads on a bright map and on a faint one.
                for colour, lw in (("black", 4), ("white", 2)):
                    ax.plot([width * 0.05, width * 0.05 + span], [y, y], color=colour, lw=lw,
                            solid_capstyle="butt")
                ax.text(width * 0.05, y - height * 0.025, f"{length:g} kpc", color="white",
                        ha="left", va="bottom", fontsize=8,
                        path_effects=[pe.withStroke(linewidth=2, foreground="black")])
        fig.text(0.5, 0.015, footer, ha="center", va="bottom", fontsize=7, color="#444444",
                 wrap=True)
        buf = io.BytesIO()
        fig.savefig(buf, format="png", dpi=dpi, facecolor="white")
    return buf.getvalue()
