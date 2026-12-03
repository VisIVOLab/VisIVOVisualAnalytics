"""Physical units of a projected particle map (issue #393).

A projected map (particle_raytrace.projected_maps) holds, per pixel, the
weight the particles' kernels put in it and the weighted mean of a quantity.
A Gadget snapshot or a RAMSES output states what its columns are
(``physical`` and ``units`` of gadget_snapshot.Component and
ramses_output.Component), so its maps can be written in physical units: the
surface density in Msun/kpc² when the weight is the particles' mass (a number
per kpc² with no weight), the mean in the quantity's own unit (a temperature
in K, an entropy in keV cm², a velocity dispersion in km/s), the pixels in
physical kpc. Lengths and masses in h units and comoving lengths are made
physical as the reader does (x a / h, / h), so a surface density in code
units is multiplied by h / a². Any other table states no units: its maps
stay relative.
"""
from __future__ import annotations

import io
import math
import unicodedata

import numpy as np

from .particle_raytrace import KERNEL_LABELS, SPEED_FIELD

RELATIVE = "relative"
#: The kernels a map is drawn with (particle_raytrace.projected_maps), as the
#: FITS header describes them. A smoothing-length column is read as the
#: support radius H, Gadget's convention (#393, #477): the Gaussian's width h
#: is set to it, the SPH kernels' support H is it, each times radius_scale.
#: The two things a particle view can be (issue #603), as the views, the
#: colour bar and the exports word them: a Gaussian drawn for the eye, or the
#: SPH estimate rho(x) = sum m_i W(x - x_i, h_i) of a field.
SMOOTHING_KINDS = {"gauss": "visual smoothing (Gaussian, adaptive width)",
                   "kernel": "SPH reconstruction (kernel, physical units)",
                   "kernel_relative": "SPH reconstruction (kernel, relative units)"}


def smoothing_kind(units: dict) -> str:
    """The SMOOTHING_KINDS entry a map's ``units`` (:func:`map_units`) draw:
    a Gaussian is a visual smoothing; a kernel estimate is an SPH
    reconstruction in physical units only when the table has them (a
    snapshot's lengths in kpc), else in the table's relative units."""
    if units.get("kernel", "gauss") == "gauss":
        return "gauss"
    return "kernel" if units.get("density_unit", RELATIVE) != RELATIVE else "kernel_relative"

_KERNEL_NOTES = {"gauss": ("exp(-d^2/h^2), sigma = h/sqrt 2", "h = smoothing length x KSCALE"),
                 **{k: (f"{name}, line-of-sight integral", "H = smoothing length x KSCALE")
                    for k, name in KERNEL_LABELS.items()}}


