"""A table of points as the backend draws it (issues #83, #101): a VBT point
table or a component of a particle snapshot, read in place, or a catalogue
file (several of one format concatenated). Shared by the point render session
and the ray-traced particle render, so both read a dataset the same way.

``dataset_path`` is what the render route hands a point session: a VBT
header's path, a particle component's reference (one particle type of a
Gadget snapshot, issue #31: ``<first file>::gadget-type=<N>``; one family of a
RAMSES output, issue #549: ``<output directory>::ramses-family=<slug>``), or a
JSON catalogue spec ``{"paths", "format", "coordinates"}``.

A *particle table* is a simulation's particles read where they lie: a VBT
point table, a snapshot's component. The functions under "Particle tables"
below are what every route asks about one (is it one, the reference it opens
by, its sibling components, its metadata), so a further snapshot format is
one more resolver there, not one more branch in each route.
"""
from __future__ import annotations

import json
import math
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
import pandas as pd


@dataclass
class PointTable:
    names: list[str]
    columns: dict[str, np.ndarray]      # numeric columns only
    num_rows: int
    axes: tuple[str, str, str]          # the default X/Y/Z columns
    frame: pd.DataFrame | None = None   # a catalogue's table, for its positions
    sky: tuple[str, str] | None = None  # (ra, dec) columns of a sky catalogue
    sky_settings: dict = field(default_factory=dict)
    # A sky catalogue's rows that have a position (sorted indices), so a
    # sample spends its budget on rows it can draw (issue #265); None: every row.
    placed: np.ndarray | None = None

    def drawable(self, axes) -> np.ndarray | None:
        """The rows a drawing on ``axes`` can place, when that is known to be
        fewer than all: a sky catalogue's placed rows while a computed
        position (``@x``, ``@y``, ``@z``) is among the axes, else None (all)."""
        if self.placed is None or not any(a in ("@x", "@y", "@z") for a in axes):
            return None
        return self.placed

    def drawable_count(self, axes) -> int:
        """How many rows :meth:`drawable` gives: what a sample's step and a
        splat's size count, the unplaced rows left out."""
        rows = self.drawable(axes)
        return int(self.num_rows if rows is None else len(rows))

    def set_sky_positions(self, frame_name: str = "fk5", distance_mode: str = "comoving",
                          cosmology: str = "Planck18") -> None:
        """A sky catalogue's scene positions, as the desktop computes them
        (app/catalogue_positions.py), in the columns ``@x``, ``@y``, ``@z``.
        A source without a distance is NaN there, so every reader of the
        positions (point_sample.place_rows) leaves it out; ``sky_settings``
        counts the placed, unplaced and uncertain ones (issue #265)."""
        from .catalogue_positions import sky_placement   # noqa: PLC0415
        if self.sky is None:
            raise ValueError("Not a sky catalogue: its positions are columns.")
        ra, dec = self.sky
        xyz, placed = sky_placement(self.frame, ra, dec, frame_name=frame_name,
                                    distance_mode=distance_mode, cosmology=cosmology)
        for i, axis in enumerate(("@x", "@y", "@z")):
            self.columns[axis] = xyz[:, i]
        self.placed = np.flatnonzero(np.isfinite(xyz).all(axis=1)).astype(np.int64)
        self.sky_settings = {"frame": frame_name, "distance_mode": distance_mode,
                             "cosmology": cosmology, **placed.counts()}


def sky_arguments(sky: dict | None) -> tuple[str, str, str]:
    """(frame, distance mode, cosmology) of a request's ``sky``, the defaults
    for what it leaves out: the arguments of :meth:`PointTable.set_sky_positions`."""
    sky = sky or {}
    return (str(sky.get("frame") or "fk5"), str(sky.get("distance_mode") or "comoving"),
            str(sky.get("cosmology") or "Planck18"))


def default_axes(names: list[str]) -> tuple[str, str, str]:
    """X/Y/Z by name when the table has them, else its first three columns —
    the desktop viewer's choice."""
    upper = {n.upper(): n for n in names}
    picks = [upper.get(a) for a in ("X", "Y", "Z")]
    if all(picks):
        return picks[0], picks[1], picks[2]
    first = (names + names[:1] * 3)[:3]
    return first[0], first[1], first[2]


