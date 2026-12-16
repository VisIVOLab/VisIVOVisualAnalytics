"""Tool catalogue for the scientific copilot.

Each tool is a thin, whitelisted wrapper over an EXISTING validated compute
worker. Executors return a compact JSON-able dict (facts + units, never raw
pixel arrays) plus the provenance needed to reproduce them. The copilot may
only quote numbers that came out of one of these calls.
"""
from __future__ import annotations

import base64
from dataclasses import dataclass, field
from typing import Any, Callable

import numpy as np

from ..fits_dataset import ScientificFitsDataset


@dataclass(frozen=True)
class AssistantTool:
    name: str
    description: str
    # JSON Schema (draft-2020) of the parameters, LLM-tool-call compatible.
    parameters: dict[str, Any]
    # Executor: (dataset_path, params) -> result dict, or, when ``wants_context``
    # is set, (dataset_path, params, context) where ``context`` is the resolved
    # session dataset entry (kind/format/path and, for catalogues, the already
    # loaded/concatenated ``dataframe``). ``dataset_path`` may be None for tools
    # that don't operate on the loaded dataset (e.g. cosmology).
    executor: Callable[..., dict[str, Any]] = field(repr=False)
    # When True the engine passes the resolved dataset entry as a third argument,
    # so the tool operates on the in-session data (correct for multi-file /
    # already-transformed datasets) rather than re-reading a single path.
    wants_context: bool = False
    # Action tools do NOT compute a read-only result — they emit a display/analysis
    # DIRECTIVE the desktop app executes on the active viewer. Their executor
    # validates the parameters and returns {"action": <directive>, "status":"queued"};
    # the engine collects the directive into the response's ``actions`` list and
    # feeds the ack back to the model so it can chain further steps.
    is_action: bool = False
    # When True an optional ``dataset_id`` argument is advertised so the copilot
    # can aim this tool at ANY open view (multi-dataset). False for tools that
    # don't act on a specific dataset (list_datasets, cosmology_distance).
    targetable: bool = True

    def spec(self) -> dict[str, Any]:
        """Anthropic/OpenAI-style tool spec for a provider to consume."""
        params = self.parameters
        if self.targetable:
            props = dict(params.get("properties", {}))
            props.setdefault("dataset_id", {
                "type": "string",
                "description": ("Open dataset id (from list_datasets) to target a "
                                "specific view; omit to use the active one."),
            })
            params = {**params, "properties": props}
        return {
            "name": self.name,
            "description": self.description,
            "input_schema": params,
        }


# ── Executors ────────────────────────────────────────────────────────────────

def _dataset_metadata(path: str | None, _params: dict[str, Any]) -> dict[str, Any]:
    if not path:
        raise ValueError("dataset_metadata requires a loaded dataset.")
    ds = ScientificFitsDataset(path)
    prov = ds.provenance_context()
    prov["has_per_channel_beam"] = ds.has_per_channel_beam
    try:
        prov["spatial_pixel_scale_arcsec"] = ds.spatial_pixel_scale_arcsec()
    except Exception:  # noqa: BLE001
        prov["spatial_pixel_scale_arcsec"] = None
    return prov


def _cube_statistics(path: str | None, _params: dict[str, Any]) -> dict[str, Any]:
    if not path:
        raise ValueError("cube_statistics requires a loaded dataset.")
    from ..compute import worker_cube_stats  # noqa: PLC0415
    stats = worker_cube_stats(path)
    # The histogram is for the colour map editor: a model reads the statistics.
    for key in ("histogram_counts", "histogram_positive_p1"):
        stats.pop(key, None)
    return stats