def map_units(component, *, axes, weight: str | None, power: float, clipped: int,
              light_unit: float, colour_by: str, value_field: str | None,
              velocity: tuple[str, str, str] | None, log10: bool = False,
              radius_scale: float = 1.0, smoothing: str = "", kernel: str = "gauss",
              kernel_source: str = "") -> dict:
    """What a projected map's two planes are and the factors that make them
    physical, for a table of points (``component`` a Gadget snapshot's
    particle type, or None for any other table).

    ``axes``: the position columns (lengths only when all three are),
    ``weight``: the column the particles are weighted by (None: one each),
    ``power`` and ``clipped`` as the light was made of it
    (particle_raytrace.normalised_light), ``light_unit`` the column's value
    the light is 1 at, ``log10`` whether the column was read as its log10.
    The keys: ``density_unit`` and ``density_factor`` (plane 1 times the
    factor, over a pixel's area in kpc², is in that unit), ``value_unit``
    and ``value_factor`` (plane 2 times the factor), ``weighting``,
    ``power``, ``clipped_rows``, and for a snapshot ``kpc_per_unit``
    (physical kpc per table unit, when the positions are lengths),
    ``comoving``, ``redshift`` (a comoving run's), ``hubble``,
    ``hubble_units``, ``scale_factor``. ``kernel`` (particle_raytrace.KERNELS),
    ``kernel_scale`` (``radius_scale``), ``hsml_definition`` and
    ``smoothing`` (where the lengths came from) and ``kernel_source`` (whether the
    run stated the kernel, or the cubic spline is assumed; "" for a Gaussian)
    say how it was drawn."""
    out = {"density_unit": RELATIVE, "density_factor": 1.0, "value_unit": RELATIVE,
           "value_factor": 1.0, "weighting": weight or "number",
           "power": float(power) if weight else 1.0, "clipped_rows": int(clipped),
           "kernel": kernel, "hsml_definition": "support",
           "kernel_scale": float(radius_scale), "smoothing": smoothing,
           "kernel_source": kernel_source}
    if component is None:
        return out
    physical, stored = component.physical(), component.units()
    # A table of a generic HDF5 file (issue #552) has no snapshot: no frame.
    snapshot = getattr(component, "snapshot", None)
    lengths = {physical.get(a, {}).get("unit") for a in axes}
    if lengths == {"kpc"}:
        out["kpc_per_unit"] = float(physical[axes[0]]["factor"])
        if weight is None:
            out["density_unit"] = "kpc^-2"
        elif (physical.get(weight, {}).get("unit") == "Msun" and power == 1.0
              and not clipped and not log10 and math.isfinite(light_unit)
              and light_unit > 0):
            out["density_unit"] = "Msun/kpc^2"
            out["density_factor"] = float(light_unit) * float(physical[weight]["factor"])
    out["value_unit"], out["value_factor"] = _value_unit(colour_by, value_field, velocity,
                                                         physical, stored)
    if snapshot is not None:
        out.update(_frame(snapshot))
    return out


def _frame(snapshot) -> dict:
    """The expansion a snapshot's lengths are written in: a Gadget snapshot's
    header and units, a RAMSES output's info (physical lengths at aexp, no
    h units: ramses_output.RamsesOutput.unit_table)."""
    info = getattr(snapshot, "info", None)
    if info is not None:
        out = {"comoving": False, "scale_factor": float(info.aexp),
               "hubble": float(info.h0 / 100.0 if info.cosmological else 1.0),
               "hubble_units": False}
        if info.cosmological:
            out["redshift"] = float(info.redshift)
        return out
    out = {"comoving": bool(snapshot.units.comoving),
           "scale_factor": float(snapshot.scale_factor),
           "hubble": float(snapshot.header.hubble),
           "hubble_units": bool(snapshot.units.hubble_units)}
    if snapshot.units.comoving:
        out["redshift"] = float(snapshot.header.redshift)
    return out


def pixel_size(camera, height: int) -> float:
    """A projected map's pixel, in the camera's units: its view at the
    focal plane (VTK's camera: position, focal_point, view_angle, parallel,
    parallel_scale) over ``height`` pixels."""
    pos = np.asarray(camera.position, dtype=np.float64)
    fp = np.asarray(camera.focal_point, dtype=np.float64)
    distance = float(np.linalg.norm(fp - pos)) or 1.0
    half = (camera.parallel_scale if camera.parallel
            else distance * math.tan(math.radians(camera.view_angle) / 2.0))
    return 2.0 * half / height


def physical_planes(maps: np.ndarray, units: dict, camera,
                    height: int) -> tuple[np.ndarray, np.ndarray]:
    """The map's two planes in ``units``' units (float64): the surface
    density over a pixel's area (in kpc² when the table is a snapshot's),
    the mean times its factor."""
    pixel = pixel_size(camera, height) * units.get("kpc_per_unit", 1.0)
    density = np.asarray(maps[..., 0], dtype=np.float64) * units["density_factor"]
    return density / (pixel * pixel), np.asarray(maps[..., 1],
                                                 dtype=np.float64) * units["value_factor"]