def open_point_table(dataset_path: str) -> PointTable:
    if str(dataset_path).startswith("{"):
        return _open_catalogue(json.loads(dataset_path))
    if component_format(dataset_path) in COMPONENT_FORMATS:
        component = resolve_component(dataset_path)
        # Columns built when first read: a renderer reads three or four.
        return PointTable(list(component.names), component.columns(), component.num_rows,
                          default_axes(component.names))
    if component_format(dataset_path) == "rawpoints":
        # A file of a legacy-importer descriptor (issue #551), read in place.
        from . import raw_descriptor   # noqa: PLC0415
        rf = raw_descriptor.points_file(dataset_path)
        return PointTable(rf.names, rf.columns(), rf.num_rows, default_axes(rf.names))
    from .volume_source import parse_vbt_header, split_order   # noqa: PLC0415
    # The header's path (the VBT route registers it); its binary beside it.
    # It may carry the byte order the dataset was opened in (issue #165).
    head, order = split_order(dataset_path)
    if not head.endswith(".head"):
        head += ".head"
    header = parse_vbt_header(head, order or None)
    if header["kind"] != "point":
        raise ValueError("Point rendering needs a VBT point table.")
    binary = head[: -len(".head")]
    table = np.memmap(binary, dtype=np.dtype(header["np_endian_code"]), mode="r",
                      shape=(header["field_count"], header["num_rows"]))
    names = list(header["field_names"])
    return PointTable(names, {n: table[i] for i, n in enumerate(names)},
                      int(header["num_rows"]), default_axes(names))


def _open_catalogue(spec: dict) -> PointTable:
    """A catalogue file (CSV, VOTable, FITS table, IPAC, .speck), or several of
    one format concatenated; its numeric columns are drawn. A sky catalogue's
    positions are computed in the columns ``@x``, ``@y``, ``@z``."""
    from .dependencies import _catalogue_load_dataframe   # noqa: PLC0415
    paths = [Path(p) for p in spec.get("paths") or []]
    if not paths:
        raise ValueError("No catalogue file to draw.")
    fmt = str(spec.get("format", "csv"))
    frames = [_catalogue_load_dataframe(p, fmt) for p in paths]
    frame = frames[0] if len(frames) == 1 else pd.concat(frames, ignore_index=True)
    return table_from_frame(frame, spec.get("coordinates") or {})


def table_from_frame(frame: pd.DataFrame, coords: dict, sky: dict | None = None) -> PointTable:
    """A catalogue already read (a session's dataframe) as a table of points:
    its numeric columns; a sky catalogue's positions in ``@x``, ``@y``, ``@z``,
    placed with ``sky`` ({frame, distance_mode, cosmology}, the desktop
    window's, issue #260) or the defaults."""
    names = [str(c) for c in frame.columns]
    columns = {}
    for name in names:
        if pd.api.types.is_numeric_dtype(frame[name]) and not pd.api.types.is_bool_dtype(frame[name]):
            columns[name] = frame[name].to_numpy(dtype=float, na_value=np.nan)
    table = PointTable(names, columns, len(frame), default_axes(names), frame=frame)
    if coords.get("system") == "cartesian":
        table.axes = (coords["x"], coords["y"], coords["z"])
    else:
        table.sky = (str(coords.get("ra", "")), str(coords.get("dec", "")))
        table.set_sky_positions(*sky_arguments(sky))
        table.axes = ("@x", "@y", "@z")
    return table


def filter_mask(columns, filters: list[dict], rows: np.ndarray) -> np.ndarray:
    """Rows (of ``rows``) passing every numeric filter ``{"field", "op", "value"}``."""
    from .render_session.points import _filter_mask   # noqa: PLC0415
    return _filter_mask(columns, filters, rows)


_REGION_CHUNK = 2_000_000


