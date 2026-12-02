"""Properties of every object of a SubFind/FoF catalogue (issue #596): stellar,
gas and black-hole mass and star formation rate for the stellar mass -
black-hole mass relation. The science is in app/object_properties.py; the
open tables, the periods, the chunked selection, the task protocol, the
declared physical units and the Workspace Exports are those of the profiles
and of the star formation route (routers/particle_profiles.py,
routers/star_formation.py), whose helpers this module uses."""
from __future__ import annotations

import asyncio
import math
import time
from contextlib import suppress
from pathlib import Path

import numpy as np
from fastapi import APIRouter, Depends, HTTPException

from .. import gadget_snapshot as gs
from .. import object_properties as op
from .. import particle_profiles as pp
from .. import snapshot_crop as sc
from ..auth import verify_token
from ..dependencies import _require_dataset, acquire_task_slot, task_slot_busy_error
from ..schemas import (
    BoxPopulationRequest, BoxPopulationResponse, ObjectPropertiesRequest, ObjectPropertiesResponse, TaskCreateResponse,
)
from ..sessions import Session, get_session
from .particle_profiles import (
    _check_numeric, _field_names, _length_unit, _monotonic, _periods, _require_catalogue,
    _selection_chunks, _stages, _task,
)
from .star_formation import _declared, _same_snapshot

router = APIRouter(tags=["catalogue"])
_auth = Depends(verify_token)

#: The relative difference between the catalogue's stellar mass and the sum
#: over its members' rows above which the snapshot is not in the catalogue's
#: order, and the objects it is checked on.
ORDER_TOLERANCE = 1.0e-2
ORDER_SAMPLE = 24
ORDER_MAX_ROWS = 5_000_000
#: The same output of a run: scale factors agree to this.
TIME_TOLERANCE = 1.0e-5

_BH_WHY = {
    "most_massive": "the most massive black hole within the object (ties: the closest to the "
                    "centre)",
    "closest": "the black hole closest to the object's centre",
    "lowest_potential": "the black hole with the lowest 'potential' value within the object",
    "sum": "the sum of every black hole within the object",
}


#: Named definitions of the simulation group's scripts (issue #707): the
#: request fields each sets when the request leaves them out. "nearest_bh" is
#: their post-processing tool (each subhalo's nearest black hole, kept within
#: two half-mass radii, stellar mass SMST[4]); "central_aperture" their
#: stand-alone analysis (uncontaminated groups, the most massive black hole
#: within one half-mass radius, the stars of a central's own ID list within
#: 36 comoving kpc/h).
DEFINITIONS = {
    "nearest_bh": {"membership": "catalogue", "bh_rule": "closest",
                   "bh_search_half_mass_factor": 2.0},
    # The same tool seen from the black holes (its Association = 1): each black
    # hole takes its nearest subhalo and is kept within twice that one's RHMS.
    "nearest_subhalo": {"membership": "catalogue", "bh_rule": "closest",
                        "bh_search_half_mass_factor": 2.0, "bh_association": "bh_to_subhalo"},
    "central_aperture": {"membership": "catalogue", "bh_rule": "most_massive",
                         "bh_search_half_mass_factor": 1.0, "central_star_aperture": 36.0,
                         "central_star_aperture_unit": "table", "uncontaminated_only": True},
}


def _resolve_definition(request: ObjectPropertiesRequest) -> ObjectPropertiesRequest:
    """The request with its named definition's fields filled in where the
    request did not state them (a field the request states always wins)."""
    if request.definition is None:
        return request
    return request.model_copy(update={k: v for k, v in DEFINITIONS[request.definition].items()
                                      if k not in request.model_fields_set})


def _kind_of(entry) -> tuple[str, str]:
    """``("group" | "subhalo", the catalogue's own file)`` of an open SubFind
    or FoF catalogue table: the particle type of its path (0 groups, 1
    subhalos)."""
    first, ptype = gs.split_ref(entry.get("path") or "")
    if ptype not in (0, 1) or not first or not gs.open_snapshot(first).is_subfind:
        raise ValueError("The catalogue must be a SubFind or FoF catalogue table: its groups "
                         "(type 0) or subhalos (type 1).")
    return ("group" if ptype == 0 else "subhalo"), first


def _component(entry):
    from ..point_table import resolve_component  # noqa: PLC0415
    return resolve_component(entry["path"])


def _column(component, name: str) -> np.ndarray:
    return np.asarray(component.column(name), dtype=np.float64)


def _require_whole(entry, what: str) -> None:
    """A particle table read from its snapshot, not a loaded sample: the sums
    of a sample are not the object's."""
    frame = entry.get("dataframe")
    if frame is not None and len(frame) != _component(entry).num_rows:
        raise ValueError(f"The {what} table is a loaded sample ({len(frame)} of "
                         f"{_component(entry).num_rows} rows): open the whole type.")


def _time_of(entry) -> float:
    return float((entry.get("snapshot") or {}).get("time") or 0.0)


def _plan(request, kind: str) -> dict:
    """Validate the request's combination and say which tables it needs."""
    mode = request.membership
    need = {"stars": bool(request.star_dataset_id), "gas": bool(request.gas_dataset_id),
            "bh": bool(request.bh_dataset_id)}
    if mode != "catalogue" and not any(need.values()):
        raise ValueError("Give star_dataset_id, gas_dataset_id and/or bh_dataset_id: the "
                         f"{mode} definition adds up particles.")
    hybrid = request.bh_search_half_mass_factor is not None
    central_ids = request.central_star_aperture is not None
    if (hybrid or central_ids) and mode != "catalogue":
        raise ValueError("bh_search_half_mass_factor and central_star_aperture complete the "
                         "catalogue's own masses with the snapshot's particles: use membership "
                         "'catalogue' (or a definition).")
    if hybrid and not need["bh"]:
        raise ValueError("bh_search_half_mass_factor searches the snapshot's black holes: give "
                         "bh_dataset_id.")
    if central_ids and not need["stars"]:
        raise ValueError("central_star_aperture sums the snapshot's stars: give "
                         "star_dataset_id.")
    if central_ids and kind != "subhalo":
        raise ValueError("central_star_aperture needs a subhalo catalogue.")
    if request.bh_association == "bh_to_subhalo" and not (hybrid and kind == "subhalo"):
        raise ValueError("bh_association 'bh_to_subhalo' takes each black hole to its nearest "
                         "subhalo: it needs a subhalo catalogue, bh_dataset_id and "
                         "bh_search_half_mass_factor.")
    rule = request.bh_rule or ("sum" if mode == "catalogue" and not hybrid else "most_massive")
    if mode == "catalogue" and rule != "sum" and not hybrid:
        raise ValueError(f"The catalogue holds the sum of an object's black holes only; the "
                         f"rule {rule!r} needs membership 'members' or 'aperture', or "
                         "bh_search_half_mass_factor with the snapshot's black holes.")
    if mode == "catalogue" and request.centre != "catalogue":
        raise ValueError("The stellar centre is found from the snapshot's stars: use membership "
                         "'members' or 'aperture'.")
    if mode == "aperture" and request.aperture_unit == "half_mass_radius" and not need["stars"]:
        raise ValueError("A half-mass aperture is measured from the stars: give star_dataset_id.")
    if mode != "catalogue" and not need["stars"] and (
            request.min_stellar_mass_msun > 0 or request.min_star_particles > 0):
        raise ValueError("A minimum stellar mass or star count needs the stellar mass: give "
                         "a stars table (or a catalogue with the stellar mass).")
    if request.centrals_only and kind != "subhalo":
        raise ValueError("centrals_only needs a subhalo catalogue (a group is its own central).")
    return {"mode": mode, "rule": rule, "need": need, "hybrid": hybrid,
            "central_ids": central_ids}


