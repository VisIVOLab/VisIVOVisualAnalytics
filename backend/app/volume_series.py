"""A simulation's volumes as a series of outputs (issue #586).

The point tables of a snapshot series are found by name (app/snapshot_series.py).
A volume is the same idea with one more fact worth sending: a PLUTO run says
when each output was written. The series of a volume is

* a PLUTO variable (``data.0061.dbl::pluto-var=rho``): the outputs
  ``dbl.out`` / ``flt.out`` lists whose file for that variable is there, in
  the order of their number, each with its simulation time (code units);
* any other volume (a VBT field, an HDF5 volume, a FITS cube): the files in
  its folder whose names differ from it only in their number
  (snapshot_series.py), each member the same reference as the open one
  (``snap_007.bin::vbt-field=0`` steps to ``snap_008.bin::vbt-field=0``).
  These carry no time.

Only names and the small ``.out`` file are read: nothing of a volume's
samples. Each member is opened as a volume is opened (``/v1/datasets/open``).
"""
from __future__ import annotations

from pathlib import Path

from . import pluto_source
from .snapshot_series import MAX_MEMBERS, snapshot_series
from .volume_source import field_data_file


def _window(rows: list, index: int) -> tuple[list, int]:
    """At most MAX_MEMBERS rows, the ones nearest ``index``; the new index."""
    if len(rows) <= MAX_MEMBERS:
        return rows, index
    lo = max(0, min(index - MAX_MEMBERS // 2, len(rows) - MAX_MEMBERS))
    return rows[lo:lo + MAX_MEMBERS], index - lo


def _pluto_series(path: str, allowed=None) -> dict | None:
    """The outputs of the PLUTO run ``path`` (a variable reference) is one of;
    None when it is not a variable the run's files describe."""
    try:
        var = pluto_source.resolve(path)
        records = pluto_source.parse_out(var.out_path) if var is not None else []
    except (OSError, ValueError):
        return None
    if var is None or not records:
        return None
    directory = Path(var.out_path).parent
    ext = Path(var.data_path).suffix
    by_index = {r.index: r for r in records}     # a restart wrote an index again: the last
    rows = []
    for number in sorted(by_index):
        record = by_index[number]
        # The output this window shows is there by definition; another counts
        # when the file of this variable is.
        if number == var.record.index:
            member = Path(var.data_path)
        else:
            member = pluto_source.variable_file(record, directory, ext, var.name)
            if not member.is_file() or (allowed is not None and not allowed(str(member))):
                continue
        rows.append((number, pluto_source.pluto_ref(member, var.name), float(record.time)))
    index = next((k for k, row in enumerate(rows) if row[0] == var.record.index), 0)
    rows, index = _window(rows, index)
    return {"kind": "pluto", "paths": [r[1] for r in rows], "numbers": [r[0] for r in rows],
            "times": [r[2] for r in rows], "time_unit": "code",
            "index": index, "count": len(rows)}


def _vtk_series(path: str, allowed=None) -> dict | None:
    """The outputs of the PLUTO run a ``.vtk`` array is one of (issue #553): the
    files of its folder named like it with another number, each with the time
    its ``TIME`` field or the run's ``vtk.out`` gives. None for a VTK file that
    is not PLUTO's (it steps by the number in its name, like any volume)."""
    from . import vtk_source  # noqa: PLC0415
    base, name = vtk_source.split_volume_ref(path)
    try:
        if not vtk_source.is_pluto(vtk_source.open_file(base)):
            return None
        members = vtk_source.run_files(base, allowed)
    except (OSError, ValueError):
        return None
    here = vtk_source.output_number(base)
    rows = [(number, vtk_source.volume_ref(f, name), f) for number, f in members]
    index = next((k for k, row in enumerate(rows) if row[0] == here), 0)
    rows, index = _window(rows, index)
    times = []
    for _, _, f in rows:
        try:
            times.append(vtk_source.output_time(vtk_source.open_file(f)))
        except (OSError, ValueError):
            times.append(None)
    return {"kind": "pluto", "paths": [r[1] for r in rows], "numbers": [r[0] for r in rows],
            "times": times, "time_unit": "code", "index": index, "count": len(rows)}


def volume_series(path: str, allowed=None) -> dict:
    """The series the volume at ``path`` (as ``/v1/datasets/open`` registered it)
    belongs to: ``paths`` (references), ``numbers``, ``times`` (simulation time
    in code units, null where unknown), ``index`` of this one, ``count``.
    ``allowed`` (path -> bool) refuses a member (a link leaving the data roots)."""
    if pluto_source.is_pluto_ref(path):
        found = _pluto_series(path, allowed)
        if found is not None:
            return found
        return {"kind": "pluto", "paths": [path], "numbers": [0], "times": [None],
                "time_unit": "code", "index": 0, "count": 1}
    from . import vtk_source  # noqa: PLC0415
    if vtk_source.is_volume_ref(path):
        found = _vtk_series(path, allowed)
        if found is not None:
            return found
    base = field_data_file(path)
    suffix = str(path)[len(base):]
    series = snapshot_series(base, allowed)
    members = []
    for k, member in enumerate(series["paths"]):
        # The open one is open; another counts when its file is there (a VBT's
        # header beside it is read when it is opened, and refused then if not).
        if k == series["index"] or Path(member).exists():
            members.append(member + suffix)
        else:
            members.append(None)
    keep = [k for k, m in enumerate(members) if m is not None]
    index = keep.index(series["index"]) if series["index"] in keep else 0
    rows = [(series["numbers"][k], members[k]) for k in keep]
    rows, index = _window(rows, index)
    return {"kind": "files", "paths": [r[1] for r in rows], "numbers": [r[0] for r in rows],
            "times": [None] * len(rows), "time_unit": "",
            "index": index, "count": len(rows)}