def positions_within(columns, axes, rows: np.ndarray, lo, hi,
                     periods=(None, None, None), extra=()) -> np.ndarray:
    """(n, 3 + len(extra)) float64 positions of the ``rows`` inside [lo, hi]
    on each of ``axes`` (a bound may be infinite; an axis with a period
    wraps round it, app/periodic.py), then their ``extra`` columns, read a
    chunk at a time."""
    from .periodic import box_inside   # noqa: PLC0415
    parts = []
    for start in range(0, len(rows), _REGION_CHUNK):
        chunk = rows[start:start + _REGION_CHUNK]
        xyz = np.stack([np.asarray(columns[a][chunk], dtype=np.float64)
                        for a in (*axes, *extra)], axis=1)
        inside = np.isfinite(xyz[:, :3]).all(axis=1)
        for i in range(3):
            a, b = float(lo[i]), float(hi[i])
            if periods[i] is None:
                inside &= (xyz[:, i] >= a) & (xyz[:, i] <= b)
            elif math.isfinite(a) and math.isfinite(b):
                inside &= box_inside(xyz[:, i], a, b, periods[i])
        parts.append(xyz[inside])
    return np.concatenate(parts) if parts else np.zeros((0, 3 + len(extra)))


# ── Particle tables: a VBT of points, a component of a snapshot ──────────────

#: Catalogue formats that are a simulation's particles read in place: always
#: cartesian, drawn ray-traced by default, opened by a header or a reference.
PARTICLE_FORMATS = ("vbt", "gadget", "ramses", "yt", "rawpoints", "hdf5", "tipsy", "vtk",
                    "xmltable", "hecuba")

#: The formats whose particles are components of a snapshot or an output,
#: each a module with ``split_ref``, ``resolve``, ``components`` and
#: ``has_*`` (the particle seam below dispatches on them). A file of a
#: raw-points descriptor (``"rawpoints"``, issue #551) is a component
#: reference too but is read by raw_descriptor, not through this dispatch. A
#: table of a generic HDF5 file (``"hdf5"``, issue #552, app/hdf5_source.py)
#: is a component like a Gadget type: named columns read where they lie. So are
#: a family of a Tipsy/ChaNGa file (``"tipsy"``, app/tipsy_snapshot.py), the
#: points of a VTK file (``"vtk"``, app/vtk_source.py) and a species of the
#: importer's XML table (``"xmltable"``, app/xml_table.py), issue #553.
COMPONENT_FORMATS = ("gadget", "ramses", "yt", "hdf5", "tipsy", "vtk", "xmltable", "hecuba")


def is_particle_format(fmt: str | None) -> bool:
    return str(fmt or "").strip().lower() in PARTICLE_FORMATS


def component_format(path: str | Path) -> str | None:
    """The format a component reference names (``"gadget"``, ``"ramses"``, or
    ``"rawpoints"`` for a file of a legacy-importer descriptor, issue #551),
    from the string alone; None for any other path."""
    from .gadget_snapshot import split_ref   # noqa: PLC0415
    from .ramses_output import REF_SEP, split_ref as split_ramses   # noqa: PLC0415
    from .hdf5_source import is_table_ref   # noqa: PLC0415
    from .raw_descriptor import is_points_ref   # noqa: PLC0415
    if REF_SEP in str(path) and split_ramses(path)[1] is not None:
        return "ramses"
    from .yt_output import REF_SEP as YT_SEP, split_ref as split_yt   # noqa: PLC0415
    if YT_SEP in str(path) and split_yt(path)[1] is not None:
        return "yt"
    if is_table_ref(path):
        return "hdf5"
    from .tipsy_snapshot import REF_SEP as TIPSY_SEP, split_ref as split_tipsy   # noqa: PLC0415
    if TIPSY_SEP in str(path) and split_tipsy(path)[1] is not None:
        return "tipsy"
    from .vtk_source import is_points_ref as is_vtk_points_ref   # noqa: PLC0415
    if is_vtk_points_ref(path):
        return "vtk"
    from .hecuba_source import REF_SEP as HECUBA_SEP, split_ref as split_hecuba   # noqa: PLC0415
    if HECUBA_SEP in str(path) and split_hecuba(path)[1] is not None:
        return "hecuba"
    from .xml_table import REF_SEP as XML_SEP, split_ref as split_xml   # noqa: PLC0415
    if XML_SEP in str(path) and split_xml(path)[1] is not None:
        return "xmltable"
    if split_ref(path)[1] is not None:
        return "gadget"
    return "rawpoints" if is_points_ref(path) else None


