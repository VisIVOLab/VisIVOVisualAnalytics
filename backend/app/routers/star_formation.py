"""Star formation of one object within an aperture (issue #597): the
instantaneous rate from the gas ``sfr`` column and the star formation history
from the stars' formation scale factors. The science is in
app/star_formation.py; the selection, the centre (a point, or a row of a
SubFind catalogue), the radius units, the task protocol and the Workspace
Exports are those of the profiles (routers/particle_profiles.py), whose
helpers this module uses."""
from __future__ import annotations

import os

import asyncio
from contextlib import suppress
from pathlib import Path

from fastapi import APIRouter, Depends, HTTPException

from .. import gadget_snapshot
from .. import particle_profiles as pp
from .. import star_formation as sf
from ..auth import verify_token
from ..dependencies import _require_dataset, acquire_task_slot, task_slot_busy_error
from ..schemas import (
    StarFormationRequest, StarFormationResponse, TabularFilter, TabularSphere, TaskCreateResponse,
)
from ..sessions import Session, get_session
from .particle_profiles import (
    _centre, _check_numeric, _field_names, _monotonic, _periods, _radius_scale,
    _require_catalogue, _selection_chunks, _stages, _task,
)

router = APIRouter(tags=["catalogue"])
_auth = Depends(verify_token)

#: A sphere read slightly larger than the aperture, so that the exact
#: comparison made on each row (app/star_formation.py) is the aperture's edge
#: and no row is lost to the rounding of the prefilter.
PREFILTER_PAD = 1e-9


def _declared(entry, name: str, unit: str, what: str) -> float:
    """The factor to ``unit`` of column ``name`` as the reader declares it."""
    physical = ((entry.get("component") or {}).get("physical") or {}).get(name) or {}
    if physical.get("unit") != unit or not physical.get("factor"):
        raise ValueError(f"{what} needs {name!r} declared in {unit} by the reader; this table "
                         f"states {physical.get('unit', 'no unit')!r}.")
    return float(physical["factor"])


def _same_snapshot(first, second, what: str) -> None:
    """Refuse two particle tables that are not of one snapshot: the same
    files (the path before the particle type), not only a header two runs of
    one set-up share."""
    def _files(entry) -> str:
        path = str(entry.get("path") or "")
        return os.path.realpath(path.split("::", 1)[0]) if path else ""
    head = ("time", "hubble_param", "omega0", "omega_lambda", "box_size")
    same_files = _files(first) and _files(first) == _files(second)
    same_head = [(first.get("snapshot") or {}).get(k) for k in head] == \
        [(second.get("snapshot") or {}).get(k) for k in head]
    if not (same_files and same_head):
        raise ValueError(f"{what} come from different snapshots: open both types of the "
                         "same snapshot.")


def _star_mass_field(entry, request) -> tuple[str, str]:
    """The star column the history sums and why: the request's, else the
    initial mass (the mass formed) when the stars have it, else the current."""
    names = _field_names(entry)
    if request.mass_field:
        if request.mass_field not in names:
            raise ValueError(f"Unknown field: {request.mass_field!r}")
        return request.mass_field, "the column the request names"
    if "initial_mass" in names:
        return "initial_mass", ("the stars' initial mass (the mass formed: the loss to winds "
                                "and supernovae is not subtracted)")
    if "mass" in names:
        return "mass", ("the stars' current mass: no initial mass is stored, so the mass lost "
                        "since formation is not added back and the formed mass is "
                        "underestimated")
    raise ValueError("The star table has no initial_mass or mass column.")


def _aperture_filter(request, pos, centre, radius) -> list[TabularFilter]:
    return [TabularFilter(op="inside", name="aperture", sphere=TabularSphere(
        fields=list(pos), center=[float(c) for c in centre],
        radius=float(radius) * (1.0 + PREFILTER_PAD),
        period=request.period))]