def _catalogue_totals(session, request, cat, comp, kind, sel) -> dict:
    """The catalogue's own per-type masses, black-hole mass, SFR and counts."""
    prefix = kind
    names = set(comp.names)
    out, why, missing = {}, {}, []

    def mass(column, label, *alternatives):
        for name in (column, *alternatives):
            if name in names:
                return _column(comp, name)[sel] * _declared(cat, name, "Msun", f"The {label}")
        missing.append(column)
        return None

    # A Gadget-3 SubFind file (SMST of a subhalo, MSTR of a group) has the
    # mass of each particle type as stellar_mass_0 .. 5; index 4 is the stars.
    star = mass(f"{prefix}masstype_4", "stellar mass", "stellar_mass_4")
    star_column = f"{prefix}masstype_4" if f"{prefix}masstype_4" in names else "stellar_mass_4"
    gas = mass(f"{prefix}masstype_0", "gas mass")
    bh = mass(f"{prefix}bhmass", "black-hole mass")
    sfr_col = f"{prefix}sfr"
    sfr = None
    if sfr_col in names:
        sfr = _column(comp, sfr_col)[sel] * _declared(cat, sfr_col, "Msun/yr", "The SFR")
    else:
        missing.append(sfr_col)
    if star is not None:
        out["stellar_mass_msun"] = star
        why["stellar_mass_msun"] = f"the catalogue's {star_column}: its own definition"
    if gas is not None:
        out["gas_mass_msun"] = gas
        why["gas_mass_msun"] = f"the catalogue's {prefix}masstype_0"
    if bh is not None:
        out["bh_mass_msun"] = bh
        why["bh_mass_msun"] = (f"the catalogue's {prefix}bhmass: the sum of the object's "
                               "black holes' subgrid mass")
    if sfr is not None:
        out["sfr_msun_yr"] = sfr
        why["sfr_msun_yr"] = f"the catalogue's {prefix}sfr, Msun/yr"
    for column, key in ((f"{prefix}lentype_4", "n_star"), (f"{prefix}lentype_0", "n_gas"),
                        (f"{prefix}lentype_5", "n_bh")):
        if column in names:
            out[key] = np.asarray(comp.column(column), dtype=np.int64)[sel]
    if not out:
        raise ValueError("The catalogue has none of the per-type mass, black-hole mass or SFR "
                         "columns; use membership 'members' or 'aperture'.")
    return {"columns": out, "definitions": why, "missing": missing}


def _check_order(kind, star_entry, cat, offsets, lengths, comp, warnings) -> str:
    """The snapshot's rows must be the catalogue's order: the stars of a
    sample of objects, summed over their runs, must give the catalogue's own
    stellar mass. Both masses are taken to Msun through the factors their
    readers declare, so tables stored in different mass units compare fairly.
    Returns what was verified."""
    column = f"{kind}masstype_4"
    if star_entry is None or column not in comp.names or "mass" not in _field_names(star_entry):
        warnings.append("The order of the snapshot's rows could not be checked against the "
                        "catalogue (no stars table with a mass, or no per-type mass column): "
                        "only that every run lies inside the snapshot was verified.")
        return "runs inside the snapshot only"
    stars = _component(star_entry)
    star_factor = _declared(star_entry, "mass", "Msun", "The stellar mass")
    cat_mass = _column(comp, column) * _declared(cat, column, "Msun", "The catalogue's mass")
    candidates = np.flatnonzero((lengths[:, 4] > 0) & (lengths[:, 4] <= ORDER_MAX_ROWS)
                                & (cat_mass > 0))
    if not candidates.size:
        return "no object with stars to check"
    pick = candidates[np.unique(np.linspace(0, len(candidates) - 1,
                                            min(ORDER_SAMPLE, len(candidates))).astype(int))]
    worst = 0.0
    for i in pick:
        rows = np.arange(offsets[i, 4], offsets[i, 4] + lengths[i, 4])
        total = float(np.asarray(stars.take("mass", rows), dtype=np.float64).sum()) * star_factor
        worst = max(worst, abs(total - cat_mass[i]) / cat_mass[i])
    if worst > ORDER_TOLERANCE:
        raise ValueError(f"The snapshot is not in the catalogue's order: the stars of "
                         f"{len(pick)} {kind}s summed over their runs differ from the catalogue's "
                         f"stellar mass by up to {worst:.2%}. Members need the snapshot sorted by "
                         "group as Gadget-4 writes it; use membership 'aperture' otherwise.")
    return (f"{len(pick)} {kind}s: the stars summed over the runs agree with {column} to "
            f"{worst:.1e} (relative, at most)")


def _group_mask(request, cat_file: str, kind: str, comp, n_all: int) -> tuple[np.ndarray, str]:
    """Which objects belong to a group with no low-resolution contaminants
    (``num_contaminated`` is 0) and a total mass above
    ``min_group_mass_msun``; the group of a subhalo is its ``group_number``."""
    groups = comp if kind == "group" else gs.open_snapshot(cat_file).component(0)
    names = set(groups.names)
    need = (["num_contaminated"] if request.uncontaminated_only else []) + (
        ["group_mass"] if request.min_group_mass_msun > 0 else [])
    missing = [c for c in need if c not in names]
    if missing:
        raise ValueError("The catalogue's groups have no " + ", ".join(missing)
                         + " (SubFind's NCON and MTOT blocks): the group cut cannot be applied.")
    if kind == "group":
        index = np.arange(n_all)
    elif "group_number" in comp.names:
        index = np.asarray(comp.column("group_number"), dtype=np.int64)
    else:
        raise ValueError("The catalogue's subhalos have no group_number: their group is unknown.")
    valid = (index >= 0) & (index < groups.num_rows)
    at = np.where(valid, index, 0)
    ok, parts = valid.copy(), []
    if request.uncontaminated_only:
        ok &= np.asarray(groups.column("num_contaminated"), dtype=np.int64)[at] == 0
        parts.append("no low-resolution contaminants (NCON = 0)")
    if request.min_group_mass_msun > 0:
        physical = groups.physical().get("group_mass") or {}
        if physical.get("unit") != "Msun" or not physical.get("factor"):
            raise ValueError("The group mass cut needs group_mass declared in Msun by the reader.")
        ok &= (np.asarray(groups.column("group_mass"), dtype=np.float64)[at]
               * float(physical["factor"])) > request.min_group_mass_msun
        parts.append(f"total mass above {request.min_group_mass_msun:.6g} Msun (h removed)")
    return ok, "objects of groups with " + " and ".join(parts)