def component_module(fmt: str):
    """The module that reads components of ``fmt`` (see COMPONENT_FORMATS)."""
    if fmt == "ramses":
        from . import ramses_output   # noqa: PLC0415
        return ramses_output
    if fmt == "yt":
        from . import yt_output   # noqa: PLC0415
        return yt_output
    if fmt == "hdf5":
        from . import hdf5_source   # noqa: PLC0415
        return hdf5_source
    if fmt == "tipsy":
        from . import tipsy_snapshot   # noqa: PLC0415
        return tipsy_snapshot
    if fmt == "vtk":
        from . import vtk_source   # noqa: PLC0415
        return vtk_source
    if fmt == "xmltable":
        from . import xml_table   # noqa: PLC0415
        return xml_table
    if fmt == "hecuba":
        from . import hecuba_source   # noqa: PLC0415
        return hecuba_source
    from . import gadget_snapshot   # noqa: PLC0415
    return gadget_snapshot


def resolve_component(path: str | Path):
    """The component (a Gadget particle type, a RAMSES family) a reference
    names: named columns that read where they lie."""
    fmt = component_format(path)
    if fmt not in COMPONENT_FORMATS:
        raise ValueError(f"{path} is no particle component reference.")
    return component_module(fmt).resolve(path)


def has_component(path: str | Path, suffix: str) -> bool:
    """Whether the snapshot or output ``path`` (a member of a series) has the
    component a reference suffix names (``::gadget-type=4``,
    ``::ramses-family=stars``), from its headers only; False for one that
    cannot be read."""
    fmt = component_format(suffix)
    if fmt not in COMPONENT_FORMATS:
        return False
    module = component_module(fmt)
    key = module.split_ref(suffix)[1]
    return module.has_type(path, key) if fmt == "gadget" else module.has_family(path, key)


def split_component(path: str | Path) -> tuple[str, str]:
    """``(file, reference suffix)`` of a component reference; ``(path, "")``
    for any other path. The file is what the data roots check (a snapshot's
    file, a RAMSES output's directory, a raw-points descriptor); the suffix
    goes back on after."""
    text = str(path)
    fmt = component_format(text)
    if fmt == "rawpoints":
        from .raw_descriptor import split_points_ref   # noqa: PLC0415
        base = split_points_ref(text)[0]
    elif fmt in COMPONENT_FORMATS:
        base = component_module(fmt).split_ref(text)[0]
    else:
        return text, ""
    return base, text[len(base):]