def _run_star_formation(session, request: StarFormationRequest,
                        progress=None, stop=None) -> StarFormationResponse:
    if not (request.gas_dataset_id or request.star_dataset_id):
        raise ValueError("Give gas_dataset_id for the instantaneous rate, star_dataset_id for "
                         "the history, or both.")
    if request.centre.mode not in ("point", "target"):
        raise ValueError("The aperture is about a known centre: use a point or a target row.")
    gas = _require_dataset(session, request.gas_dataset_id) if request.gas_dataset_id else None
    stars = _require_dataset(session, request.star_dataset_id) if request.star_dataset_id else None
    pos = list(request.position_fields)
    if len(pos) != 3:
        raise ValueError("Three position fields are needed.")
    for entry in (gas, stars):
        if entry is not None:
            _require_catalogue(entry)
    reference = stars if stars is not None else gas
    if gas is not None:
        if "sfr" not in _field_names(gas):
            raise ValueError("The gas table has no 'sfr' column (the SFR block of the "
                             "snapshot): open the snapshot's gas (type 0).")
        _check_numeric(gas, pos + ["sfr"] + (["mass"] if "mass" in _field_names(gas) else []))
    mass_field = mass_why = ""
    if stars is not None:
        if "age" not in _field_names(stars):
            raise ValueError("The star table has no 'age' column (the formation time of the "
                             "AGE block): open the snapshot's stars (type 4).")
        mass_field, mass_why = _star_mass_field(stars, request)
        _check_numeric(stars, pos + ["age", mass_field])
    snapshot = (reference.get("snapshot") or {})
    clock = None
    if stars is not None:
        if not (snapshot.get("units") or {}).get("comoving"):
            raise ValueError("The history reads the star ages as formation scale factors, "
                             "which only a comoving (cosmological) run stores; this snapshot "
                             "is not one.")
        a_snap = float(snapshot.get("scale_factor") or 0.0)
        clock = sf.CosmicClock(float(snapshot.get("omega0") or 0.0),
                               float(snapshot.get("omega_lambda") or 0.0),
                               float(snapshot.get("hubble_param") or 0.0), a_snap)
    periods = _periods(reference, request, pos)
    scale = _radius_scale(session, reference, request.radius_unit, request.centre, pos,
                          request.radius_reference)
    radius = request.aperture * scale["to_table"]
    if periods[0] and radius >= 0.5 * periods[0]:
        raise ValueError(f"The aperture ({radius:.6g} table units) reaches half the box "
                         f"({0.5 * periods[0]:.6g}): distances are minimum-image, so it would "
                         "miss particles. Use a smaller aperture.")
    if gas is not None and stars is not None:
        _same_snapshot(gas, stars, "The gas and star tables")
    centre =_centre(session, reference, [], request.centre, pos, "", periods, stop, None)
    both = gas is not None and stars is not None
    out_sfr = out_history = None
    units = {}
    provenance = {
        "centre": ("a point given in the table's units" if request.centre.mode == "point"
                   else "the position of the target catalogue row"),
        "frame": ("the table's own coordinates; minimum-image distances"
                  + (f" with period {periods[0]:g}" if periods[0] else ", no periodic wrapping")),
    }
    if gas is not None:
        sfr_factor = _declared(gas, "sfr", "Msun/yr", "The instantaneous rate")
        gas_mass = "mass" if "mass" in _field_names(gas) else ""
        mass_factor = _declared(gas, "mass", "Msun", "The gas mass") if gas_mass else 1.0
        read = pos + ["sfr"] + ([gas_mass] if gas_mass else [])
        out_sfr = sf.instantaneous_sfr(
            _selection_chunks(gas, _aperture_filter(request, pos, centre["centre"], radius), read),
            pos_fields=pos, centre=centre["centre"], periods=periods, radius=radius,
            sfr_field="sfr", mass_field=gas_mass, sfr_factor=sfr_factor,
            mass_factor=mass_factor, stop=stop,
            progress=_stages(progress, 0.0, 0.5 if both else 1.0))
        out_sfr["definition"] = ("the sum of the gas 'sfr' column of the particles inside the "
                                 "aperture, in Msun/yr as the snapshot's SFR block states")
        units["sfr"] = "Msun/yr"
    if stars is not None:
        star_factor = _declared(stars, mass_field, "Msun", "The history")
        out_history = sf.star_formation_history(
            _selection_chunks(stars, _aperture_filter(request, pos, centre["centre"], radius),
                              pos + ["age", mass_field]),
            pos_fields=pos, centre=centre["centre"], periods=periods, radius=radius,
            age_field="age", mass_field=mass_field, mass_factor=star_factor, clock=clock,
            a_snap=a_snap, bin_width_myr=request.bin_width_myr, stop=stop,
            progress=_stages(progress, 0.5 if both else 0.0, 1.0))
        out_history["mass_field"] = mass_field
        out_history["mass_definition"] = mass_why
        units["history"] = {"time": "Myr", "mass": "Msun", "sfr": "Msun/yr"}
        provenance["history"] = (
            "mass formed per bin of lookback time t(a_snap) - t(a_form), a_form the star's "
            f"'age' column (formation scale factor); sfr = mass / bin width; mass: {mass_why}; "
            "binned + invalid_age + invalid_mass = the stars in the aperture; cosmic time "
            "from the Big Bang with the snapshot's own cosmology")
    aperture = {"radius": request.aperture, "unit": scale["label"],
                "radius_table": radius, "note": scale["note"],
                "definition": "particles with a minimum-image distance from the centre of at "
                              "most the radius"}
    own = ((reference.get("component") or {}).get("physical") or {}).get(pos[0]) or {}
    if own.get("unit") == "kpc":
        aperture["radius_kpc"] = radius * float(own["factor"])
    provenance["dataset"] = {k: e.get("path", "") for k, e in
                             (("gas", gas), ("stars", stars)) if e is not None}
    provenance["snapshot"] = {k: snapshot[k] for k in ("redshift", "time", "scale_factor",
                                                        "hubble_param", "box_size", "omega0",
                                                        "omega_lambda") if k in snapshot}
    cosmology = clock.describe() if clock is not None else {}
    response = StarFormationResponse(valid=True, error="", centre=centre, aperture=aperture,
                                     sfr=out_sfr, history=out_history, cosmology=cosmology,
                                     units=units, provenance=provenance)
    if request.export_formats and out_history is not None:
        response.exports = _export_history(stars, request, response, stop)
    return response