def _stage_bounds(rows: list[int]) -> list[tuple[float, float]]:
    """The share of a task's progress of each pass, by the rows it reads."""
    total = float(sum(rows)) or 1.0
    bounds, at = [], 0.0
    for n in rows:
        bounds.append((at / total, (at + n) / total))
        at += n
    return bounds


def _run(session, request: ObjectPropertiesRequest, progress=None, stop=None
         ) -> ObjectPropertiesResponse:
    started = time.monotonic()
    timing = {}
    request = _resolve_definition(request)
    cat = _require_dataset(session, request.catalogue_dataset_id)
    _require_catalogue(cat)
    kind, cat_file = _kind_of(cat)
    plan = _plan(request, kind)
    mode, rule = plan["mode"], plan["rule"]
    hybrid, central_ids = plan["hybrid"], plan["central_ids"]
    comp = _component(cat)
    n_all = comp.num_rows
    pos = list(request.position_fields)
    if len(pos) != 3:
        raise ValueError("Three position fields are needed.")
    _check_numeric(cat, pos)
    mass_column = f"{kind}_mass"
    warnings: list[str] = []

    # Which objects: centrals, the most massive.
    keep = np.ones(n_all, dtype=bool)
    centre_rule = "every object"
    if kind == "subhalo":
        centre_rule = "every subhalo, satellites included"
        if request.centrals_only:
            flags, how = op.central_flags(
                _column(comp, "subhalorankingr") if "subhalorankingr" in comp.names else None,
                _column(comp, "group_number") if "group_number" in comp.names else None, n_all)
            keep &= flags
            centre_rule = f"central subhalos only: {how}"
    if request.uncontaminated_only or request.min_group_mass_msun > 0:
        in_group, why_group = _group_mask(request, cat_file, kind, comp, n_all)
        keep &= in_group
        centre_rule += "; " + why_group
    if request.most_massive is not None:
        if mass_column not in comp.names:
            raise ValueError(f"The catalogue has no {mass_column!r} column to rank the objects by.")
        total = np.where(keep, _column(comp, mass_column), -np.inf)
        top = np.argsort(-total, kind="stable")[:request.most_massive]
        keep = np.zeros(n_all, dtype=bool)
        keep[top[np.isfinite(total[top])]] = True
    sel = np.flatnonzero(keep)
    if not sel.size:
        raise ValueError("No object is selected.")

    centres = np.stack([_column(comp, f)[sel] for f in pos], axis=1)
    out: dict[str, np.ndarray] = {"index": sel.astype(np.int64)}
    if kind == "subhalo" and "group_number" in comp.names:
        out["group"] = np.asarray(comp.column("group_number"), dtype=np.int64)[sel]
    if kind == "subhalo":
        try:
            flags, _ = op.central_flags(
                _column(comp, "subhalorankingr") if "subhalorankingr" in comp.names else None,
                _column(comp, "group_number") if "group_number" in comp.names else None, n_all)
            out["central"] = flags[sel].astype(np.int64)
        except ValueError:
            pass
    out["x"], out["y"], out["z"] = centres[:, 0], centres[:, 1], centres[:, 2]
    if mass_column in comp.names:
        out["catalogue_mass_msun"] = (_column(comp, mass_column)[sel]
                                      * _declared(cat, mass_column, "Msun", "The object's mass"))
    cat_meta = (cat.get("snapshot") or {})
    definitions: dict = {"objects": f"{kind}s of the catalogue; {centre_rule}",
                         "membership": mode}
    if request.definition:
        definitions["named_definition"] = {
            "name": request.definition,
            "fields": {k: getattr(request, k) for k in DEFINITIONS[request.definition]},
            "h": "removed with the snapshot's own HubbleParam (the group's script has 0.72 "
                 "in it)"}
    provenance: dict = {"catalogue": cat.get("path", ""), "centre": "the catalogue's "
                        f"{pos[0]}, {pos[1]}, {pos[2]}"
                        + (": the position SubFind gives the object (its most bound / lowest "
                           "potential particle)" if gs.open_snapshot(cat_file).producer else
                           ": the centre the legacy catalogue states (its group centre of mass)")}
    units_note = {}
    lfactor = None
    particle = {"stars": None, "gas": None, "bh": None}
    reference = None

    if mode == "catalogue":
        got = _catalogue_totals(session, request, cat, comp, kind, sel)
        out.update(got["columns"])
        definitions.update({k: v for k, v in got["definitions"].items()})
        definitions["black_hole"] = ("the catalogue's own sum of the object's black holes "
                                     "(" + _BH_WHY["sum"] + ")")
        if got["missing"]:
            warnings.append("The catalogue has no " + ", ".join(got["missing"])
                            + ": those columns are left out.")
    if mode != "catalogue" or hybrid or central_ids:
        # The catalogue's own masses, completed by the snapshot's black holes
        # and/or the stars of its centrals (issue #707): only those tables.
        wanted = {"stars": mode != "catalogue" or central_ids, "gas": mode != "catalogue",
                  "bh": mode != "catalogue" or hybrid}
        for name, key, ptype in (("star", "stars", 4), ("gas", "gas", 0), ("bh", "bh", 5)):
            dataset_id = getattr(request, f"{name}_dataset_id")
            if not dataset_id:
                continue
            if not wanted[key]:
                warnings.append(f"The {key} table is not read: the catalogue's own {key} "
                                "columns are used with this definition.")
                continue
            entry = _require_dataset(session, dataset_id)
            _require_catalogue(entry)
            _require_whole(entry, key)
            first, got_type = gs.split_ref(entry.get("path") or "")
            if got_type != ptype:
                raise ValueError(f"{name}_dataset_id must be the snapshot's type {ptype} table "
                                 f"({gs.TYPE_NAMES[ptype]}).")
            _check_numeric(entry, pos)
            if reference is not None:
                _same_snapshot(reference, entry, "The particle tables")
            reference = reference or entry
            particle[key] = entry
        # The catalogue belongs to this snapshot: same output, same units.
        if mode == "members":
            # First of all: a catalogue whose offsets cannot index this snapshot
            # (legacy, lightcone, another output) is refused for that reason.
            sc.check_subfind_pair(gs.open_snapshot(cat_file),
                                  gs.open_snapshot(gs.split_ref(reference["path"])[0]), kind)
        part_time = _time_of(reference)
        if mode != "members" and (
                abs(_time_of(cat) - part_time) > TIME_TOLERANCE * max(1.0, abs(part_time))):
            raise ValueError(f"The snapshot is at time {part_time:.6g}, the catalogue at "
                             f"{_time_of(cat):.6g}: not the same output.")
        for field in pos:
            mine, theirs = _length_unit(reference, field), _length_unit(cat, field)
            if mine and theirs and (mine[1] != theirs[1]
                                    or abs(mine[0] - theirs[0]) > 1e-6 * abs(mine[0])):
                raise ValueError("The catalogue's positions are in other units than the "
                                 f"particles' ({field}: {theirs[0]:.6g} {theirs[1]} against "
                                 f"{mine[0]:.6g} {mine[1]} per unit): open the catalogue that "
                                 "belongs to this snapshot.")
        periods = _periods(reference, request, pos)
        own = _length_unit(reference, pos[0])
        if own is None or own[1] != "kpc":
            raise ValueError("Physical kpc need the reader to declare the position columns in "
                             "kpc (a Gadget snapshot does).")
        lfactor = own[0]
        # Refuse what the passes would refuse, before any of them runs.
        if mode == "aperture" and request.aperture_unit == "half_mass_radius" \
                and len(sel) > op.HALF_MAX_OBJECTS:
            raise ValueError(f"A half-mass aperture keeps a radial histogram per object: "
                             f"{len(sel)} objects is over the {op.HALF_MAX_OBJECTS} limit. Use "
                             "centrals_only or most_massive, or a fixed aperture in kpc.")
        widest = max([request.aperture if (mode == "aperture"
                                           and request.aperture_unit == "kpc") else 0.0,
                      request.half_mass_search_kpc if (
                          mode == "aperture" and request.aperture_unit == "half_mass_radius")
                      else 0.0,
                      request.centre_search_kpc or 0.0])
        if periods[0] and 3.0 * widest / lfactor > periods[0]:
            raise ValueError(f"The largest aperture or search radius ({widest:g} kpc) is over a "
                             f"third of the box ({periods[0] * lfactor:g} kpc physical): "
                             "distances are minimum-image and the cell grid needs three cells "
                             "across. Use a smaller one.")
        # Masses and rates.
        star_field = request.star_mass_field or "mass"
        bh_field = request.bh_mass_field
        star_factor = gas_factor = bh_factor = 1.0
        star_why = ""
        if particle["stars"] is not None:
            _check_numeric(particle["stars"], [star_field])
            star_factor = _declared(particle["stars"], star_field, "Msun", "The stellar mass")
            star_why = ("the stars' current mass" if star_field == "mass"
                        else f"the stars' {star_field} column")
        gas_names = _field_names(particle["gas"]) if particle["gas"] is not None else set()
        gas_cols = [c for c in ("mass", "sfr") if c in gas_names]
        if particle["gas"] is not None:
            _check_numeric(particle["gas"], gas_cols)
            if "mass" in gas_cols:
                gas_factor = _declared(particle["gas"], "mass", "Msun", "The gas mass")
            sfr_factor = _declared(particle["gas"], "sfr", "Msun/yr", "The rate") \
                if "sfr" in gas_cols else 1.0
            if "sfr" not in gas_cols:
                warnings.append("The gas table has no 'sfr' column: no star formation rate.")
        bh_names = _field_names(particle["bh"]) if particle["bh"] is not None else set()
        if particle["bh"] is not None:
            if bh_field is None:
                bh_field = "bh_mass" if "bh_mass" in bh_names else "mass"
            _check_numeric(particle["bh"], [bh_field])
            bh_factor = _declared(particle["bh"], bh_field, "Msun", "The black-hole mass")
            bh_why = ("the black holes' subgrid mass (the BHMA block)" if bh_field == "bh_mass"
                      else f"the black holes' {bh_field} column"
                      + (" (their dynamical mass: no subgrid bh_mass is stored)"
                         if bh_field == "mass" else ""))
            if rule == "lowest_potential" and "potential" not in bh_names:
                raise ValueError("The rule 'lowest_potential' needs a 'potential' column in the "
                                 "black-hole table (the snapshot has no POT block).")

        if mode == "members":
            part_snap = gs.open_snapshot(gs.split_ref(reference["path"])[0])
            offsets, lengths = sc.subfind_run_table(gs.open_snapshot(cat_file), part_snap, kind)
            provenance["order_check"] = _check_order(
                kind, particle["stars"], cat, offsets, lengths, comp, warnings)
            starts, lens = offsets[sel], lengths[sel]
            definitions["membership_detail"] = (
                f"the particles of the object's own runs of rows ({kind}OffsetType, "
                f"{kind}LenType) of the snapshot sorted by group")
        # What each pass reads, to share the task's progress by the rows.
        order = [("stars", particle["stars"]), ("gas", particle["gas"]), ("bh", particle["bh"])]
        order = [(k, e) for k, e in order if e is not None]
        star_rows = _component(particle["stars"]).num_rows if particle["stars"] is not None else 0
        search = None
        stages = []
        if request.centre != "catalogue":
            if particle["stars"] is None:
                raise ValueError(f"The centre {request.centre!r} is found from the stars: give "
                                 "star_dataset_id.")
            if request.centre == "potential_minimum" and "potential" not in _field_names(
                    particle["stars"]):
                raise ValueError("The potential minimum needs a 'potential' column in the star "
                                 "table (the snapshot has no POT block): use the stellar "
                                 "centre.")
            search = _search_radii(request, out.get("catalogue_mass_msun"),
                                   reference.get("snapshot") or {}, lfactor)
            if len(search) == 1:
                search = np.full(len(centres), float(search[0]))
            spheres = 1 if request.centre == "potential_minimum" else math.ceil(math.log2(max(
                float(search.max()) / (op.CENTRE_END_KPC / lfactor), 1.0))) + 1
            stages.append(("centre", star_rows * spheres))
        if mode == "aperture" and request.aperture_unit == "half_mass_radius":
            stages.append(("half", star_rows))
        stages += [(k, _component(e).num_rows) for k, e in order]
        share = dict(zip((k for k, _ in stages), _stage_bounds([w for _, w in stages])))
        if search is not None:
            where = "from the catalogue's centre within " + (
                f"{request.centre_search_kpc:g} kpc" if request.centre_search_kpc
                else "the object's R_200c estimated from its catalogue mass")
            if request.centre == "potential_minimum":
                found = op.potential_minimum_centres(
                    _selection_chunks(particle["stars"], [], pos + ["potential"]), centres,
                    search, periods, pos_fields=pos, potential_field="potential", stop=stop,
                    progress=_stages(progress, *share["centre"]))
                definitions["centre"] = (f"the potential minimum: the star with the lowest "
                                         f"'potential' value {where}; the catalogue's centre "
                                         "where there is no star")
                definitions["centre_found"] = int(found["found"].sum())
            else:
                found = op.refine_centres(
                    _selection_chunks(particle["stars"], [], pos + [star_field]), centres,
                    search, periods, pos_fields=pos, mass_field=star_field,
                    end_radius=op.CENTRE_END_KPC / lfactor, stop=stop,
                    progress=_stages(progress, *share["centre"]))
                timing["centre_passes"] = found["passes"]
                definitions["centre"] = (
                    f"the stellar centre: shrinking spheres (Power et al. 2003) on the "
                    f"{star_field} of the stars, each half the last, {where} down to "
                    f"{op.CENTRE_END_KPC:g} kpc; a sphere with fewer than "
                    f"{op.CENTRE_MIN_PARTICLES} stars ends the search. A disturbed cluster can "
                    "draw it onto a massive substructure: prefer the potential minimum when "
                    "the snapshot has it")
            moved = found["centres"] - centres
            for ax in range(3):
                moved[:, ax] = _min_image(moved[:, ax], periods[ax])
            centres = centres + moved
            out["x"], out["y"], out["z"] = centres[:, 0], centres[:, 1], centres[:, 2]
            out["centre_shift_kpc"] = np.sqrt((moved ** 2).sum(axis=1)) * lfactor
        else:
            definitions["centre"] = "the catalogue's own centre"
        if mode == "aperture":
            radius, half_note = _aperture_radii(request, particle, centres, lfactor, periods,
                                                pos, star_field, stop, out, timing,
                                                _stages(progress, *share["half"])
                                                if "half" in share else None)
        n = len(sel)
        t0 = time.monotonic()
        grid = None
        if mode == "aperture":
            grid = op.ObjectGrid(centres, radius, periods)

        def run_pass(key, entry, weights, acc, within=None, **kw):
            chunks = _selection_chunks(entry, [], pos + list(dict.fromkeys(
                list(weights) + list(kw.get("payload", ())) + ([kw["rank_field"]]
                                                               if kw.get("rank_field") else []))))
            lo, hi = share[key]
            common = dict(weights=weights, stop=stop, progress=_stages(progress, lo, hi), **kw)
            if within is not None or mode == "aperture":
                op.aperture_pass(chunks, within or grid, acc, pos_fields=pos, **common)
            else:
                t = {"stars": 4, "gas": 0, "bh": 5}[key]
                op.members_pass(chunks, starts[:, t], lens[:, t], acc, centres=centres,
                                pos_fields=pos, periods=periods, **common)
            return acc

        if particle["stars"] is not None and mode == "catalogue":
            _central_stars(request, cat_file, comp, sel, centres, out, particle["stars"],
                           star_field, star_factor, pos, periods, lfactor, definitions,
                           warnings, stop, _stages(progress, *share["stars"]))
        elif particle["stars"] is not None:
            acc = op.Accumulators(n, 1, 0)
            run_pass("stars", particle["stars"], [star_field], acc)
            out["stellar_mass_msun"] = acc.sums[:, 0] * star_factor
            out["n_star"] = acc.counts
            definitions["stellar_mass_msun"] = (
                f"the sum of {star_why} of the star particles of the object, in Msun (physical, "
                "h removed)")
        if particle["gas"] is not None:
            weights = gas_cols
            acc = op.Accumulators(n, len(weights), 0)
            run_pass("gas", particle["gas"], weights, acc)
            out["n_gas"] = acc.counts
            if "mass" in weights:
                out["gas_mass_msun"] = acc.sums[:, weights.index("mass")] * gas_factor
                definitions["gas_mass_msun"] = ("the sum of the mass of the gas particles of "
                                                "the object, in Msun")
            if "sfr" in weights:
                out["sfr_msun_yr"] = acc.sums[:, weights.index("sfr")] * sfr_factor
                definitions["sfr_msun_yr"] = ("the sum of the gas 'sfr' column of the object's "
                                              "gas particles (instantaneous), in Msun/yr")
        if particle["bh"] is not None and request.bh_association == "bh_to_subhalo":
            sel, out = _black_holes_to_subhalos(
                request, particle["bh"], bh_field, bh_names, bh_factor, comp, sel, centres, out,
                pos, periods, lfactor, stop, _stages(progress, *share["bh"]))
            definitions["black_hole"] = (
                f"each black hole of the snapshot is taken to the nearest of the "
                f"{len(centres)} objects (periodic minimum image) and kept when closer than "
                f"{request.bh_search_half_mass_factor:g} x that object's catalogue half-mass "
                f"radius (RHMS); mass: {bh_why}, in Msun. One row per black hole kept: an object "
                "with several appears several times, one with none not at all")
        elif particle["bh"] is not None:
            payload = [bh_field] + (["id"] if "id" in bh_names else [])
            rank_field, sign = {"most_massive": (bh_field, 1.0),
                                "lowest_potential": ("potential", -1.0)}.get(rule, ("", 1.0))
            acc = op.Accumulators(n, 1, len(payload))
            bh_grid = None
            if hybrid:
                # Within a multiple of each object's own catalogue half-mass
                # radius (table units), not the one aperture of the others.
                if "half_mass_radius" not in comp.names:
                    raise ValueError("bh_search_half_mass_factor needs the catalogue's "
                                     "half-mass radius (RHMS); this catalogue has none.")
                bh_radius = (request.bh_search_half_mass_factor
                             * _column(comp, "half_mass_radius")[sel])
                bh_grid = op.ObjectGrid(centres, bh_radius, periods)
            run_pass("bh", particle["bh"], [bh_field], acc, within=bh_grid, payload=payload,
                     rank_field=rank_field, rank_sign=sign)
            total = acc.sums[:, 0] * bh_factor
            out["n_bh"] = acc.counts
            out["bh_total_mass_msun"] = total
            if rule == "sum":
                out["bh_mass_msun"] = total
            else:
                best = acc.near_payload if rule == "closest" else acc.best_payload
                d2 = acc.near_d2 if rule == "closest" else acc.best_d2
                out["bh_mass_msun"] = np.where(acc.counts > 0, best[:, 0] * bh_factor, np.nan)
                if "id" in bh_names:
                    out["bh_id"] = np.where(acc.counts > 0, best[:, 1], np.nan)
                    if np.nanmax(np.where(np.isfinite(out["bh_id"]), out["bh_id"], 0.0)) > 2 ** 53:
                        warnings.append("A black-hole id is over 2^53: ids are summed as "
                                        "doubles, so bh_id may be off in its last digits.")
                out["bh_distance_kpc"] = np.where(acc.counts > 0, np.sqrt(d2) * lfactor, np.nan)
                out["bh_distance_table"] = np.where(acc.counts > 0, np.sqrt(d2), np.nan)
            definitions["black_hole"] = (
                f"{_BH_WHY[rule]}; mass: {bh_why}, in Msun; bh_total_mass_msun is the sum of "
                "every black hole counted")
            if hybrid:
                definitions["black_hole"] += (
                    f"; searched within {request.bh_search_half_mass_factor:g} x the "
                    "object's catalogue half-mass radius (RHMS), the distance taken to the "
                    "object's centre with the periodic minimum image")
            if rule == "sum":
                out.pop("bh_total_mass_msun")
        timing["passes_s"] = round(time.monotonic() - t0, 3)
        if mode == "aperture":
            definitions["aperture"] = half_note
            definitions["aperture_detail"] = (
                "particles with a minimum-image distance from the centre of at most the radius")

    # Minimums, then the response.
    keep = np.ones(len(sel), dtype=bool)
    if request.min_stellar_mass_msun > 0 or request.min_star_particles > 0:
        if "stellar_mass_msun" not in out:
            raise ValueError("A minimum stellar mass or star count needs the stellar mass: give "
                             "a stars table (or a catalogue with the stellar mass).")
        if request.min_stellar_mass_msun > 0:
            keep &= np.nan_to_num(out["stellar_mass_msun"], nan=-1.0) >= request.min_stellar_mass_msun
        if request.min_star_particles > 0:
            if "n_star" not in out:
                raise ValueError("A minimum star count needs the star counts.")
            keep &= out["n_star"] >= request.min_star_particles
    definitions["minimums"] = {
        "stellar_mass_msun": request.min_stellar_mass_msun, "star_particles":
        request.min_star_particles, "objects_before": int(len(keep)),
        "objects_after": int(keep.sum())}
    table = {k: v[keep] for k, v in out.items()}
    snapshot = ((reference or cat).get("snapshot") or {})
    cosmology = {k: snapshot[k] for k in ("redshift", "scale_factor", "hubble_param", "omega0",
                                          "omega_lambda", "box_size", "time") if k in snapshot}
    provenance["dataset"] = {k: e.get("path", "") for k, e in
                             (("catalogue", cat), ("stars", particle["stars"]),
                              ("gas", particle["gas"]), ("bh", particle["bh"])) if e is not None}
    provenance["units"] = ("masses in Msun, rates in Msun/yr, lengths in physical kpc: the "
                           "reader's declared factors (code mass x 1e10/h, length x a/h)")
    timing["total_s"] = round(time.monotonic() - started, 3)
    response = ObjectPropertiesResponse(
        valid=True, error="", rows=int(keep.sum()), table=_jsonable(table),
        units={k: op.TABLE_COLUMNS[k][0] for k in table if k in op.TABLE_COLUMNS},
        descriptions={k: op.TABLE_COLUMNS[k][1] for k in table if k in op.TABLE_COLUMNS},
        catalogue={"kind": kind, "objects": int(n_all), "selected": int(len(sel)),
                   "listed": int(keep.sum())},
        definitions=definitions, cosmology=cosmology, provenance=provenance,
        warnings=warnings, timing_s=timing)
    if request.export_formats:
        response.exports = _export(cat, request, table, response, stop)
    return response