#: Units as FITS writes them (the FITS standard's names).
_FITS_UNITS = {"Msun/kpc^2": "solMass kpc-2", "kpc^-2": "kpc-2", "K": "K",
               "keV cm^2": "keV cm2", "km/s": "km s-1", "g/cm^3": "g cm-3",
               "erg/g": "erg g-1", "kpc": "kpc", "Msun": "solMass", "dimensionless": ""}


def frame_cards(h, units: dict, step_kpc: float | None) -> None:
    """The expansion cards of a map, slice or grid of a snapshot's particles
    (``units``: what :func:`map_units` returns): the comoving pixel size
    ``CDELTCOM`` (from ``step_kpc``, the physical kpc per pixel), COMOVING,
    REDSHIFT, HUBBLE, HUNITS and SCALEFAC."""
    if step_kpc and units.get("comoving"):
        h["CDELTCOM"] = (step_kpc / units["scale_factor"], "comoving kpc per pixel, h removed")
    if "comoving" in units:
        h["COMOVING"] = (bool(units["comoving"]), "snapshot lengths comoving")
    if "redshift" in units:
        h["REDSHIFT"] = units["redshift"]
    if "hubble" in units:
        h["HUBBLE"] = (units["hubble"], "h, H0 / (100 km/s/Mpc)")
        h["HUNITS"] = (bool(units.get("hubble_units")), "T: stored per h, h divided out")
        h["SCALEFAC"] = (units["scale_factor"], "a, 1 when not comoving")