def _export_history(entry, request: StarFormationRequest, response: StarFormationResponse,
                    stop=None) -> list[dict]:
    """Write the history into the Workspace Exports in each requested format,
    with the centre, aperture, cosmology and definitions. A file already made
    is removed when a later one fails or when the task is cancelled."""
    from ..dependencies import make_workspace_path  # noqa: PLC0415
    snapshot = response.provenance.get("snapshot") or {}
    given = request.export_basename.strip()
    stem = Path(given).stem if given else (
        Path(str(entry.get("path", "snapshot")).split(gadget_snapshot.REF_SEP)[0]).stem + "_sfh")
    cards = [("SNAPPATH", str(entry.get("path", ""))),
             ("CREATOR", "VisIVO Visual Analytics star formation history"),
             ("CENX", float(response.centre["centre"][0]), "centre, table units"),
             ("CENY", float(response.centre["centre"][1]), "centre, table units"),
             ("CENZ", float(response.centre["centre"][2]), "centre, table units"),
             ("APERTURE", float(response.aperture["radius_table"]), "aperture radius, table units"),
             ("MASSFLD", response.history["mass_field"], "column summed")]
    if "radius_kpc" in response.aperture:
        cards.append(("APERKPC", float(response.aperture["radius_kpc"]),
                      "aperture radius, physical kpc"))
    for key, name, comment in (("REDSHIFT", "redshift", "snapshot redshift"),
                               ("SCALEF", "scale_factor", "a of the snapshot"),
                               ("HUBBLE", "hubble_param", "h"),
                               ("OMEGA0", "omega0", "Omega_0 of the header"),
                               ("OMEGAL", "omega_lambda", "Omega_Lambda of the header")):
        if isinstance(snapshot.get(name), (int, float)):
            cards.append((key, float(snapshot[name]), comment))
    notes = [response.provenance["history"], response.cosmology.get("model", ""),
             f"mass: {response.history['mass_definition']}",
             f"aperture: {response.aperture['definition']}; {response.aperture['note']}",
             f"centre: {response.provenance['centre']}; {response.provenance['frame']}"]
    comments = [f"{c[0]}: {c[1]}" for c in cards] + notes
    written: list = []
    out = []
    try:
        def check_stop() -> None:
            if stop is not None and stop.is_set():
                raise pp.ProfileCancelled("The export was cancelled.")

        for fmt in dict.fromkeys(request.export_formats):
            check_stop()
            path = make_workspace_path(f"{stem}.{fmt}", reserve=True)
            written.append(path)
            if fmt == "fits":
                sf.write_history_fits(path, response.history, cards=cards, notes=notes)
            else:
                sf.write_history_csv(path, response.history, comments=comments)
            check_stop()
            out.append({"format": fmt, "workspace_filename": path.name,
                        "size": path.stat().st_size})
    except BaseException:
        for path in written:
            path.unlink(missing_ok=True)
        raise
    return out


def _discard(result) -> None:
    """Remove the exports of a run whose task was cancelled as it finished."""
    from ..dependencies import get_exports_dir  # noqa: PLC0415
    for item in getattr(result, "exports", []) or []:
        with suppress(OSError):
            (get_exports_dir() / item["workspace_filename"]).unlink()


@router.post("/v1/catalogue/star_formation", response_model=StarFormationResponse,
             tags=["catalogue"])
async def catalogue_star_formation(
    request: StarFormationRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> StarFormationResponse:
    """Instantaneous SFR and star formation history of one object within an
    aperture, answered when done; /v1/tasks/star_formation runs it as a task."""
    try:
        return await asyncio.to_thread(_run_star_formation, session, request)
    except HTTPException:
        raise
    except Exception as exc:   # noqa: BLE001 - reported in the response
        return StarFormationResponse(valid=False, error=str(exc))


@router.post("/v1/tasks/star_formation", response_model=TaskCreateResponse, tags=["tasks"])
async def create_star_formation_task(
    request: StarFormationRequest,
    token: str = _auth,
    session: Session = Depends(get_session),
) -> TaskCreateResponse:
    """/v1/catalogue/star_formation as a task: progress over the passes,
    cancellation between two chunks (exports already written are removed); a
    refused request still creates the task and its result says why
    (``valid: false``)."""
    for dataset_id in (request.gas_dataset_id, request.star_dataset_id):
        if dataset_id:
            _require_catalogue(_require_dataset(session, dataset_id))
    if not await acquire_task_slot(session):
        raise task_slot_busy_error()
    return _task(session, token, "star_formation",
                 lambda progress, stop: _run_star_formation(session, request,
                                                            _monotonic(progress), stop),
                 lambda error: StarFormationResponse(valid=False, error=error),
                 discard=_discard)