def _min_image(delta: np.ndarray, period) -> np.ndarray:
    return delta - period * np.round(delta / period) if period else delta


#: G in kpc (km/s)^2 / Msun, and H0 / h in km/s/kpc.
_G_KPC = 4.30091e-6
_H0_KPC = 0.1


def _search_radii(request, mass_msun, snapshot: dict, lfactor: float) -> np.ndarray:
    """The first sphere of each object's stellar centre, in table units:
    ``centre_search_kpc`` for all, or R_200c from the catalogue mass,
    (3 M / (4 pi 200 rho_c(z)))^(1/3) with the snapshot's own cosmology."""
    if request.centre_search_kpc:
        return np.full(1, request.centre_search_kpc / lfactor) if mass_msun is None else \
            np.full(len(mass_msun), request.centre_search_kpc / lfactor)
    if mass_msun is None:
        raise ValueError("The catalogue has no object mass to size the first sphere of the "
                         "stellar centre: give centre_search_kpc.")
    omega0, omega_l = float(snapshot.get("omega0") or 0.0), float(snapshot.get("omega_lambda")
                                                                  or 0.0)
    h, a = float(snapshot.get("hubble_param") or 0.0), float(snapshot.get("scale_factor") or 1.0)
    if not (omega0 > 0 and h > 0 and a > 0):
        raise ValueError("The snapshot states no cosmology to estimate R_200c from the mass: "
                         "give centre_search_kpc.")
    e2 = omega0 / a ** 3 + (1.0 - omega0 - omega_l) / a ** 2 + omega_l
    rho_c = 3.0 * (_H0_KPC * h) ** 2 * e2 / (8.0 * math.pi * _G_KPC)       # Msun / kpc^3
    mass = np.where(np.isfinite(mass_msun) & (mass_msun > 0), mass_msun, 0.0)
    return (3.0 * mass / (4.0 * math.pi * 200.0 * rho_c)) ** (1.0 / 3.0) / lfactor


