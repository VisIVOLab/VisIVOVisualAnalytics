"""Extract a reduced fixture for the stellar mass - black-hole mass validation
(issue #707) from a Gadget-3 snapshot with its SubFind output (format 2): a
few FoF groups with all their subhalos, the black holes round them, the stars
of the centre of one group with its SubFind ID list, and a sample of the gas.

    python backend/scripts/extract_d10_fixture.py SNAP_FIRST_FILE SUB_FIRST_FILE OUT.npz \\
        --groups G1,G2,G3 --star-group G2 --aperture 36

The fixture holds values of a simulation that is not ours to redistribute: OUT
must be outside the repository (the script refuses a path inside it), and the
file is kept with the data, not committed. ``backend/tests/test_d10_validation_707.py``
reads it from ``VISIVO_D10_REFERENCE`` when present and otherwise runs on its
own synthetic snapshot.

Every array is a real value of the snapshot (nothing is invented), cut to what
the comparison needs, so the fixture is a few hundred kB however large the
snapshot is.
The black holes kept are all that matter to the two definitions of the
simulation group: those within twice a kept subhalo's half-mass radius, the
nearest black hole of each, and those whose nearest subhalo of the whole
catalogue is a kept one; ``bh_real_nearest`` says which subhalo that is (-1 for
the black holes kept for another reason), so that the test compares only what
the full snapshot answers the same. Reads in place, a chunk at a time."""
from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
os.environ.setdefault("VISIVO_TOKEN", "fixture")   # never rewrite the user's token file

from app import gadget_snapshot as gs  # noqa: E402

CHUNK = 8_000_000