def projected_fits(maps: np.ndarray, units: dict, camera, width: int, height: int,
                   slab: float | None, extra: dict[str, str | int | float] | None = None,
                   primary: str = "density") -> bytes:
    """A projected map as FITS: the surface density in the primary HDU, the
    weighted mean in the ``MEAN`` extension, each in its unit, rows bottom
    up as FITS shows them, on a linear grid centred on the focal point:
    physical kpc for a snapshot (comoving kpc too), the table's units for
    any other table. ``camera`` in the table's coordinates; a perspective
    camera's map is drawn without perspective, as seen at its focal plane.
    ``extra``: provenance cards (keyword to text or number) written into both headers,
    the maps of an object side by side say which snapshot and quantity.
    ``primary="mean"`` puts the mean first and the density, which is its
    weight, in a ``SIGMA`` extension: the file of a temperature map opens on
    the temperature."""
    from astropy.io import fits  # noqa: PLC0415
    pos = np.asarray(camera.position, dtype=np.float64)
    fp = np.asarray(camera.focal_point, dtype=np.float64)
    forward = fp - pos
    forward /= float(np.linalg.norm(forward)) or 1.0
    right = np.cross(forward, np.asarray(camera.view_up, dtype=np.float64))
    right /= float(np.linalg.norm(right)) or 1.0
    up = np.cross(right, forward)
    per_pixel = pixel_size(camera, height)
    kpc = units.get("kpc_per_unit")
    planes = physical_planes(maps, units, camera, height)
    parts = [(planes[0], "SIGMA", units["density_unit"], "projected surface density"),
             (planes[1], "MEAN", units["value_unit"], f"mean weighted by {units['weighting']}")]
    if primary == "mean":
        parts.reverse()
    hdus = [fits.PrimaryHDU(np.ascontiguousarray(parts[0][0][::-1]).astype(np.float32)),
            fits.ImageHDU(np.ascontiguousarray(parts[1][0][::-1]).astype(np.float32),
                          name=parts[1][1])]
    vector = lambda v: " ".join(f"{x + 0.0:.6g}" for x in v)  # noqa: E731
    for hdu, (_, _, unit, what) in zip(hdus, parts):
        h = hdu.header
        if unit in (RELATIVE, "none"):
            h["BUNIT"] = ("", f"{what}, {unit}")
        else:
            h["BUNIT"] = (_FITS_UNITS.get(unit, unit), what)
        for axis, n in ((1, width), (2, height)):
            h[f"CTYPE{axis}"] = ("LINEAR", "offset from the focal point in the view plane")
            h[f"CRPIX{axis}"] = (n / 2.0 + 0.5, "the focal point")
            h[f"CRVAL{axis}"] = 0.0
            if kpc:
                h[f"CDELT{axis}"] = (per_pixel * kpc, "physical kpc per pixel")
                h[f"CUNIT{axis}"] = "kpc"
            else:
                h[f"CDELT{axis}"] = (per_pixel, "table units per pixel")
        frame_cards(h, units, per_pixel * kpc if kpc else None)
        h["PROJAXIS"] = (vector(forward), "line of sight, table axes")
        h["XAXIS"] = (vector(right), "image +x, table axes")
        h["YAXIS"] = (vector(up), "image +y, table axes")
        h["FOCALX"], h["FOCALY"], h["FOCALZ"] = ((float(v), "focal point, table units")
                                                 for v in fp)
        if slab:
            h["DEPTH"] = ((slab * kpc, "slab thickness, physical kpc") if kpc
                          else (slab, "slab thickness, table units"))
        else:
            h["DEPTH"] = ("all", "the whole selection along the line of sight")
        h["WEIGHT"] = (units["weighting"], "what each particle carries")
        h["POWER"] = (units.get("power", 1.0), "the weight raised to this power")
        h["CLIPPED"] = (units.get("clipped_rows", 0), "rows whose weight was capped")
        kernel = units.get("kernel", "gauss")
        shape, scaled = _KERNEL_NOTES.get(kernel, _KERNEL_NOTES["gauss"])
        # What the map is (issue #603): a kernel estimate is an SPH
        # reconstruction, in physical units when the table has them; a
        # Gaussian is a visual smoothing.
        h["SMOOTH"] = (SMOOTHING_KINDS[smoothing_kind(units)], "what the smoothing is")
        h["KERNEL"] = (kernel.upper(), shape)
        h["KSCALE"] = (units.get("kernel_scale", 1.0), scaled)
        if units.get("kernel_source"):
            h["KERNSRC"] = (units["kernel_source"][:50], "kernel from")
        h["HSMLDEF"] = (units.get("hsml_definition", "support"),
                        "HSML read as the support radius H (Gadget)")
        if units.get("smoothing"):
            h["HSMLSRC"] = (units["smoothing"], "where the smoothing lengths came from")
        h["ORIGIN"] = "VisIVO Visual Analytics"
        for key, text in (extra or {}).items():
            if isinstance(text, (int, float)) and not isinstance(text, bool):
                h[key[:8].upper()] = text   # a count or a length stays a number
                continue
            # FITS cards are printable ASCII: an accented name keeps its letters.
            ascii_text = unicodedata.normalize("NFKD", str(text)).encode("ascii", "ignore").decode()
            # A long text (a framing sentence) goes over CONTINUE cards, astropy's doing.
            h[key[:8].upper()] = "".join(ch for ch in ascii_text if ch.isprintable())[:240]
    buf = io.BytesIO()
    fits.HDUList(hdus).writeto(buf)
    return buf.getvalue()


def fits_unit(unit: str) -> str:
    """``unit`` as FITS writes it (the FITS standard's names)."""
    return _FITS_UNITS.get(unit, unit)


def _value_unit(colour_by, field, velocity, physical, stored) -> tuple[str, float]:
    """Plane 2's unit and factor: the colour column's, or the velocity
    columns' for a dispersion; none for a map coloured by its density."""
    if colour_by == "velocity_dispersion":
        field = (velocity or ("vx",))[0]
    elif colour_by != "colour" or not field:
        return "none", 1.0
    elif field == SPEED_FIELD and field not in physical and field not in stored:
        field = (velocity or ("vx",))[0]   # the speed has its velocity columns' unit
    if field in physical:
        return physical[field]["unit"], float(physical[field]["factor"])
    unit = stored.get(field)
    if unit in ("K", "keV cm^2", "dimensionless"):
        return unit, 1.0
    return RELATIVE, 1.0