def _aperture_radii(request, particle, centres, lfactor, periods, pos, star_field, stop, out,
                    timing, progress=None):
    """The aperture radius of each object in table units and its definition:
    fixed in physical kpc, or ``aperture`` x the stellar half-mass radius of
    the stars within ``half_mass_search_kpc`` (one pass over the stars)."""
    n = len(centres)
    if request.aperture_unit == "table":
        out["aperture_kpc"] = np.full(n, float(request.aperture) * lfactor)
        return np.full(n, float(request.aperture)), (
            f"a fixed radius of {request.aperture:g} table length units about the centre "
            "(comoving kpc/h for a cosmological Gadget snapshot)")
    if request.aperture_unit == "kpc":
        radius = np.full(n, request.aperture / lfactor)
        out["aperture_kpc"] = np.full(n, float(request.aperture))
        return radius, (f"a fixed physical radius of {request.aperture:g} kpc about the "
                        "centre")
    if n > op.HALF_MAX_OBJECTS:
        raise ValueError(f"A half-mass aperture keeps a radial histogram per object: {n} objects "
                         f"is over the {op.HALF_MAX_OBJECTS} limit. Use centrals_only or "
                         "most_massive, or a fixed aperture in kpc.")
    search = request.half_mass_search_kpc / lfactor
    t0 = time.monotonic()
    grid = op.ObjectGrid(centres, np.full(n, search), periods)
    acc = op.Accumulators(n, 1, 0, op.HALF_BINS)
    chunks = _selection_chunks(particle["stars"], [], pos + [star_field])
    op.aperture_pass(chunks, grid, acc, pos_fields=pos, weights=[star_field],
                     hist_range=(search * op.HALF_INNER, search), stop=stop,
                     progress=progress)
    half = op.stellar_half_mass_radius(acc.hist, search)
    timing["half_mass_s"] = round(time.monotonic() - t0, 3)
    radius = np.where(np.isfinite(half), half * request.aperture, 0.0)
    out["half_mass_radius_kpc"] = half * lfactor
    out["aperture_kpc"] = radius * lfactor
    out["aperture_kpc"][radius == 0] = np.nan
    return radius, (
        f"{request.aperture:g} x the object's stellar half-mass radius: the radius that holds "
        f"half the star mass of the stars within {request.half_mass_search_kpc:g} kpc physical "
        f"of the centre ({op.HALF_BINS} log-spaced radial bins, interpolated; an object with no "
        "star there has no aperture and counts nothing)")


