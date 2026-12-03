"""Writers of small Tipsy snapshots and ChaNGa auxiliary arrays for the tests
(issue #553).

Run as a script it writes the same files into a folder, so a person can open
them in the app::

    python tipsy_fixtures.py /tmp/tipsy-demo

The layout is the one app/tipsy_snapshot.py documents: a header (``double
time``, ``int nbodies ndim nsph ndark nstar`` and, in the standard file, one
padding ``int``), then the gas, dark and star records, packed, in the byte
order asked for (``">"`` big-endian XDR is Tipsy's standard, ``"<"`` the host's
on x86). It is written here from that description, not with the reader's
code, so the two can disagree.
"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np

GAS = ("mass", "x", "y", "z", "vx", "vy", "vz", "rho", "temp", "hsmooth", "metals", "phi")
DARK = ("mass", "x", "y", "z", "vx", "vy", "vz", "eps", "phi")
STAR = ("mass", "x", "y", "z", "vx", "vy", "vz", "metals", "tform", "eps", "phi")


def make_particles(n: int, names: tuple, seed: int) -> dict:
    """Deterministic columns: positions in [-1, 1], other fields 1..2 offset
    by the column number so a mixed-up column is seen."""
    rng = np.random.default_rng(seed)
    out = {}
    for k, name in enumerate(names):
        out[name] = (rng.uniform(-1, 1, n) if name in ("x", "y", "z")
                     else rng.uniform(1, 2, n) + 10 * k).astype(np.float64)
    return out


def write_tipsy(path, gas=None, dark=None, star=None, order=">", padded=True, time=0.5,
                double_pos=False, double_vel=False, ndim=3) -> Path:
    """Write a snapshot; ``gas``, ``dark`` and ``star`` are dicts of columns."""
    path = Path(path)
    parts = [("gas", GAS, gas), ("dark", DARK, dark), ("star", STAR, star)]
    counts = [0 if cols is None else len(next(iter(cols.values()))) for _, _, cols in parts]
    header = np.zeros(1, dtype=[("t", order + "f8"), ("n", order + "i4"), ("ndim", order + "i4"),
                                ("ng", order + "i4"), ("nd", order + "i4"),
                                ("ns", order + "i4")] + ([("pad", order + "i4")] if padded else []))
    header["t"], header["n"], header["ndim"] = time, sum(counts), ndim
    header["ng"], header["nd"], header["ns"] = counts
    with open(path, "wb") as fh:
        fh.write(header.tobytes())
        for (_, names, cols), n in zip(parts, counts):
            if not n:
                continue
            fields = []
            for name in names:
                wide = (double_pos and name in "xyz") or (double_vel and name in ("vx", "vy", "vz"))
                fields.append((name, order + ("f8" if wide else "f4")))
            rec = np.zeros(n, dtype=fields)
            for name in names:
                rec[name] = cols[name]
            fh.write(rec.tobytes())
    return path


def write_aux_binary(path, values, order=">", dtype="f4") -> Path:
    """A ChaNGa array file: the count as an int, then the values."""
    with open(path, "wb") as fh:
        fh.write(np.array([len(values)], dtype=order + "i4").tobytes())
        fh.write(np.asarray(values).astype(order + dtype).tobytes())
    return Path(path)


def write_aux_ascii(path, values) -> Path:
    """The ASCII form: the count on the first line, one value a line."""
    with open(path, "w", encoding="ascii") as fh:
        fh.write(f"{len(values)}\n")
        for v in values:
            fh.write((f"{int(v)}" if float(v).is_integer() and not isinstance(v, float)
                      else f"{float(v):.9e}") + "\n")
    return Path(path)


if __name__ == "__main__":
    target = Path(sys.argv[1] if len(sys.argv) > 1 else "tipsy-demo")
    target.mkdir(parents=True, exist_ok=True)
    gas, dark, star = (make_particles(200, GAS, 1), make_particles(500, DARK, 2),
                       make_particles(100, STAR, 3))
    snap = write_tipsy(target / "demo.000100", gas, dark, star)
    write_aux_binary(str(snap) + ".iord", np.arange(800), dtype="i4")
    write_aux_ascii(str(snap) + ".HI", np.linspace(0, 1, 800))
    print("wrote", snap)