def _moment_map_summary(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    if not path:
        raise ValueError("moment_map_summary requires a loaded dataset.")
    from ..compute import worker_moment  # noqa: PLC0415
    from ..compute._common import resolve_channel_range  # noqa: PLC0415
    order = int(params.get("order", 0))
    if order not in (0, 1, 2):
        raise ValueError("moment_map_summary supports order 0, 1 or 2.")
    # Resolve the channel range against the actual cube depth; default to the
    # FULL spectral depth when the caller gave no (or an empty) range, and report
    # the EFFECTIVE range actually used (worker_moment silently clamps).
    ds = ScientificFitsDataset(path)
    nz = int(ds.axis_sizes[ds.cube_numpy_spectral_fits_axis() - 1]) if ds.axis_sizes else 0
    # Missing end → that end of the axis; (k, k) is the single channel k.
    cs, ce = resolve_channel_range(
        nz, _opt_int_param(params, "channel_start"), _opt_int_param(params, "channel_end"))
    mask = bool(params.get("mask_enabled", False))
    thr = float(params.get("threshold_value", 0.0))
    variance = bool(params.get("moment2_variance", False))
    res = worker_moment(path, order, cs, ce, mask, thr, False, variance)
    # Return only summary facts — not the pixel array — for the narrator.
    arr = np.frombuffer(base64.b64decode(res["data_base64"]), dtype=np.float32)
    finite = arr[np.isfinite(arr)]
    return {
        "order": order,
        "channel_start": cs,          # effective (clamped) range actually used
        "channel_end": ce,
        "n_channels_in_cube": nz,
        "moment_unit": res.get("moment_unit"),
        "bunit": res.get("bunit"),
        "spectral_axis_unit": res.get("spectral_axis_unit"),
        "range_min": res.get("range_min"),
        "range_max": res.get("range_max"),
        "finite_pixels": int(finite.size),
        "mean": float(finite.mean()) if finite.size else None,
        "median": float(np.median(finite)) if finite.size else None,
        "note": ("moment 2 is the velocity dispersion σ by default (set "
                 "moment2_variance=true for σ²)") if order == 2 else None,
    }


_COSMO_MODELS = {"Planck18", "Planck15", "Planck13", "WMAP9"}


def _hi_products(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    if not path:
        raise ValueError("hi_products requires a loaded dataset.")
    from ..compute import worker_hi_products  # noqa: PLC0415
    return worker_hi_products(
        path,
        _opt_int_param(params, "channel_start"),
        _opt_int_param(params, "channel_end"),
        params.get("distance_mpc"),
        bool(params.get("mask_enabled", False)),
        float(params.get("threshold_value", 0.0)),
        params.get("rest_freq_hz"),
        bool(params.get("threshold_auto", False)),
    )


def _cosmology_distance(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    import astropy.cosmology as _cosmo  # noqa: PLC0415
    import astropy.units as u  # noqa: PLC0415

    z = float(params["redshift"])
    if not np.isfinite(z) or z <= -1.0:
        raise ValueError("redshift must be a finite value > -1.")
    model = str(params.get("model", "Planck18"))
    if model not in _COSMO_MODELS:
        raise ValueError(f"unknown cosmology model {model!r}; use one of {sorted(_COSMO_MODELS)}")
    cosmo = getattr(_cosmo, model)
    return {
        "redshift": z,
        "model": model,
        "comoving_Mpc": float(cosmo.comoving_distance(z).to(u.Mpc).value),
        "luminosity_Mpc": float(cosmo.luminosity_distance(z).to(u.Mpc).value),
        "angular_diameter_Mpc": float(cosmo.angular_diameter_distance(z).to(u.Mpc).value),
        "H0_km_s_Mpc": float(cosmo.H0.value),
    }


# Catalogue-file extension → the format token _catalogue_load_dataframe expects.
_CATALOGUE_SUFFIX_FMT = {
    ".csv": "csv",
    ".vot": "votable",
    ".votable": "votable",
    ".xml": "votable",
    ".fits": "fits",
    ".fit": "fits",
    ".speck": "speck",
    ".tbl": "ipac",
}


#: The percentiles a selection's statistics give (the median among them).
SELECTION_PERCENTILES = (1.0, 16.0, 50.0, 84.0, 99.0)


def _catalogue_summary(path: str | None, params: dict[str, Any],
                       context: dict[str, Any] | None = None) -> dict[str, Any]:
    """The whole table's summary (``_table_summary``) and, when the window
    that asked has filters or 3-D regions applied (``_selection_filters`` of the
    context, sent by the desktop), what its selection holds: the rows it
    selects and, for the numeric column ``field`` asked, the sum, mean,
    percentiles and range over those rows (the Selection Diagnostics' own
    computation, routers/catalogue.py: one code path, on every particle format)."""
    out = _table_summary(path, params, context)
    filters = (context or {}).get("_selection_filters")
    if filters:
        out["selection"] = _selection_summary(out, params, context, filters)
        out["columns_scope"] = "the whole table; see `selection` for the rows the window shows"
    return out


def _selection_summary(whole: dict[str, Any], params: dict[str, Any],
                       context: dict[str, Any], filters) -> dict[str, Any]:
    """The ``selection`` block of a catalogue_summary (see above)."""
    from ..routers.catalogue import (  # noqa: PLC0415
        NoFiniteValues, _diagnostic_selection, _run_diagnostics)
    from ..schemas import CatalogueDiagnosticsRequest  # noqa: PLC0415

    # From the table's own field list: the summary's columns stop at max_columns.
    numeric = [f["name"] for f in (context.get("fields") or whole.get("columns", ()))
               if f.get("type") in ("int", "float")]
    field = params.get("field")
    if field is not None and field not in numeric:
        return {"filters": _diagnostic_selection(filters),
                "error": f"{field!r} is not a numeric column of the table."}
    if field is None and not numeric:
        return {"filters": _diagnostic_selection(filters),
                "error": "the table has no numeric column to count the selection by."}
    request = CatalogueDiagnosticsRequest(
        dataset_id="", field=field or numeric[0], bins=4, filters=filters,
        percentiles=list(SELECTION_PERCENTILES) if field else [])
    try:
        result = _run_diagnostics(context, request)
    except NoFiniteValues as exc:
        # An empty selection, or one where the column is blank: still a count.
        return {"filters": _diagnostic_selection(filters), "selected_rows": exc.selected_rows,
                "finite_rows": 0, "note": str(exc)}
    except Exception as exc:  # noqa: BLE001 - reported to the model, not raised
        return {"filters": _diagnostic_selection(filters), "error": str(exc)}
    out: dict[str, Any] = {"filters": result.selection, "selected_rows": result.selected_rows}
    if field:
        out.update({
            "field": field, "unit": result.field_unit, "finite_rows": result.finite_rows,
            "min": result.minimum, "max": result.maximum, "mean": result.mean,
            "sum": result.sum, "stddev": result.stddev,
            "percentiles": {f"p{p.percentile:g}": p.value for p in result.percentiles}})
    else:
        out["hint"] = ("pass field=<numeric column> for its sum, mean, median and "
                       "percentiles over the selected rows")
    return out


def _table_summary(path: str | None, params: dict[str, Any],
                   context: dict[str, Any] | None = None) -> dict[str, Any]:
    """Structure + per-column numeric ranges of the loaded point catalogue.

    Operates on the catalogue the desktop opened (CSV / VOTable / FITS-table /
    Partiview .speck / IPAC .tbl) and returns its columns, types, coordinate
    system and — for numeric columns — min/max/mean/finite-count. These are the
    facts a cosmology copilot needs to reason about a redshift / position
    catalogue. No row data is returned, only aggregate statistics.

    Prefers the DataFrame already cached in the session entry (correct for
    multi-file catalogues the backend concatenated, and immune to the file
    changing after open); only if that is absent does it re-read ``path``,
    inferring the format from the file extension.
    """
    from ..dependencies import (  # noqa: PLC0415
        _catalogue_load_dataframe,
        _catalogue_metadata_from_dataframe,
    )

    frame = None
    fmt = None
    if context is not None:
        frame = context.get("dataframe")
        fmt = context.get("format")
    from ..point_table import (COMPONENT_FORMATS, component_format,  # noqa: PLC0415
                               is_particle_format)
    if frame is None and path and component_format(path) in COMPONENT_FORMATS:
        # A snapshot's particle type is opened out of core (no frame): its
        # statistics are streamed from the shards, a slice of rows at a time.
        out = _particle_catalogue_summary(path, params, context or {})
        if _wants_subfind_check(params):
            out["subfind_velocity_check"] = _subfind_velocity_check(path, params)
        return out
    if frame is None:
        if not path:
            raise ValueError("catalogue_summary requires a loaded catalogue dataset.")
        from pathlib import Path  # noqa: PLC0415

        p = Path(path)
        fmt = _CATALOGUE_SUFFIX_FMT.get(p.suffix.lower())
        if fmt is None:
            raise ValueError(
                f"unsupported catalogue extension {p.suffix!r}; expected one of "
                f"{sorted(set(_CATALOGUE_SUFFIX_FMT))}"
            )
        frame = _catalogue_load_dataframe(p, fmt)
    meta = _catalogue_metadata_from_dataframe(frame, str(fmt or "unknown"))
    max_cols = max(1, int(params.get("max_columns", 40)))
    columns: list[dict[str, Any]] = []
    for info in meta["fields"][:max_cols]:
        name = info["name"]
        entry: dict[str, Any] = {"name": name, "type": info["type"]}
        if info["type"] in ("int", "float"):
            col = frame[name].to_numpy(dtype="float64", na_value=np.nan)
            fin = col[np.isfinite(col)]
            # Always report finite_count so the copilot can tell "numeric but
            # entirely non-finite" (count 0, stats None) from "not computed".
            entry["finite_count"] = int(fin.size)
            entry["min"] = float(fin.min()) if fin.size else None
            entry["max"] = float(fin.max()) if fin.size else None
            entry["mean"] = float(fin.mean()) if fin.size else None
        columns.append(entry)
    out = {
        "kind": "catalogue",
        "format": meta["format"],
        "num_rows": meta["num_rows"],
        "num_columns": len(meta["fields"]),
        "coordinate_fields": meta["coordinate_fields"],
        "columns": columns,
        "columns_truncated": len(meta["fields"]) > max_cols,
    }
    if context is not None and is_particle_format(context.get("format")):
        _describe_particles(out, context, (getattr(frame, "attrs", None) or {}).get("units"))
    if _wants_subfind_check(params):
        out["subfind_velocity_check"] = (
            _subfind_velocity_check(path, params)
            if path and component_format(path) == "gadget"
            else {"error": "the loaded catalogue is not a Gadget-4 SubFind catalogue"})
    return out


#: Rows a particle summary reads at a time (8 MB of float64 per column).
PARTICLE_SUMMARY_CHUNK = 1_000_000
#: Rows a particle summary reads per column at most: a larger component is
#: summarised on an evenly spaced sample of this many rows, and says so
#: (the copilot answers in seconds, not in a scan of 10^9 particles).
PARTICLE_SUMMARY_MAX_ROWS = 2_000_000


def _particle_catalogue_summary(path: str, params: dict[str, Any],
                                context: dict[str, Any]) -> dict[str, Any]:
    """catalogue_summary of an out-of-core snapshot component: the same
    statistics, each column read through ``take`` a chunk of rows at a time
    (bounded memory; a compressed HDF5 shard is decompressed once, see
    gadget_snapshot.PIECE_CACHE). Beyond PARTICLE_SUMMARY_MAX_ROWS rows they
    come from an evenly spaced sample, stated in ``sample``: min and max are
    then those of the sample, not necessarily of the component."""
    from ..point_table import (component_format, particle_catalogue_metadata,  # noqa: PLC0415
                               resolve_component)
    component = resolve_component(path)
    meta = context if context.get("fields") else {**particle_catalogue_metadata(path), **context}
    fields = list(meta.get("fields") or [])
    max_cols = max(1, int(params.get("max_columns", 40)))
    n = int(component.num_rows)
    step = max(1, -(-n // PARTICLE_SUMMARY_MAX_ROWS))
    rows_read = np.arange(0, n, step, dtype=np.int64)
    columns: list[dict[str, Any]] = []
    for info in fields[:max_cols]:
        name = info["name"]
        entry: dict[str, Any] = {"name": name, "type": info["type"]}
        if info["type"] in ("int", "float"):
            count, lo, hi, total = 0, np.inf, -np.inf, 0.0
            for start in range(0, rows_read.size, PARTICLE_SUMMARY_CHUNK):
                rows = rows_read[start:start + PARTICLE_SUMMARY_CHUNK]
                col = np.asarray(component.take(name, rows), dtype=np.float64)
                fin = col[np.isfinite(col)]
                if fin.size:
                    count += int(fin.size)
                    lo, hi = min(lo, float(fin.min())), max(hi, float(fin.max()))
                    total += float(fin.sum())
            # finite_count always, as for a loaded catalogue (see above).
            entry["finite_count"] = count
            entry["min"] = lo if count else None
            entry["max"] = hi if count else None
            entry["mean"] = total / count if count else None
        columns.append(entry)
    out = {
        "kind": "catalogue",
        "format": component_format(path) or "gadget",
        "num_rows": int(component.num_rows),
        "num_columns": len(fields),
        "coordinate_fields": meta.get("coordinate_fields") or {},
        "columns": columns,
        "columns_truncated": len(fields) > max_cols,
        "sample": ({"rows": int(rows_read.size), "of": n, "every": step,
                    "note": f"statistics of every {step}th row; finite_count counts "
                            "the sample, min/max are the sample's"}
                   if step > 1 else {"rows": n, "of": n, "every": 1, "note": "every row"}),
    }
    _describe_particles(out, meta, component.units())
    return out


def _wants_subfind_check(params: dict[str, Any]) -> bool:
    """Whether ``subfind_velocity_check`` asks for the check: absent, null
    and false do not (0 does, and is refused as no subhalos)."""
    value = params.get("subfind_velocity_check")
    return value is not None and value is not False


def _subfind_velocity_check(path: str, params: dict[str, Any]) -> dict[str, Any]:
    """The SubFind velocity-convention check (app/subfind_check.py) of a
    loaded Gadget-4 group catalogue, or why it cannot be made: the copilot
    reports that instead of a failed summary. ``subfind_velocity_check`` is
    the number of subhalos (true: the default number). The snapshot it finds
    must pass the backend's own path rule, as one the user opens would."""
    from ..dependencies import _within_data_roots  # noqa: PLC0415
    from ..subfind_check import DEFAULT_SUBHALOS, subfind_velocity_check  # noqa: PLC0415
    try:
        value = params["subfind_velocity_check"]
        subhalos = DEFAULT_SUBHALOS if value is True else _int_param(
            params, "subfind_velocity_check")
        if subhalos < 1:
            raise ValueError("subfind_velocity_check must be a positive number of subhalos.")
        return subfind_velocity_check(path, subhalos=subhalos, allowed=_within_data_roots)
    except (OSError, ValueError, KeyError, IndexError) as exc:
        return {"error": str(exc)}


def _describe_particles(out: dict[str, Any], context: dict[str, Any], units) -> None:
    """A simulation's particles (a VBT of points, a snapshot's particle type,
    issue #31): cartesian as opened, whatever the column names suggest; a
    snapshot also states its time, cosmology, units and physical
    conversions, which the copilot needs to quote values in physical units."""
    out["particles"] = True
    out["coordinate_fields"] = context.get("coordinate_fields", out["coordinate_fields"])
    if units:
        out["units"] = dict(units)
    if context.get("snapshot"):
        snap = context["snapshot"]
        out["snapshot"] = {k: snap.get(k) for k in (
            "format", "files", "scale_factor", "redshift", "box_size", "omega0",
            "omega_lambda", "hubble_param", "units", "skipped_blocks", "skipped_reasons")}
    comp = context.get("component") or {}
    if comp:
        out["component"] = {k: comp.get(k) for k in (
            "type", "name", "physical", "derived", "mass_from_table")}
    if context.get("components"):
        out["other_components"] = list(context["components"])


def _vbt_summary(_path: str | None, params: dict[str, Any],
                 context: dict[str, Any] | None = None) -> dict[str, Any]:
    """Structure + per-field numeric ranges of the loaded VBT point/volume table.

    Reads the memory-mapped VBT binary already open in the session (no re-read of
    disk) and returns row count, the VBT kind (point / volume), and per field
    min/max/mean/finite-count. Row data is never returned, only aggregate stats.
    """
    if not context or context.get("kind") != "vbt":
        raise ValueError("vbt_summary requires a loaded VBT dataset.")
    header = context["header"]
    memmap = context["memmap"]  # shape (field_count, num_rows), read-only
    names = list(header["field_names"])
    max_fields = max(1, int(params.get("max_fields", 40)))
    fields: list[dict[str, Any]] = []
    for i, name in enumerate(names[:max_fields]):
        # Stream the memmapped row in chunks — never materialise a full-length
        # float64 promotion of a huge VBT column (out-of-core, bounded RAM).
        row = memmap[i]
        n = int(row.shape[0])
        count = 0
        total = 0.0
        vmin: float | None = None
        vmax: float | None = None
        step = 1_000_000
        for start in range(0, n, step):
            block = np.asarray(row[start:start + step], dtype="float64")
            block = block[np.isfinite(block)]
            if block.size:
                count += int(block.size)
                total += float(block.sum())
                bmin = float(block.min())
                bmax = float(block.max())
                vmin = bmin if vmin is None else min(vmin, bmin)
                vmax = bmax if vmax is None else max(vmax, bmax)
        fields.append({
            "name": str(name),
            "finite_count": count,
            "min": vmin,
            "max": vmax,
            "mean": (total / count) if count else None,
        })
    return {
        "kind": "vbt",
        "vbt_kind": header.get("kind"),   # "point" or "volume"
        "num_rows": int(header["num_rows"]),
        "num_fields": int(header["field_count"]),
        "scalar_type": header.get("scalar_type"),
        "fields": fields,
        "fields_truncated": len(names) > max_fields,
    }


def _list_datasets(_path: str | None, _params: dict[str, Any],
                   context: dict[str, Any] | None = None) -> dict[str, Any]:
    """Enumerate every dataset/view currently open in the session.

    Returns each open dataset's id, kind (cube/image/catalogue/vbt), a label and
    a shape hint, flagging the active one — so the copilot can target another view
    (a tool's ``dataset_id`` argument) to correlate, e.g., a cube with a 2-D image
    of the same field.
    """
    import os  # noqa: PLC0415
    ctx = context or {}
    datasets = ctx.get("_datasets") or {}
    active = ctx.get("_active_id")
    out: list[dict[str, Any]] = []
    for did, entry in datasets.items():
        info: dict[str, Any] = {"dataset_id": did, "kind": entry.get("kind"),
                                "active": (did == active)}
        # A VBT entry has no "path"/geometry at top level — it carries head_path/
        # bin_path and a header dict instead.
        path = entry.get("path") or entry.get("head_path") or entry.get("bin_path")
        if path:
            from ..volume_source import split_order  # noqa: PLC0415
            info["label"] = os.path.basename(split_order(path)[0])
            if entry.get("byte_order_declared"):
                info["byte_order"] = entry.get("byte_order", "")
        if entry.get("format"):
            info["format"] = entry.get("format")
        if (entry.get("component") or {}).get("name"):
            # A snapshot's particle type (issue #31).
            info["component"] = entry["component"]["name"]
        for k in ("width", "height", "depth", "num_rows"):
            v = entry.get(k)
            if v is not None:
                info[k] = v
        header = entry.get("header")
        if isinstance(header, dict):
            for hk in ("kind", "num_rows", "field_count"):
                if header.get(hk) is not None:
                    info.setdefault(hk if hk != "kind" else "vbt_kind", header[hk])
        out.append(info)
    return {"n_datasets": len(out), "datasets": out}


def _int_param(params: dict[str, Any], key: str, default: int | None = None) -> int:
    """Coerce a tool argument to int, REJECTING non-integral floats.

    The engine does not JSON-schema-validate arguments, so ``channel=7.9`` or
    ``n_bins=3.9`` would otherwise silently run a different measurement.
    """
    if key not in params or params[key] is None:
        if default is None:
            raise ValueError(f"{key} is required.")
        return default
    v = params[key]
    if isinstance(v, bool):
        raise ValueError(f"{key} must be an integer.")
    if isinstance(v, float):
        if not v.is_integer():
            raise ValueError(f"{key} must be an integer, got {v}.")
        return int(v)
    if not isinstance(v, int):
        raise ValueError(f"{key} must be an integer.")
    return v


def _opt_int_param(params: dict[str, Any], key: str) -> int | None:
    """Like :func:`_int_param`, but a missing/null argument stays ``None``.

    For channel ranges, where ``None`` (not 0) is what means "that end of the
    spectral axis", so an explicit 0 is still channel 0.
    """
    if key not in params or params[key] is None:
        return None
    return _int_param(params, key)


def _finite_rows(rows: list[Any], cap: int) -> list[Any]:
    """Cap a catalogue-row list and coerce non-finite floats to None.

    JSON serialisation of a tool result rejects nan/inf, and external catalogues
    (SoFiA, SIMBAD/Vizier) can carry them; normalise row by row.
    """
    out: list[Any] = []
    for row in rows[:cap]:
        if isinstance(row, dict):
            out.append({k: (None if isinstance(v, (float, np.floating)) and not np.isfinite(v) else v)
                        for k, v in row.items()})
        else:
            out.append(row)
    return out


def _finite_float(params: dict[str, Any], key: str, *, positive: bool = False) -> float:
    raw = params[key]
    if isinstance(raw, bool):   # True/False would coerce to 1.0/0.0 silently
        raise ValueError(f"{key} must be a number.")
    v = float(raw)
    if not np.isfinite(v):
        raise ValueError(f"{key} must be a finite number.")
    if positive and not (v > 0):
        raise ValueError(f"{key} must be > 0.")
    return v


def _noise_estimate(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    """Per-channel noise (MAD + Gaussian σ) over a box, summarised.

    Defaults to the full spatial extent and full spectral depth; a caller can
    restrict it to an emission-free box / channel range for a cleaner estimate.
    Returns the median (and range) of the per-channel σ and MAD — the numbers a
    detection threshold (e.g. 3–5 σ) should be built on.
    """
    if not path:
        raise ValueError("noise_estimate requires a loaded cube.")
    from ..compute import worker_noise_estimate  # noqa: PLC0415
    ds = ScientificFitsDataset(path)
    # worker_noise_estimate reads squeeze_to_3d(raw) as (depth, height, width) —
    # numpy axis 0 (the channel axis) is the LAST active FITS axis. If the actual
    # spectral axis isn't that one, "per-channel" noise would be measured along a
    # spatial axis, so refuse rather than return a wrong number.
    if ds.active_axes and ds.cube_numpy_spectral_fits_axis() != ds.active_axes[-1]:
        raise ValueError(
            "noise_estimate needs the spectral axis to be the cube's last axis "
            "(e.g. NAXIS3); this cube's spectral axis is elsewhere."
        )
    # Mirror the worker's squeeze exactly (squeezed FITS sizes, reversed by numpy).
    squeezed = [s for s in ds.axis_sizes if s > 1]
    w = squeezed[0] if squeezed else 1
    h = squeezed[1] if len(squeezed) > 1 else 1
    nz = squeezed[2] if len(squeezed) > 2 else 1
    x0 = max(0, _int_param(params, "x0", 0))
    x1 = max(0, _int_param(params, "x1", w - 1))
    y0 = max(0, _int_param(params, "y0", 0))
    y1 = max(0, _int_param(params, "y1", h - 1))
    cs = max(0, _int_param(params, "channel_start", 0))
    ce = max(0, _int_param(params, "channel_end", max(0, nz - 1)))
    res = worker_noise_estimate(path, x0, x1, y0, y1, cs, ce)
    sigma = np.asarray(res.get("sigma", []), dtype="float64")
    mad = np.asarray(res.get("mad", []), dtype="float64")
    sigma = sigma[np.isfinite(sigma)]
    mad = mad[np.isfinite(mad)]
    return {
        "bunit": ds.intensity_unit,
        "channel_start": res.get("channel_start"),
        "channel_end": res.get("channel_end"),
        "num_channels": res.get("num_channels"),
        "region": res.get("region"),
        "blank_fraction": res.get("blank_fraction"),
        "sigma_median": float(np.median(sigma)) if sigma.size else None,
        "sigma_min": float(sigma.min()) if sigma.size else None,
        "sigma_max": float(sigma.max()) if sigma.size else None,
        "mad_median": float(np.median(mad)) if mad.size else None,
        "mad_min": float(mad.min()) if mad.size else None,
        "mad_max": float(mad.max()) if mad.size else None,
        "note": "σ is the per-channel Gaussian noise (MAD-based); use k×σ for a k-sigma threshold.",
    }


def _aperture_photometry(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    """Background-subtracted aperture flux at a sky position (needs WCS).

    ``ra_deg``/``dec_deg`` and ``aperture_arcsec`` are required; the background
    annulus defaults to [aperture, 2×aperture] when not given. ``channel`` selects
    a cube plane (omit for a 2-D image).
    """
    if not path:
        raise ValueError("aperture_photometry requires a loaded image or cube.")
    from ..compute import worker_aperture_photometry  # noqa: PLC0415
    ra = _finite_float(params, "ra_deg")
    dec = _finite_float(params, "dec_deg")
    ap = _finite_float(params, "aperture_arcsec", positive=True)
    inner = float(params.get("annulus_inner_arcsec", ap))
    outer = float(params.get("annulus_outer_arcsec", 2.0 * ap))
    if not (np.isfinite(inner) and np.isfinite(outer)):
        raise ValueError("annulus radii must be finite.")
    if not (0 < inner < outer):
        raise ValueError("require 0 < annulus_inner_arcsec < annulus_outer_arcsec.")
    channel = None if params.get("channel") is None else max(0, _int_param(params, "channel"))
    return worker_aperture_photometry(path, channel, ra, dec, ap, inner, outer)


def _source_gaussfit(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    """Fit a 2-D elliptical Gaussian to a source (needs WCS).

    Returns peak, integrated flux (Jy when beam-corrected), fitted and
    beam-deconvolved FWHMs and position angle — a compact source characterisation.
    ``ra_deg``/``dec_deg`` and ``box_arcsec`` (the fit cut-out size) are required;
    ``channel`` selects a cube plane (omit for a 2-D image).

    Uncertainties: ``error_method`` says how they were obtained. "empirical" means
    measured by injecting the fitted model at source-free positions and refitting,
    which is correct for beam-correlated noise. "covariance" means no clean
    positions were available (a crowded or small field), and then the ``*_err``
    values are **null** on purpose — the raw curve_fit figures survive under
    ``diagnostic_covariance_err`` but are 3–8x optimistic on interferometric data
    and must not be quoted as uncertainties. Say which case applies.
    """
    if not path:
        raise ValueError("source_gaussfit requires a loaded image or cube.")
    from ..compute import worker_gauss_fit_2d  # noqa: PLC0415
    ra = _finite_float(params, "ra_deg")
    dec = _finite_float(params, "dec_deg")
    box = _finite_float(params, "box_arcsec", positive=True)
    channel = None if params.get("channel") is None else max(0, _int_param(params, "channel"))
    return worker_gauss_fit_2d(path, channel, ra, dec, box)


def _angular_power_spectrum(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    """Relative (un-calibrated) radial power spectrum of a loaded 2-D map.

    Bins the 2-D Fourier power of the map's pixel grid into ``n_bins`` radial
    bins (no HEALPix). This is a RELATIVE spectrum — the amplitude is not a
    calibrated angular C(ℓ); use it to compare structure scales, and quote the
    worker's own caveat, not an absolute C(ℓ).

    ``cl_err`` is the uncertainty of THIS windowed relative estimator and is
    **null** for a bin with fewer than 3 modes, where none is estimable — report
    the null, do not treat it as zero. Judge a bin by its EFFECTIVE mode count,
    ``n_modes / mode_coupling**2``: with the Hann window's 1.94, eight raw modes
    are only about two effective ones, so a bin can look populated and still be
    poorly determined.
    """
    if not path:
        raise ValueError("angular_power_spectrum requires a loaded map.")
    from ..compute import worker_angular_power_spectrum  # noqa: PLC0415
    channel = max(0, _int_param(params, "channel", 0))
    n_bins = max(2, _int_param(params, "n_bins", 64))
    return worker_angular_power_spectrum(path, channel, n_bins)


def _resolve_cube_spectrum(path: str, params: dict[str, Any]) -> tuple[Any, dict[str, Any], str, float | None]:
    """Resolve a cube position and extract its spectrum (probe or aperture).

    Shared by fit_line and plot_spectrum. Position: ra_deg/dec_deg (needs WCS) or
    x/y (pixel). ``radius_arcsec`` → mean-spectrum aperture, else single-pixel
    probe. Guards the CENTRE inside the cube's spatial extent. Returns
    (dataset, spec, extraction, radius_pix).
    """
    from ..compute import worker_spectral_aperture, worker_spectral_probe  # noqa: PLC0415
    ds = ScientificFitsDataset(path)
    if params.get("ra_deg") is not None or params.get("dec_deg") is not None:
        ra = _finite_float(params, "ra_deg")
        dec = _finite_float(params, "dec_deg")
        celestial = ds.wcs.celestial if ds.wcs is not None else None
        if celestial is None:
            raise ValueError("no celestial WCS; give pixel x,y instead of ra_deg/dec_deg.")
        pix = celestial.all_world2pix([[ra, dec]], 0)[0]
        x, y = float(pix[0]), float(pix[1])
    elif params.get("x") is not None and params.get("y") is not None:
        x = _finite_float(params, "x")
        y = _finite_float(params, "y")
    else:
        raise ValueError("a position is required: ra_deg+dec_deg or x+y (pixel).")

    # Require the CENTRE inside the cube's spatial extent — an aperture whose
    # centre is outside but whose disc clips the edge would otherwise yield a
    # lopsided spectrum indistinguishable from a real one.
    geom = ds.geometry_metadata()
    w = int(geom.get("width", 0))
    h = int(geom.get("height", 0))
    if not (0.0 <= x <= w - 1) or not (0.0 <= y <= h - 1):
        raise ValueError(
            f"position (x={x:.1f}, y={y:.1f}) is outside the cube's spatial "
            f"extent ({w}×{h}).")

    radius_pix: float | None = None
    if params.get("radius_arcsec") is not None:
        r_arcsec = _finite_float(params, "radius_arcsec", positive=True)
        scale = ds.spatial_pixel_scale_arcsec()
        if not (scale > 0):
            raise ValueError("pixel scale unavailable; pass x/y and omit radius_arcsec.")
        radius_pix = max(1.0, r_arcsec / scale)
        spec = worker_spectral_aperture(path, x, y, radius_pix)
        extraction = "aperture"
    else:
        spec = worker_spectral_probe(path, x, y)
        extraction = "probe"
    if not spec.get("valid", True):
        raise ValueError(spec.get("error", "spectrum extraction failed."))
    return ds, spec, extraction, radius_pix


def _fit_line(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    """Extract a spectrum at a position and fit a Gaussian (+ optional baseline),
    or, with ``components``, 1 to 8 Gaussian or Lorentzian lines together.

    Position: give ``ra_deg``/``dec_deg`` (needs WCS) or ``x``/``y`` (pixel). With
    ``radius_arcsec`` it fits the mean spectrum over a circular aperture; without
    it, a single-pixel probe. Returns peak, center, σ and FWHM (in the spectral
    axis unit) and integrated flux, EACH with a 1-sigma uncertainty (``*_err``,
    null when the fit covariance was undefined), plus continuum, equivalent width
    and residual RMS, which carry no uncertainty.
    ``spectral_correlation_factor`` is the effective-sample factor the errors were
    inflated by for correlated channels (1 = independent); when
    ``spectral_correlation_note`` is non-empty, repeat its caveat — a large factor
    can equally mean the single-Gaussian model is wrong.
    """
    if not path:
        raise ValueError("fit_line requires a loaded cube.")
    from ..compute import worker_line_fit  # noqa: PLC0415
    ds, spec, extraction, radius_pix = _resolve_cube_spectrum(path, params)
    components = params.get("components")
    if components is not None:
        # Several lines (issue #492): the same worker the /v1/spectral/linefit
        # route and the desktop's fit run. Only the numbers go back to the
        # model: the curves are for plotting, thousands of values it cannot use.
        if not isinstance(components, list) or not 1 <= len(components) <= 8:
            raise ValueError("components must be a list of 1 to 8 lines.")
        fit = worker_line_fit(
            spec["values"], spec["spectral_axis"], True,
            params.get("x_min"), params.get("x_max"), components,
            str(params.get("baseline", "linear")), None)
        fit.pop("curve", None)
        residual = fit.pop("residual", {}).get("values", [])
        fit["residual_max_abs"] = float(max((abs(v) for v in residual), default=0.0))
    else:
        fit = worker_line_fit(spec["values"], spec["spectral_axis"],
                              bool(params.get("with_baseline", True)))
    return {
        "extraction": extraction,
        "pixel_x": spec.get("x"),
        "pixel_y": spec.get("y"),
        "radius_pix": radius_pix,
        "n_pix": spec.get("n_pix", 1),
        "n_channels": len(spec["values"]),
        "spectral_unit": spec.get("spectral_unit"),
        "spectral_type": spec.get("spectral_type"),
        "bunit": ds.intensity_unit,
        **fit,
    }


def _find_sources(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    """Run SoFiA-2 source finding on the cube and return the detection catalogue.

    Requires the SoFiA-2 binary on the server (VISIVO_SOFIA_BIN to override).
    Runs with SoFiA's defaults and returns the number of detections plus (a
    capped list of) their catalogue rows. Heavy: this launches the external
    finder over the whole cube.
    """
    if not path:
        raise ValueError("find_sources requires a loaded cube.")
    import shutil  # noqa: PLC0415
    import tempfile  # noqa: PLC0415

    from ..compute import resolve_sofia_bin, worker_sofia  # noqa: PLC0415
    if not resolve_sofia_bin():
        raise ValueError(
            "SoFiA-2 is not installed on the server (looked for 'sofia2'/'sofia'; "
            "set VISIVO_SOFIA_BIN)."
        )
    # Cap the returned rows so a huge requested value can't bloat the next LLM turn.
    max_sources = min(100, max(1, _int_param(params, "max_sources", 20)))
    out_dir = tempfile.mkdtemp(prefix="sofia_copilot_")
    try:
        # Bound the finder to under the assistant's own request deadline so a slow
        # SoFiA run can't keep occupying the session/assistant slots afterwards.
        res = worker_sofia(path, out_dir, None, timeout=100.0)
    finally:
        shutil.rmtree(out_dir, ignore_errors=True)   # copilot only needs the catalogue
    if not res.get("valid", True):
        raise ValueError(res.get("error", "source finding failed."))
    sources = res.get("sources", []) or []
    n = int(res.get("n_sources", len(sources)))
    return {
        "n_sources": n,
        "sources": _finite_rows(sources, max_sources),   # cap + nan/inf → None
        "sources_truncated": n > max_sources,
    }


_CROSSMATCH_CATALOGUES = ("simbad", "2mass", "nvss", "first")


def _cross_match(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    """Cross-match the loaded image/cube footprint against an external catalogue.

    Catalogues: simbad, 2mass, nvss, first (via astroquery). Returns the number
    of known catalogued sources in the field and their rows — so the copilot can
    say what is already known at this position. Requires WCS.
    """
    if not path:
        raise ValueError("cross_match requires a loaded image or cube.")
    from ..compute import worker_crossmatch  # noqa: PLC0415
    catalogue = str(params.get("catalogue", "simbad")).strip().lower()
    if catalogue not in _CROSSMATCH_CATALOGUES:
        raise ValueError(f"catalogue must be one of {list(_CROSSMATCH_CATALOGUES)}")
    radius = (_finite_float(params, "radius_arcsec", positive=True)
              if params.get("radius_arcsec") is not None else 60.0)
    max_sources = min(500, max(1, _int_param(params, "max_sources", 100)))
    res = worker_crossmatch(path, radius, catalogue, max_sources)
    if not res.get("valid", True):
        raise ValueError(res.get("error", "cross-match failed."))
    # The catalogue's own columns are for the Catalogue table; the copilot keeps the
    # position and name it always had (and the answer stays small).
    sources = [{k: v for k, v in src.items() if k != "extra"}
               for src in (res.get("sources", []) or [])]
    return {
        "catalogue": catalogue,
        "radius_arcsec": radius,
        "n_sources": int(res.get("n_sources", len(sources))),
        "centre_ra_deg": res.get("centre_ra_deg"),
        "centre_dec_deg": res.get("centre_dec_deg"),
        "catalogue_host": res.get("catalogue_host", ""),
        "sources": _finite_rows(sources, max_sources),
        "truncated": bool(res.get("truncated", False)),
    }


# ── Action executors (emit a viewer directive; the desktop app applies it) ────
# These do NOT compute a result — they validate the parameters and return an
# {"action": <directive>, "status": "queued"} envelope. The directive's ``type``
# routes it, in the app, to the active viewer's copilot-action handler. All are
# display-only and reversible (the app snapshots state before applying, and
# offers Undo), so the copilot can regulate the visualisation autonomously.

def _act(directive: dict[str, Any]) -> dict[str, Any]:
    return {"action": directive, "status": "queued"}


def _act_set_colormap(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    name = str(params.get("name", "")).strip()
    if not name:
        raise ValueError("colormap name must be a non-empty string")
    return _act({"type": "set_colormap", "name": name})


def _act_set_threshold(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    value = float(params["value"])
    if not np.isfinite(value):
        raise ValueError("threshold must be a finite number")
    return _act({"type": "set_threshold", "value": value})


def _act_set_render_mode(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    mode = str(params.get("mode", "")).lower()
    if mode not in ("volume", "isosurface"):
        raise ValueError("mode must be 'volume' or 'isosurface'")
    return _act({"type": "set_render_mode", "mode": mode})


def _act_set_blend_mode(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    mode = str(params.get("mode", "")).lower()
    if mode not in ("composite", "mip", "minip"):
        raise ValueError("mode must be 'composite', 'mip', or 'minip'")
    return _act({"type": "set_blend_mode", "mode": mode})


def _act_goto_channel(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    index = int(params["index"])
    if index < 0:
        raise ValueError("channel index must be >= 0")
    return _act({"type": "goto_channel", "index": index})


def _act_reset_camera(_path: str | None, _params: dict[str, Any]) -> dict[str, Any]:
    return _act({"type": "reset_camera"})


_SCALINGS = ("linear", "log", "sqrt", "square", "power")


def _act_set_scaling(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    scale = str(params.get("scale", "")).strip().lower()
    if scale not in _SCALINGS:
        raise ValueError(f"scale must be one of {list(_SCALINGS)}")
    return _act({"type": "set_scaling", "scale": scale})


def _act_set_color_field(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    field = str(params.get("field", "")).strip()
    if not field:
        raise ValueError("field is required (a column/field name to colour by).")
    return _act({"type": "set_color_field", "field": field})


def _act_show_sources(_path: str | None, _params: dict[str, Any]) -> dict[str, Any]:
    return _act({"type": "show_sources"})


def _act_plot_spectrum(path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    """ACTION: extract the spectrum at a position (server-side, so no viewer
    coordinate math) and emit a directive carrying the axis+values for the cube
    to pin as a 1-D spectrum panel. With ``fit=true`` the viewer also fits a
    Gaussian and OVERLAYS the model curve on the profile (use fit_line for the
    numbers).
    """
    if not path:
        raise ValueError("plot_spectrum requires a loaded cube.")
    _ds, spec, extraction, _radius_pix = _resolve_cube_spectrum(path, params)
    return _act({
        "type": "pin_spectrum",
        "axis": spec["spectral_axis"],
        "values": spec["values"],
        "spectral_type": spec.get("spectral_type"),
        "spectral_unit": spec.get("spectral_unit"),
        "extraction": extraction,
        "pixel_x": spec.get("x"),
        "pixel_y": spec.get("y"),
        "fit": bool(params.get("fit", False)),   # viewer overlays a Gaussian fit
    })


def _act_compute_moment(_path: str | None, params: dict[str, Any]) -> dict[str, Any]:
    order = int(params.get("order", 0))
    if order not in (0, 1, 2):
        raise ValueError("moment order must be 0, 1, or 2")
    directive: dict[str, Any] = {"type": "compute_moment", "order": order}
    for k in ("channel_start", "channel_end"):
        if k in params:
            directive[k] = int(params[k])
    for k in ("mask_enabled", "threshold_auto"):
        if k in params:
            directive[k] = bool(params[k])
    if "threshold_value" in params:
        directive["threshold_value"] = float(params["threshold_value"])
    return _act(directive)


# ── Registry ─────────────────────────────────────────────────────────────────

TOOLS: dict[str, AssistantTool] = {
    t.name: t for t in [
        AssistantTool(
            name="list_datasets",
            description=(
                "List every dataset/view currently open (id, kind, label, shape), "
                "flagging the active one. Call this when the user refers to another "
                "view or wants to correlate datasets (e.g. a cube and a 2-D image "
                "of the same field), then pass a tool's dataset_id argument to "
                "target a specific one."
            ),
            parameters={"type": "object", "properties": {}, "additionalProperties": False},
            executor=_list_datasets, wants_context=True, targetable=False,
        ),
        AssistantTool(
            name="dataset_metadata",
            description=(
                "Return the loaded cube's metadata: BUNIT, synthesized beam "
                "(BMAJ/BMIN/BPA), whether a per-channel beam table is present, "
                "WCS status/warnings, CTYPE/CUNIT per axis, and the pixel scale. "
                "Call this first to know the units and frame before interpreting "
                "any other result."
            ),
            parameters={"type": "object", "properties": {}, "additionalProperties": False},
            executor=_dataset_metadata,
        ),
        AssistantTool(
            name="cube_statistics",
            description=(
                "Full-resolution, out-of-core pixel statistics of the whole cube "
                "(min, max, mean, std via Chan's algorithm, median, valid/blank "
                "counts). Units are the cube's BUNIT."
            ),
            parameters={"type": "object", "properties": {}, "additionalProperties": False},
            executor=_cube_statistics,
        ),
        AssistantTool(
            name="moment_map_summary",
            description=(
                "Compute a moment map over a channel range and return SUMMARY "
                "facts (unit, value range, mean/median, finite-pixel count), not "
                "the pixel array. order 0=integrated intensity, 1=velocity field, "
                "2=velocity dispersion σ (set moment2_variance=true for variance σ²). "
                "The channel range is inclusive; omit both ends for the whole cube."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "order": {"type": "integer", "enum": [0, 1, 2]},
                    "channel_start": {"type": "integer"},
                    "channel_end": {"type": "integer"},
                    "mask_enabled": {"type": "boolean"},
                    "threshold_value": {"type": "number"},
                    "moment2_variance": {"type": "boolean"},
                },
                "required": ["order"],
                "additionalProperties": False,
            },
            executor=_moment_map_summary,
        ),
        AssistantTool(
            name="hi_products",
            description=(
                "Optically-thin HI column density (N_HI, cm^-2) map summary and, "
                "when distance_mpc is given, the integrated HI mass (M_sun) from "
                "moment-0. Requires a Jy/beam cube with a known beam and a "
                "velocity axis (or rest_freq_hz for a frequency axis). The "
                "channel range is inclusive; omit both ends for the whole cube."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "channel_start": {"type": "integer"},
                    "channel_end": {"type": "integer"},
                    "distance_mpc": {"type": "number"},
                    "mask_enabled": {"type": "boolean"},
                    "threshold_value": {"type": "number"},
                    "threshold_auto": {"type": "boolean"},
                    "rest_freq_hz": {"type": "number"},
                },
                "additionalProperties": False,
            },
            executor=_hi_products,
        ),
        AssistantTool(
            name="noise_estimate",
            description=(
                "Per-channel noise of the cube (Gaussian σ and MAD), summarised "
                "as the median/min/max σ over a box and channel range. Defaults to "
                "the whole cube; pass an emission-free x0/x1/y0/y1 box for a cleaner "
                "estimate. Use this to ground a detection threshold (k×σ)."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "x0": {"type": "integer"}, "x1": {"type": "integer"},
                    "y0": {"type": "integer"}, "y1": {"type": "integer"},
                    "channel_start": {"type": "integer"},
                    "channel_end": {"type": "integer"},
                },
                "additionalProperties": False,
            },
            executor=_noise_estimate,
        ),
        AssistantTool(
            name="aperture_photometry",
            description=(
                "Background-subtracted aperture flux at a sky position (RA/DEC in "
                "degrees). Requires WCS. Reports the raw sum with its unit and, for "
                "beam-corrected data, the flux in Jy. Give aperture_arcsec (and "
                "optionally the background annulus); channel selects a cube plane."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "ra_deg": {"type": "number"},
                    "dec_deg": {"type": "number"},
                    "aperture_arcsec": {"type": "number"},
                    "annulus_inner_arcsec": {"type": "number"},
                    "annulus_outer_arcsec": {"type": "number"},
                    "channel": {"type": "integer"},
                },
                "required": ["ra_deg", "dec_deg", "aperture_arcsec"],
                "additionalProperties": False,
            },
            executor=_aperture_photometry,
        ),
        AssistantTool(
            name="source_gaussfit",
            description=(
                "Fit a 2-D elliptical Gaussian to a source at a sky position "
                "(RA/DEC in degrees). Requires WCS. Uncertainties are null when "
                "error_method is 'covariance' (no clean sky to measure them on), "
                "report that rather than quoting the diagnostic figures. "
                "Returns peak, integrated flux "
                "(Jy when beam-corrected), fitted and beam-deconvolved FWHMs and "
                "position angle. Give box_arcsec (fit cut-out size); channel selects "
                "a cube plane."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "ra_deg": {"type": "number"},
                    "dec_deg": {"type": "number"},
                    "box_arcsec": {"type": "number"},
                    "channel": {"type": "integer"},
                },
                "required": ["ra_deg", "dec_deg", "box_arcsec"],
                "additionalProperties": False,
            },
            executor=_source_gaussfit,
        ),
        AssistantTool(
            name="angular_power_spectrum",
            description=(
                "RELATIVE (un-calibrated) radial power spectrum of a loaded 2-D "
                "map (e.g. a cosmological / CMB-like map), binned into n_bins "
                "radial bins from the map's Fourier power. NOT a calibrated "
                "angular C(ℓ) - use it to compare structure scales, and quote the "
                "worker's caveat. cl_err is null for a bin with fewer than 3 modes "
                "(no error is estimable there), say so rather than reading it as "
                "zero. channel selects a plane for a cube."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "channel": {"type": "integer"},
                    "n_bins": {"type": "integer"},
                },
                "additionalProperties": False,
            },
            executor=_angular_power_spectrum,
        ),
        AssistantTool(
            name="fit_line",
            description=(
                "Extract a 1-D spectrum at a position in the cube and fit a "
                "Gaussian (+ optional linear baseline). Position: ra_deg+dec_deg "
                "(needs WCS) or x+y (pixel). With radius_arcsec it uses the mean "
                "spectrum over a circular aperture, else a single-pixel probe. "
                "Returns peak, center, σ, FWHM (in the spectral axis unit), "
                "integrated flux - those five with 1-sigma uncertainties, plus "
                "continuum, equivalent width and residual RMS, which have none. "
                "Report the uncertainties, and pass on spectral_correlation_note "
                "when it is present. For blended lines pass `components` "
                "(1-8, gaussian or lorentzian) and a `baseline` "
                "(none/constant/linear): the answer then lists each "
                "component's centre, FWHM, peak and integrated flux with "
                "uncertainties, plus chi2/dof; say if reduced_chi2 is above ~3 "
                "or fit_warning is set."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "ra_deg": {"type": "number"},
                    "dec_deg": {"type": "number"},
                    "x": {"type": "number"},
                    "y": {"type": "number"},
                    "radius_arcsec": {"type": "number"},
                    "with_baseline": {"type": "boolean"},
                    "components": {
                        "type": "array",
                        "minItems": 1,
                        "maxItems": 8,
                        "description": (
                            "Fit several lines at once instead of one Gaussian. "
                            "Each: type gaussian|lorentzian, optionally center, "
                            "fwhm, amplitude (peak above the baseline) in the "
                            "spectral axis unit, fix_center/fix_fwhm/"
                            "fix_amplitude, and range [lo, hi] where the line is. "
                            "What is left out is found automatically. The result "
                            "has one entry per component (center, fwhm, peak, "
                            "integrated_flux, each with *_err), the baseline, "
                            "chi2, dof and reduced_chi2."),
                        "items": {"type": "object"},
                    },
                    "baseline": {"type": "string", "enum": ["none", "constant", "linear"]},
                    "x_min": {"type": "number"},
                    "x_max": {"type": "number"},
                },
                "additionalProperties": False,
            },
            executor=_fit_line,
        ),
        AssistantTool(
            name="find_sources",
            description=(
                "Run SoFiA-2 source finding on the whole cube and return the "
                "detection catalogue (number of sources + their rows). Requires "
                "the SoFiA-2 binary on the server. HEAVY, launches the external "
                "finder over the full cube; call it only when the user asks to "
                "detect/find sources."
            ),
            parameters={
                "type": "object",
                "properties": {"max_sources": {"type": "integer",
                                               "minimum": 1, "maximum": 100}},
                "additionalProperties": False,
            },
            executor=_find_sources,
        ),
        AssistantTool(
            name="cross_match",
            description=(
                "Cross-match the loaded field's footprint against an external "
                "catalogue (catalogue ∈ {simbad, 2mass, nvss, first}) within "
                "radius_arcsec, to report what sources are ALREADY KNOWN here. "
                "Requires WCS + astroquery on the server. Returns the field centre "
                "and the matched catalogue rows."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "catalogue": {"type": "string",
                                  "enum": list(_CROSSMATCH_CATALOGUES)},
                    "radius_arcsec": {"type": "number"},
                    "max_sources": {"type": "integer", "minimum": 1, "maximum": 500},
                },
                "additionalProperties": False,
            },
            executor=_cross_match,
        ),
        AssistantTool(
            name="cosmology_distance",
            description=(
                "Comoving / luminosity / angular-diameter distance for a redshift "
                "under a named cosmology (Planck18/Planck15/Planck13/WMAP9), via "
                "astropy. Distances in Mpc."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "redshift": {"type": "number"},
                    "model": {"type": "string"},
                },
                "required": ["redshift"],
                "additionalProperties": False,
            },
            executor=_cosmology_distance, targetable=False,
        ),
        AssistantTool(
            name="catalogue_summary",
            description=(
                "Structure of the loaded point catalogue (cosmology catalogue, VBT "
                "point cloud, or one particle type of a Gadget snapshot, with its "
                "redshift, cosmology, units and physical conversions): number of "
                "rows, columns with their types, the detected "
                "coordinate system (RA/DEC or Cartesian X/Y/Z), and per numeric "
                "column min/max/mean/finite-count. Use this to know what a "
                "redshift / position catalogue contains before reasoning about it. "
                "Combine a redshift column's range with cosmology_distance to "
                "convert to distances. For a Gadget-4 SubFind catalogue, "
                "subfind_velocity_check=N also compares the N most massive "
                "subhalos' stored velocity with their member particles' in the "
                "snapshot beside it, and says which velocity convention "
                "(svel=) the catalogue uses. When the window has filters or 3-D "
                "regions applied the answer also carries `selection`: how many "
                "rows they select and, with field=<column>, that column's sum, "
                "mean, median and percentiles over exactly those rows."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "max_columns": {"type": "integer"},
                    "subfind_velocity_check": {"type": "integer"},
                    "field": {"type": "string",
                              "description": "A numeric column to describe over the "
                                             "window's selected rows."},
                },
                "additionalProperties": False,
            },
            executor=_catalogue_summary, wants_context=True,
        ),
        AssistantTool(
            name="vbt_summary",
            description=(
                "Structure of the loaded VBT (Visual Binary Table) point/volume "
                "dataset: number of rows, whether it is a point or volume table, "
                "and per field min/max/mean/finite-count. Use this to know what a "
                "VBT contains before reasoning about it or recolouring by a field."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "max_fields": {"type": "integer"},
                },
                "additionalProperties": False,
            },
            executor=_vbt_summary, wants_context=True,
        ),
        # ── Cube visualisation actions (display-only, reversible) ─────────────
        AssistantTool(
            name="set_colormap",
            description=(
                "ACTION: change the active view's colour map to better reveal "
                "structure (e.g. inferno, viridis, magma, gray, cubehelix). Works "
                "for both the 3-D cube and 2-D image viewers."
            ),
            parameters={
                "type": "object",
                "properties": {"name": {"type": "string"}},
                "required": ["name"], "additionalProperties": False,
            },
            executor=_act_set_colormap, is_action=True,
        ),
        AssistantTool(
            name="set_threshold",
            description=(
                "ACTION: set the rendering / isosurface threshold (in the cube's "
                "BUNIT) to hide noise and emphasise a source. Use cube_statistics "
                "first to pick a sensible value (e.g. a few × RMS)."
            ),
            parameters={
                "type": "object",
                "properties": {"value": {"type": "number"}},
                "required": ["value"], "additionalProperties": False,
            },
            executor=_act_set_threshold, is_action=True,
        ),
        AssistantTool(
            name="set_render_mode",
            description="ACTION: switch the 3-D representation between 'volume' and 'isosurface'.",
            parameters={
                "type": "object",
                "properties": {"mode": {"type": "string", "enum": ["volume", "isosurface"]}},
                "required": ["mode"], "additionalProperties": False,
            },
            executor=_act_set_render_mode, is_action=True,
        ),
        AssistantTool(
            name="set_blend_mode",
            description=(
                "ACTION: set the volume blend mode - 'composite' (opacity ray-cast), "
                "'mip' (maximum intensity, good to spot the brightest source), or "
                "'minip' (minimum intensity)."
            ),
            parameters={
                "type": "object",
                "properties": {"mode": {"type": "string", "enum": ["composite", "mip", "minip"]}},
                "required": ["mode"], "additionalProperties": False,
            },
            executor=_act_set_blend_mode, is_action=True,
        ),
        AssistantTool(
            name="goto_channel",
            description=(
                "ACTION: move the spectral slice to a given 0-based channel index "
                "(e.g. the channel where a source peaks)."
            ),
            parameters={
                "type": "object",
                "properties": {"index": {"type": "integer"}},
                "required": ["index"], "additionalProperties": False,
            },
            executor=_act_goto_channel, is_action=True,
        ),
        AssistantTool(
            name="reset_camera",
            description=(
                "ACTION: reset the active view's camera to a default framing "
                "(frames the whole cube; refits the current image view)."
            ),
            parameters={"type": "object", "properties": {}, "additionalProperties": False},
            executor=_act_reset_camera, is_action=True,
        ),
        AssistantTool(
            name="set_scaling",
            description=(
                "ACTION: change the colour-mapping SCALE (transfer function) of the "
                "active view to reveal faint or high-dynamic-range structure. "
                "scale ∈ {linear, log, sqrt, square, power}. The 2-D image view "
                "supports linear/log; the cosmology catalogue supports all five."
            ),
            parameters={
                "type": "object",
                "properties": {"scale": {"type": "string",
                                         "enum": list(_SCALINGS)}},
                "required": ["scale"], "additionalProperties": False,
            },
            executor=_act_set_scaling, is_action=True,
        ),
        AssistantTool(
            name="set_color_field",
            description=(
                "ACTION: colour a point cloud by one of its fields/columns (e.g. "
                "'density', 'flux', a redshift column) to explore how a quantity "
                "varies in space. Applies to the VBT and cosmology catalogue point "
                "viewers. field is the column name (case-insensitive); use the name "
                "as reported by vbt_summary / catalogue_summary."
            ),
            parameters={
                "type": "object",
                "properties": {"field": {"type": "string"}},
                "required": ["field"], "additionalProperties": False,
            },
            executor=_act_set_color_field, is_action=True,
        ),
        AssistantTool(
            name="show_sources",
            description=(
                "ACTION: open SoFiA-2 source finding for the current cube and "
                "overlay the detection mask in the 3-D viewer. Use this when the "
                "user wants to SEE the detections in the view (use find_sources "
                "instead to just report the catalogue numbers)."
            ),
            parameters={"type": "object", "properties": {}, "additionalProperties": False},
            executor=_act_show_sources, is_action=True,
        ),
        AssistantTool(
            name="plot_spectrum",
            description=(
                "ACTION: extract the spectrum at a position in the cube and PIN it "
                "as a 1-D spectrum panel in the viewer (so the user sees the line "
                "profile). Position: ra_deg+dec_deg (needs WCS) or x+y (pixel); "
                "radius_arcsec → aperture-averaged, else a single-pixel probe. Set "
                "fit=true to also compute the Gaussian fit summary. Pair it with "
                "fit_line when the user wants both the numbers and the plot."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "ra_deg": {"type": "number"},
                    "dec_deg": {"type": "number"},
                    "x": {"type": "number"},
                    "y": {"type": "number"},
                    "radius_arcsec": {"type": "number"},
                    "fit": {"type": "boolean"},
                },
                "additionalProperties": False,
            },
            executor=_act_plot_spectrum, is_action=True,
        ),
        AssistantTool(
            name="compute_moment",
            description=(
                "ACTION: compute a moment map AND DISPLAY it as a new product in the "
                "session (added to Session Data / shown in a 2-D pane). order 0 = "
                "integrated intensity, 1 = velocity field, 2 = velocity dispersion σ. "
                "Prefer this over moment_map_summary when the user wants to SEE the "
                "map; use moment_map_summary only to report statistics without "
                "displaying. Omit the channel range for the full cube."
            ),
            parameters={
                "type": "object",
                "properties": {
                    "order": {"type": "integer", "enum": [0, 1, 2]},
                    "channel_start": {"type": "integer"},
                    "channel_end": {"type": "integer"},
                    "mask_enabled": {"type": "boolean"},
                    "threshold_value": {"type": "number"},
                    "threshold_auto": {"type": "boolean"},
                },
                "required": ["order"],
                "additionalProperties": False,
            },
            executor=_act_compute_moment, is_action=True,
        ),
    ]
}


def tool_specs(names: list[str] | None = None) -> list[dict[str, Any]]:
    """Render the registry as provider-ready tool specs.

    ``names=None`` renders the whole catalogue (the long-standing behaviour).
    A list renders only those tools, in the order given, so a DIFFERENT
    application can expose its own subset instead of the full scientific
    catalogue. Unknown names are an explicit error rather than a silent
    omission -- a silently dropped tool would surface much later as the model
    simply never calling it.
    """
    if names is None:
        return [t.spec() for t in TOOLS.values()]
    unknown = sorted({n for n in names if n not in TOOLS})
    if unknown:
        raise ValueError(
            f"unknown tool name(s): {unknown}. Registered: {sorted(TOOLS)}")
    return [TOOLS[n].spec() for n in names]