#: Black holes held in memory by the association of each black hole to its subhalo.
BH_ASSOCIATION_MAX = 50_000_000


def _black_holes_to_subhalos(request, bh_entry, bh_field, bh_names, bh_factor, comp, sel,
                             centres, out, pos, periods, lfactor, stop, progress):
    """Each black hole of the snapshot to its nearest object (issue #707: the
    group's quick look seen from the black holes): kept when closer than
    ``bh_search_half_mass_factor`` x that object's catalogue half-mass radius.
    Returns ``(sel, out)`` with one row per kept black hole: the object's
    columns repeated, the black hole's mass, id and distance added."""
    if "half_mass_radius" not in comp.names:
        raise ValueError("bh_search_half_mass_factor needs the catalogue's half-mass radius "
                         "(RHMS); this catalogue has none.")
    radius = request.bh_search_half_mass_factor * _column(comp, "half_mass_radius")[sel]
    fields = pos + [bh_field] + (["id"] if "id" in bh_names else [])
    held: dict[str, list] = {f: [] for f in fields}
    rows = 0
    for columns, done in _selection_chunks(bh_entry, [], fields)():
        if stop is not None and stop.is_set():
            raise pp.ProfileCancelled("Cancelled by client.")
        rows += len(columns[fields[0]])
        if rows > BH_ASSOCIATION_MAX:
            raise ValueError(f"More than {BH_ASSOCIATION_MAX:,} black holes: take the "
                             "subhalos' black holes instead (bh_association 'subhalo_to_bh').")
        for f in fields:
            held[f].append(columns[f])
        if progress is not None:
            progress(done)
    cat = {f: (np.concatenate(v) if v else np.empty(0)) for f, v in held.items()}
    points = np.stack([cat[f] for f in pos], axis=1) if rows else np.empty((0, 3))
    owner, dist = op.nearest_object(points, centres, radius, periods)
    kept = np.flatnonzero(owner >= 0)
    at = owner[kept]
    n = len(sel)
    new = {k: (v[at] if len(v) == n else v) for k, v in out.items()}
    new["x"], new["y"], new["z"] = centres[at, 0], centres[at, 1], centres[at, 2]
    new["n_bh"] = np.ones(len(kept), dtype=np.int64)
    new["bh_mass_msun"] = cat[bh_field][kept] * bh_factor
    if "id" in bh_names:
        new["bh_id"] = cat["id"][kept]
    new["bh_distance_kpc"] = dist[kept] * lfactor
    new["bh_distance_table"] = dist[kept]
    return sel[at], new