def particle_dataset_path(path: str | Path, allowed=None) -> tuple[str, str] | None:
    """``(reference, format)`` a particle snapshot opens by, given a file of
    it, its folder or a component reference; None when ``path`` is no
    snapshot (judged by content, not name). A snapshot that cannot be read
    (a file missing, counts that do not add up) or a type without particles
    raises ValueError (or OSError) saying why.

    ``allowed`` (path -> bool): every file the snapshot reads beyond the one
    named (its other files, the one a folder holds, the run's parameter file)
    must pass it too, as the named one passed the data roots; one that does
    not (a symbolic link out of them) raises PermissionError."""
    from . import gadget_snapshot as gs   # noqa: PLC0415
    from . import raw_descriptor   # noqa: PLC0415
    # A Hecuba descriptor (issue #553) by its name, before any content probe: its
    # one line is an alias, which a probe could take for its own magic word.
    from . import hecuba_source   # noqa: PLC0415
    found = hecuba_source.hecuba_dataset_path(path, allowed)
    if found is not None:
        return found
    # A file of a legacy-importer descriptor (issue #551): by its descriptor,
    # a bare FLY file or a reference.
    raw = raw_descriptor.points_dataset_path(path, allowed)
    if raw is not None:
        return raw, "rawpoints"
    # A table of a generic HDF5 file (issue #552) named by its reference.
    # A plain file is tried last, after every code that claims HDF5 files of
    # its own (Gadget/AREPO, a mesh read through yt), as classify does.
    from . import hdf5_source   # noqa: PLC0415
    if hdf5_source.is_table_ref(path):
        table = hdf5_source.table_dataset_path(path, allowed)
        if table is not None:
            return table, "hdf5"
    # A Tipsy/ChaNGa file, the points of a VTK file or an importer XML table
    # (issue #553), by content, before the formats with a header record of
    # their own are tried on a file they do not own.
    found = _file_dataset_path(path, allowed)
    if found is not None:
        return found
    base, ptype = gs.split_ref(path)
    ramses = _ramses_dataset_path(path, allowed)
    if ramses is not None:
        return ramses
    p = Path(base)
    if ptype is None and not (p.is_dir() and gs.first_in_dir(p, allowed) is not None) \
            and not (p.is_file() and gs.detect(p) is not None):
        if p.is_file():
            gs.refuse_unfinished_hdf5(p)    # a half-written HDF5 snapshot: 409
        # Not a particle snapshot: the mesh of another code, read through yt?
        mesh = _yt_dataset_path(path, allowed)
        if mesh is not None:
            return mesh
        # Last: a table of a generic HDF5 file, when one table is all it holds.
        table = hdf5_source.table_dataset_path(path, allowed)
        return (table, "hdf5") if table is not None else None
    if allowed is not None:
        # Before any of them is read beyond its first bytes.
        if p.is_dir():
            first = gs.first_in_dir(p, allowed)
            if first is not None and not allowed(str(first)):
                raise PermissionError(f"{first.name} lies outside the folders this "
                                      "backend may read.")
        files = gs.snapshot_files(p)
        params = gs.parameter_file(files[0])
        for f in [*files, *([params] if params is not None else [])]:
            if not allowed(str(f)):
                raise PermissionError(f"{f.name}, a file of this snapshot, lies outside the "
                                      "folders this backend may read.")
    snapshot = gs.open_snapshot(p)
    if ptype is None:
        ptype = gs.default_type(snapshot)
        if ptype is None:
            raise ValueError(f"{p.name}: a Gadget snapshot with no particles.")
    if not 0 <= ptype < gs.NTYPES or not snapshot.counts()[ptype]:
        raise ValueError(f"{p.name} has no particles of type {ptype}.")
    return gs.gadget_ref(snapshot.path, ptype), "gadget"


def _file_dataset_path(path: str | Path, allowed=None) -> tuple[str, str] | None:
    """``particle_dataset_path`` for the formats read from one file by content
    (issue #553): a Tipsy snapshot (header counts and size), an importer XML
    table (its FIELD names) and the points of a VTK file (polydata, an
    unstructured grid). None for any other path; each module looks at a few
    bytes first, so an ordinary table costs next to nothing."""
    from . import tipsy_snapshot as ts, vtk_source as vs   # noqa: PLC0415
    from . import xml_table as xt   # noqa: PLC0415
    found = ts.tipsy_dataset_path(path, allowed)
    if found is not None:
        return found
    table = xt.table_dataset_path(path, allowed)
    if table is not None:
        return table, "xmltable"
    table = vs.table_dataset_path(path, allowed)
    return (table, "vtk") if table is not None else None


def _ramses_dataset_path(path: str | Path, allowed=None) -> tuple[str, str] | None:
    """``particle_dataset_path`` for a RAMSES output (its directory, a file of
    it, or a family reference); None when ``path`` names none or the output
    has neither particle files nor a mesh with gas (a mesh with gas opens as
    its gas cells, issue #550)."""
    from . import ramses_output as rm   # noqa: PLC0415
    # Every file of the output passes the data roots before the info or a
    # header is parsed (the mesh files too: the classifier reads them).
    directory = rm.checked_output(path, allowed)
    if directory is None:
        return None
    out = rm.open_output(directory)
    slug = rm.split_ref(path)[1]
    if slug == rm.CELLS:
        if not out.has_cells():
            raise ValueError(f"{directory.name} has no mesh with gas to open as cells.")
        return rm.ramses_ref(out.path, slug), "ramses"
    if not out.has("part"):
        # A mesh with gas and no particles opens as its gas cells (issue #550).
        if slug is not None:
            raise ValueError(f"{directory.name} has no {slug!r} particles.")
        return (rm.ramses_ref(out.path, rm.CELLS), "ramses") if out.has_cells() else None
    if slug is None:
        slug = rm.default_family(out)
        if slug is None:
            raise ValueError(f"{directory.name}: a RAMSES output with no particles.")
    elif slug not in out.families():
        raise ValueError(f"{directory.name} has no {slug!r} particles.")
    return rm.ramses_ref(out.path, slug), "ramses"