def _col(component, name, dtype=np.float64):
    return np.asarray(component.column(name), dtype=dtype)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("snapshot")
    ap.add_argument("subfind")
    ap.add_argument("out")
    ap.add_argument("--groups", required=True, help="comma-separated FoF group numbers kept")
    ap.add_argument("--star-group", type=int, required=True,
                    help="the group whose central's stars are kept")
    ap.add_argument("--aperture", type=float, default=36.0,
                    help="table length units round that centre (default 36 ckpc/h)")
    ap.add_argument("--gas-rows", type=int, default=3000)
    args = ap.parse_args()
    out_path = Path(args.out).resolve()
    repo = Path(__file__).resolve().parents[2]
    if repo in out_path.parents:
        ap.error("OUT is inside the repository: write the fixture next to the data instead "
                 "(it holds values of a simulation that must not be committed)")

    snap = gs.open_snapshot(args.snapshot)
    sub = gs.open_snapshot(args.subfind)
    grp, sh, ids = sub.component(0), sub.component(1), sub.component(2)
    groups = [int(g) for g in args.groups.split(",")]

    nsub = _col(grp, "num_subhalos", np.int64)
    first = _col(grp, "first_subhalo", np.int64)
    sel_sub = np.concatenate([np.arange(first[g], first[g] + nsub[g]) for g in groups])
    spos_all = np.stack([_col(sh, a) for a in "xyz"], axis=1)
    rhms_all = _col(sh, "half_mass_radius")

    # Black holes of the snapshot (a few thousand rows).
    bh = snap.component(5)
    bh_pos = np.stack([_col(bh, a) for a in "xyz"], axis=1)
    bh_ma, bh_mass, bh_id = _col(bh, "bh_mass"), _col(bh, "mass"), _col(bh, "id", np.uint64)

    from scipy.spatial import cKDTree
    keep_bh = np.zeros(len(bh_ma), dtype=bool)
    nearest_sub = cKDTree(spos_all).query(bh_pos)[1]       # of the whole catalogue
    real_nearest = np.where(np.isin(nearest_sub, sel_sub), nearest_sub, -1)
    keep_bh |= real_nearest >= 0
    for s in sel_sub:
        d = np.linalg.norm(bh_pos - spos_all[s], axis=1)
        keep_bh |= d < 2.0 * rhms_all[s]
        keep_bh[int(np.argmin(d))] = True
    decoys = np.random.default_rng(707).choice(len(bh_ma), 12, replace=False)
    keep_bh[decoys] = True
    kb = np.flatnonzero(keep_bh)

    # Stars: within the aperture of the central of the star group.
    star_subhalo = int(first[args.star_group])
    centre = spos_all[star_subhalo]
    stars = snap.component(4)
    keep_rows = []
    for start in range(0, stars.num_rows, CHUNK):
        rows = np.arange(start, min(start + CHUNK, stars.num_rows))
        pos = np.stack([np.asarray(stars.take(a, rows), dtype=np.float64) for a in "xyz"], axis=1)
        near = np.linalg.norm(pos - centre, axis=1) < args.aperture * 1.0000001
        keep_rows.append(rows[near])
    star_rows = np.concatenate(keep_rows)
    star_pos = np.stack([np.asarray(stars.take(a, star_rows), dtype=np.float32) for a in "xyz"],
                        axis=1)
    star_id = np.asarray(stars.take("id", star_rows), dtype=np.uint64)
    star_mass = np.asarray(stars.take("mass", star_rows), dtype=np.float32)

    # SubFind ID lists of the kept subhalos, cut to the kept stars (every other
    # ID of a list is a particle the fixture does not carry).
    soff = _col(sh, "subhalo_offset", np.int64)
    slen = _col(sh, "subhalo_length", np.int64)
    pid, new_len = [], []
    keep_ids = np.sort(star_id)
    for s in sel_sub:
        if s == star_subhalo:
            part = np.asarray(ids.take("pid", np.arange(soff[s], soff[s] + slen[s])),
                              dtype=np.uint64)
            part = part[np.isin(part, keep_ids)]
        else:
            part = np.zeros(0, dtype=np.uint64)
        pid.append(part)
        new_len.append(len(part))
    pid_all = np.concatenate(pid) if pid else np.zeros(0, dtype=np.uint64)
    new_off = np.concatenate([[0], np.cumsum(new_len)[:-1]]).astype(np.int64)

    # A sample of the gas, for the phase diagram.
    gas = snap.component(0)
    rows = np.sort(np.random.default_rng(594).choice(gas.num_rows, args.gas_rows, replace=False))

    smst = np.stack([_col(sh, f"stellar_mass_{k}") for k in range(6)], axis=1)
    header = snap.header
    np.savez_compressed(
        args.out,
        # header
        time=header.time, hubble=header.hubble, box=header.box_size, omega0=header.omega0,
        omega_l=header.omega_lambda,
        # groups (kept order) and subhalos
        g_number=np.array(groups), g_len=_col(grp, "group_length", np.int64)[groups].astype(np.uint32),
        g_mtot=_col(grp, "group_mass")[groups].astype(np.float32),
        g_pos=np.stack([_col(grp, a)[groups] for a in "xyz"], axis=1).astype(np.float32),
        g_ncon=_col(grp, "num_contaminated", np.int64)[groups].astype(np.uint32),
        g_nsub=nsub[groups].astype(np.uint32),
        s_index=sel_sub, s_len=np.array(new_len, dtype=np.uint32), s_off=new_off.astype(np.uint32),
        s_pos=spos_all[sel_sub].astype(np.float32), s_rhms=rhms_all[sel_sub].astype(np.float32),
        s_smst=smst[sel_sub].astype(np.float32),
        # The group of each subhalo, as a position in the kept groups.
        s_grnr=np.array([groups.index(int(g)) for g in _col(sh, "group_number", np.int64)[sel_sub]],
                        dtype=np.uint32),
        pid=pid_all, star_subhalo=star_subhalo, aperture=args.aperture,
        # particles
        star_pos=star_pos, star_id=star_id, star_mass=star_mass,
        bh_pos=bh_pos[kb].astype(np.float32), bh_id=bh_id[kb],
        bh_mass=bh_mass[kb].astype(np.float32), bh_ma=bh_ma[kb].astype(np.float32),
        bh_real_nearest=real_nearest[kb],
        gas_rho=np.asarray(gas.take("rho", rows), dtype=np.float32),
        gas_temp=np.asarray(gas.take("temperature_block", rows), dtype=np.float32),
    )
    print(f"{len(groups)} groups, {len(sel_sub)} subhalos, {len(kb)} black holes, "
          f"{len(star_rows)} stars, {len(pid_all)} listed ids -> {args.out} "
          f"({Path(args.out).stat().st_size / 1e6:.2f} MB)")


if __name__ == "__main__":
    main()