def _central_stars(request, cat_file, comp, sel, centres, out, star_entry, star_field,
                   star_factor, pos, periods, lfactor, definitions, warnings, stop, progress):
    """The stellar mass of the central subhalos from the snapshot (issue #707):
    the stars of the subhalo's own SubFind ID list (``PID`` rows ``SOFF`` ..
    ``SOFF + SLEN``) within ``central_star_aperture`` of its centre. The
    catalogue's own value (already in ``out``) stays for every other object."""
    if "central" not in out:
        raise ValueError("The central subhalos cannot be told from the satellites: the "
                         "catalogue has neither a rank in the group nor a group number.")
    ids = gs.open_snapshot(cat_file).component(2)
    if "pid" not in ids.names or not {"subhalo_offset", "subhalo_length"} <= set(comp.names):
        raise ValueError("The stars of a subhalo are known from SubFind's ID list (PID, SOFF, "
                         "SLEN); this catalogue has none.")
    _check_numeric(star_entry, ["id"])
    cen = np.flatnonzero(out["central"] == 1)
    unit_to_table = 1.0 if request.central_star_aperture_unit == "table" else 1.0 / lfactor
    radius = float(request.central_star_aperture) * unit_to_table
    soff = np.asarray(comp.column("subhalo_offset"), dtype=np.int64)[sel][cen]
    slen = np.asarray(comp.column("subhalo_length"), dtype=np.int64)[sel][cen]
    if not cen.size:
        return
    if int(slen.max()) and int((soff + slen).max()) > ids.num_rows:
        raise ValueError("A subhalo's ID list lies outside the catalogue's ID block: the "
                         "catalogue's files are not all open.")

    def id_lists(i):
        for a in range(int(soff[i]), int(soff[i] + slen[i]), op.ID_LIST_CHUNK):
            b = min(a + op.ID_LIST_CHUNK, int(soff[i] + slen[i]))
            yield np.asarray(ids.take("pid", np.arange(a, b)))

    grid = op.ObjectGrid(centres[cen], np.full(len(cen), radius), periods)
    acc = op.Accumulators(len(cen), 1, 0)
    op.id_aperture_pass(
        _selection_chunks(star_entry, [], pos + ["id", star_field], exact=("id",)), grid,
        id_lists, acc,
        pos_fields=pos, id_field="id", weight_field=star_field, periods=periods, stop=stop,
        progress=progress)
    mass = out["stellar_mass_msun"] if "stellar_mass_msun" in out else np.full(len(sel), np.nan)
    from_ids = np.zeros(len(sel), dtype=np.int64)
    mass = np.array(mass, dtype=np.float64)
    mass[cen] = acc.sums[:, 0] * star_factor
    from_ids[cen] = 1
    out["stellar_mass_msun"], out["star_mass_from_ids"] = mass, from_ids
    out["aperture_kpc"] = np.where(from_ids == 1, radius * lfactor, np.nan)
    definitions["stellar_mass_msun"] = (
        "central subhalos: the sum of the star particles' current mass over the stars of the "
        f"subhalo's own SubFind ID list within {request.central_star_aperture:g} "
        f"{'table length units (comoving kpc/h)' if unit_to_table == 1.0 else 'physical kpc'} "
        "of its centre, in Msun (h removed); satellites and every other object: "
        f"{definitions.get('stellar_mass_msun', 'the catalogue stellar mass')}")
    definitions["central_stars"] = {"aperture": float(request.central_star_aperture),
                                    "unit": request.central_star_aperture_unit,
                                    "centrals": int(cen.size)}


def _jsonable(table: dict) -> dict:
    out = {}
    for name, values in table.items():
        values = np.asarray(values)
        if name in op._INTEGER:
            out[name] = [int(v) for v in values]
        elif name == "bh_id":      # ids are integers (held as doubles while summing)
            out[name] = [int(v) if np.isfinite(v) else None for v in values]
        else:
            out[name] = pp._finite_list(values)
    return out


def _export(cat, request, table, response, stop=None) -> list[dict]:
    """Write the table into the Workspace Exports in each requested format,
    with every definition and the cosmology. A file already made is removed
    when a later one fails or the task is cancelled."""
    from ..dependencies import make_workspace_path  # noqa: PLC0415
    given = request.export_basename.strip()
    stem = Path(given).stem if given else (
        Path(str(cat.get("path", "catalogue")).split(gs.REF_SEP)[0]).stem + "_objects")
    cosmo = response.cosmology
    cards = [("SNAPPATH", str(cat.get("path", ""))),
             ("CREATOR", "VisIVO Visual Analytics object properties"),
             ("KIND", response.catalogue["kind"], "objects of the catalogue"),
             ("MEMBERS", request.membership, "definition of the objects' particles"),
             ("NOBJ", int(response.rows), "objects in the table")]
    for key, name, comment in (("REDSHIFT", "redshift", "snapshot redshift"),
                               ("SCALEF", "scale_factor", "a of the snapshot"),
                               ("HUBBLE", "hubble_param", "h"),
                               ("OMEGA0", "omega0", "Omega_0 of the header"),
                               ("OMEGAL", "omega_lambda", "Omega_Lambda of the header")):
        if isinstance(cosmo.get(name), (int, float)):
            cards.append((key, float(cosmo[name]), comment))
    notes = [f"{k}: {v}" for k, v in response.definitions.items() if isinstance(v, str)]
    notes.append(response.provenance["units"])
    notes.append(f"centre: {response.provenance['centre']}")
    comments = [f"{c[0]}: {c[1]}" for c in cards] + notes
    written: list = []
    result = []
    try:
        for fmt in dict.fromkeys(request.export_formats):
            if stop is not None and stop.is_set():
                raise pp.ProfileCancelled("The export was cancelled.")
            path = make_workspace_path(f"{stem}.{fmt}", reserve=True)
            written.append(path)
            full = {k: np.asarray([np.nan if v is None else v for v in vals])
                    for k, vals in response.table.items()}
            if fmt == "fits":
                op.write_table_fits(path, full, cards=cards, notes=notes)
            else:
                op.write_table_csv(path, full, comments=comments)
            result.append({"format": fmt, "workspace_filename": path.name,
                           "size": path.stat().st_size})
    except BaseException:
        for path in written:
            path.unlink(missing_ok=True)
        raise
    return result