def _yt_dataset_path(path: str | Path, allowed=None) -> tuple[str, str] | None:
    """``particle_dataset_path`` for the mesh of another code read through yt
    (issue #554, app/yt_output.py): its gas cells, a mesh with a gas density.
    None when ``path`` is no such mesh, or yt is not installed (nothing is
    claimed without it); a mesh yt cannot make cells of raises ValueError."""
    from . import yt_output as yo   # noqa: PLC0415
    base = yo.mesh_path(path)
    if not yo.looks_like_mesh(base):       # a few bytes first: yt is not imported for a CSV
        return None
    if not yo.yt_available():
        return None
    yo.check_allowed(base, allowed)       # the data roots before yt parses a file
    if yo.detect(base) is None:
        return None
    mesh = yo.open_mesh(base)
    if "density" not in mesh.fields:
        raise ValueError(f"{Path(base).name} has no gas density to open as cells.")
    return yo.yt_ref(base, yo.CELLS), "yt"


def particle_components(path: str | Path) -> list[dict]:
    """The selectable components of the snapshot ``path`` names, ``{name,
    path, num_rows}``: its particle types with particles (a RAMSES output's
    families); [] for a table that is one component (a VBT)."""
    fmt = component_format(path)
    return component_module(fmt).components(path) if fmt in COMPONENT_FORMATS else []


def particle_metadata(path: str | Path) -> dict:
    """What a particle table states about itself beyond its columns: for a
    snapshot component its time, redshift, box, cosmology, unit system and
    each column's unit and physical conversion; {} for a VBT."""
    if component_format(path) == "rawpoints":
        from . import raw_descriptor   # noqa: PLC0415
        return {"snapshot": raw_descriptor.points_file(path).describe(), "component": {}}
    if component_format(path) not in COMPONENT_FORMATS:
        return {}
    component = resolve_component(path)
    if component_format(path) in ("hdf5", "vtk", "xmltable"):
        return {"snapshot": component.describe(), "component": {}}
    return {"snapshot": component.snapshot.describe(), "component": component.describe()}


def particle_catalogue_metadata(path: str | Path) -> dict:
    """Catalogue-open metadata without constructing a full particle frame."""
    component = resolve_component(path)
    names = list(component.names)
    axes = default_axes(names)

    def field_type(name: str) -> str:
        kind = component.column_dtype(name).kind
        return "int" if kind in "iu" else "float" if kind == "f" else "string"

    return {
        "kind": "catalogue", "format": component_format(path), "num_rows": component.num_rows,
        "fields": [{"name": name, "type": field_type(name)} for name in names],
        "coordinate_fields": {"ra": "", "dec": "", "glon": "", "glat": "",
                              "x": axes[0], "y": axes[1], "z": axes[2],
                              "system": "cartesian"},
        **particle_metadata(path),
    }


def particle_rows(path: str | Path, rows, fields=None) -> pd.DataFrame:
    """Only selected rows of a snapshot component, directly from its shards."""
    component = resolve_component(path)
    rows = np.asarray(rows, dtype=np.int64)
    names = list(component.names) if fields is None else list(dict.fromkeys(fields))
    unknown = [name for name in names if name not in component.names]
    if unknown:
        raise ValueError(f"Unknown particle field: {unknown[0]!r}")
    return pd.DataFrame({name: component.take(name, rows) for name in names},
                        index=pd.Index(rows), copy=False)


def particle_frame(path: str | Path) -> pd.DataFrame:
    """A snapshot component as a catalogue's table: one column per block
    column (views of the memory map for a single-file snapshot), and their
    units in ``attrs["units"]``, as a catalogue file declares them. A file of
    a raw-points descriptor: its columns, views of its map, no units."""
    if component_format(path) == "rawpoints":
        from . import raw_descriptor   # noqa: PLC0415
        return pd.DataFrame(raw_descriptor.points_file(path).columns(), copy=False)
    component = resolve_component(path)
    # Compatibility path for operations that truly require a complete frame.
    # Normal open, sampling and rendering use particle_rows/LazyColumns.
    frame = pd.DataFrame({name: component.column(name) for name in component.names}, copy=False)
    frame.attrs["units"] = component.units()
    return frame