def _discard(result) -> None:
    """Remove the exports of a run whose task was cancelled as it finished."""
    from ..dependencies import get_exports_dir  # noqa: PLC0415
    for item in getattr(result, "exports", []) or []:
        with suppress(OSError):
            (get_exports_dir() / item["workspace_filename"]).unlink()


def _run_box_population(session, request: BoxPopulationRequest, progress=None, stop=None
                        ) -> BoxPopulationResponse:
    """The box's volume and the accretion rate of every black hole of its
    snapshot, for the stellar mass function and the black-hole luminosity
    function (issue #602). The binning, the luminosity and the errors are the
    client's: the rates are returned unbinned so that the efficiency and the
    bins can change without reading the snapshot again."""
    started = time.monotonic()
    entry = _require_dataset(session, request.dataset_id)
    _require_catalogue(entry)
    snapshot = entry.get("snapshot") or {}
    if not snapshot.get("box_size"):
        raise ValueError("This table is not a Gadget snapshot particle type: it states no box "
                         "size.")
    volume = op.box_volume(snapshot)
    warnings = list(volume["notes"])
    holes: dict = {}
    provenance = {"dataset": entry.get("path", ""),
                  "volume": "box_size in the snapshot's length unit, comoving, cubed"}
    if request.bh_dataset_id:
        bh = _require_dataset(session, request.bh_dataset_id)
        _require_catalogue(bh)
        _require_whole(bh, "black-hole")
        _same_snapshot(entry, bh, "The tables")
        _first, ptype = gs.split_ref(bh.get("path") or "")
        if ptype != 5:
            raise ValueError("bh_dataset_id must be the snapshot's type 5 table "
                             f"({gs.TYPE_NAMES[5]}).")
        field = request.mdot_field
        if field not in _field_names(bh):
            raise ValueError(f"The black holes have no {field!r} column (the snapshot has no "
                             "BHMD block): there is no accretion rate to turn into a "
                             "luminosity.")
        _check_numeric(bh, [field])
        factor = _declared(bh, field, "Msun/yr", "The accretion rate")
        n_total, n_bad = 0, 0
        parts: list[np.ndarray] = []
        kept = 0
        for columns in pp._Passes(_selection_chunks(bh, [], [field]), stop, progress).run():
            values = np.asarray(columns[field], dtype=np.float64) * factor
            n_total += len(values)
            finite = np.isfinite(values)
            n_bad += int((~finite).sum())
            active = values[finite & (values > 0.0)]
            kept += len(active)
            if kept > request.max_rates:
                raise ValueError(f"More than {request.max_rates:,} black holes accrete: the "
                                 "list of rates would be too large to send.")
            parts.append(active)
        rates = np.concatenate(parts) if parts else np.empty(0)
        holes = {"n_total": int(n_total), "n_accreting": int(len(rates)),
                 "n_not_accreting": int(n_total - len(rates) - n_bad),
                 "n_not_finite": int(n_bad), "mdot_field": field,
                 "rates_msun_yr": pp._finite_list(rates),
                 "definition": (f"the black holes' {field} column (the BHMD block): the "
                                "snapshot's accretion rate, in code mass per code time, taken to "
                                "Msun/yr by the reader's declared factor "
                                f"({factor:.6g} Msun/yr per code unit, h removed). Black holes "
                                "with a rate of zero, negative or not finite are not counted.")}
        if n_total and not len(rates):
            warnings.append("No black hole of the snapshot accretes: the luminosity function is "
                            "empty.")
        provenance["black_holes"] = bh.get("path", "")
    return BoxPopulationResponse(
        valid=True, error="", volume=volume, black_holes=holes, provenance=provenance,
        warnings=warnings, timing_s={"total_s": round(time.monotonic() - started, 3)})


@router.post("/v1/catalogue/box_population", response_model=BoxPopulationResponse,
             tags=["catalogue"])
async def catalogue_box_population(
    request: BoxPopulationRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> BoxPopulationResponse:
    """Volume of a snapshot's box, zoom-in evidence and the black holes'
    accretion rates, answered when done; /v1/tasks/box_population runs it as
    a task."""
    try:
        return await asyncio.to_thread(_run_box_population, session, request)
    except HTTPException:
        raise
    except Exception as exc:   # noqa: BLE001 - reported in the response
        return BoxPopulationResponse(valid=False, error=str(exc))


@router.post("/v1/tasks/box_population", response_model=TaskCreateResponse, tags=["tasks"])
async def create_box_population_task(
    request: BoxPopulationRequest,
    token: str = _auth,
    session: Session = Depends(get_session),
) -> TaskCreateResponse:
    """/v1/catalogue/box_population as a task (progress over the black-hole
    table, cancellation between two chunks); a refused request still creates
    the task and its result says why (``valid: false``)."""
    _require_catalogue(_require_dataset(session, request.dataset_id))
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    return _task(session, token, "box_population",
                 lambda progress, stop: _run_box_population(session, request,
                                                            _monotonic(progress), stop),
                 lambda error: BoxPopulationResponse(valid=False, error=error))


@router.post("/v1/catalogue/object_properties", response_model=ObjectPropertiesResponse,
             tags=["catalogue"])
async def catalogue_object_properties(
    request: ObjectPropertiesRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> ObjectPropertiesResponse:
    """Per-object stellar, gas and black-hole mass and SFR of a SubFind/FoF
    catalogue, answered when done; /v1/tasks/object_properties runs it as a
    task."""
    try:
        return await asyncio.to_thread(_run, session, request)
    except HTTPException:
        raise
    except Exception as exc:   # noqa: BLE001 - reported in the response
        return ObjectPropertiesResponse(valid=False, error=str(exc))


@router.post("/v1/tasks/object_properties", response_model=TaskCreateResponse, tags=["tasks"])
async def create_object_properties_task(
    request: ObjectPropertiesRequest,
    token: str = _auth,
    session: Session = Depends(get_session),
) -> TaskCreateResponse:
    """/v1/catalogue/object_properties as a task: progress over the passes,
    cancellation between two chunks (exports already written are removed); a
    refused request still creates the task and its result says why
    (``valid: false``)."""
    _require_catalogue(_require_dataset(session, request.catalogue_dataset_id))
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    return _task(session, token, "object_properties",
                 lambda progress, stop: _run(session, request, _monotonic(progress), stop),
                 lambda error: ObjectPropertiesResponse(valid=False, error=error),
                 discard=_discard)
