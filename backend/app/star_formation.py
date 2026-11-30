"""Star formation of one object of a cosmological simulation: the
instantaneous rate within an aperture and the star formation history (issue
#597, part of the Gadget epic #398).

It reads the selection as app/particle_profiles.py does: a chunk factory
yields ``(columns, done)`` with float64 columns for one slice of the rows, a
factory is called once per pass, and a pass stops between two chunks when
asked, so memory stays bounded by one chunk and the per-bin accumulators
whatever the size of the snapshot.

The history needs the cosmic time of a formation scale factor. The stars of a
comoving Gadget run store the scale factor a_form at which they formed (the
AGE block); ``CosmicClock`` turns it into cosmic time with the snapshot's own
Omega_0, Omega_Lambda and h (header values, not a preset cosmology):

    t(a) = (1/H0) int_0^a da' / (a' E(a')),   E(a)^2 = Om a^-3 + Ok a^-2 + OL

with Ok = 1 - Om - OL. Radiation is neglected (astropy's default with no CMB
temperature, and what the simulation itself does). The substitution a = u^2
removes the integrable singularity at 0, and the cumulative integral is a
trapezoid sum with its Euler-Maclaurin end correction on 2^16 steps, read
between nodes by cubic Hermite interpolation (checked against a 1e-13
quadrature of the definition to 1e-10 relative for a > 0.01, and against
astropy, which integrates to about 1e-7).

The history is binned in lookback time from the snapshot, t(a_snap) - t(a_form),
in bins of a fixed width from 0 up to the age of the universe at the snapshot;
each bin's rate is the mass formed in it over its own width, so the
histogram times the widths adds up to the mass formed (``history``'s closure).
"""
from __future__ import annotations

import math

import numpy as np

from .particle_profiles import (
    Chunks, ProfileCancelled, _Passes, _ascii, _separations, _wrap,
)

#: A megaparsec in km and a Julian year in s (astropy's), for 1 / H0.
MPC_KM = 3.0856775814913673e19
JULIAN_YEAR_S = 3.15576e7
#: Steps of the cumulative time integral.
CLOCK_STEPS = 2 ** 16
#: The most bins a history has (bin_width_myr guards the memory of the result).
MAX_BINS = 20000
#: A formation time after the snapshot by less than this relative amount is
#: rounding of the scale factor (float32), not a star formed in the future.
A_TOLERANCE = 1e-6


class CosmicClock:
    """Cosmic time of a scale factor in a LambdaCDM model with curvature, from
    the Big Bang (see the module text), valid for 0 < a <= ``a_max``."""

    def __init__(self, omega0: float, omega_lambda: float, hubble: float, a_max: float = 1.0):
        if not (math.isfinite(omega0) and omega0 > 0):
            raise ValueError("The cosmology needs Omega_0 > 0.")
        if not (math.isfinite(omega_lambda) and omega_lambda >= 0):
            raise ValueError("The cosmology needs a finite Omega_Lambda >= 0.")
        if not (math.isfinite(hubble) and hubble > 0):
            raise ValueError("The cosmology needs a Hubble parameter h > 0.")
        if not (math.isfinite(a_max) and a_max > 0):
            raise ValueError("The scale factor must be positive.")
        self.omega0, self.omega_lambda, self.hubble = omega0, omega_lambda, hubble
        self.omega_k = 1.0 - omega0 - omega_lambda
        self.a_max = float(a_max)
        #: 1 / H0 in Myr.
        self.hubble_time_myr = MPC_KM / (100.0 * hubble) / JULIAN_YEAR_S / 1e6
        u = np.linspace(0.0, math.sqrt(self.a_max), CLOCK_STEPS + 1)
        radicand = omega0 + self.omega_k * u ** 2 + omega_lambda * u ** 6
        if np.any(radicand <= 0):
            raise ValueError("This cosmology has no Big Bang (no real expansion history).")
        f = 2.0 * u ** 2 / np.sqrt(radicand)
        du = float(u[1] - u[0])
        trapezoid = np.concatenate([[0.0], np.cumsum(0.5 * (f[1:] + f[:-1]) * du)])
        # Euler-Maclaurin end correction: the trapezoid sum's h^2 error is
        # -h^2/12 (f'(b) - f'(a)); with it the sum is accurate to h^4.
        slope = np.gradient(f, du)
        cumulative = trapezoid - du ** 2 / 12.0 * (slope - slope[0])
        self._u, self._du = u, du
        self._cumulative = cumulative * self.hubble_time_myr
        self._slope = f * self.hubble_time_myr          # dt/du, exact at the nodes

    def time_myr(self, a) -> np.ndarray:
        """Cosmic time in Myr at scale factor ``a`` (clipped to (0, a_max]):
        cubic Hermite interpolation between the nodes, whose values and exact
        slopes are known (linear interpolation would be off by ~1e-7 Myr)."""
        a = np.clip(np.asarray(a, dtype=np.float64), 0.0, self.a_max)
        u = np.sqrt(a)
        i = np.minimum((u / self._du).astype(np.int64), CLOCK_STEPS - 1)
        t = (u - self._u[i]) / self._du
        t2, t3 = t * t, t * t * t
        return ((2 * t3 - 3 * t2 + 1) * self._cumulative[i]
                + (t3 - 2 * t2 + t) * self._du * self._slope[i]
                + (-2 * t3 + 3 * t2) * self._cumulative[i + 1]
                + (t3 - t2) * self._du * self._slope[i + 1])

    def describe(self) -> dict:
        return {"omega0": self.omega0, "omega_lambda": self.omega_lambda,
                "omega_k": self.omega_k, "hubble_param": self.hubble,
                "hubble_time_myr": self.hubble_time_myr,
                "model": "Big Bang to a: (1/H0) int da' / (a' E(a')), "
                         "E^2 = Om a^-3 + Ok a^-2 + OL, no radiation; the snapshot's own "
                         "Omega_0, Omega_Lambda and h"}


def _within(columns: dict, pos_fields, centre, periods, radius: float):
    """Rows with finite positions inside the aperture (minimum image), and
    their mask over the chunk."""
    keep = np.ones(len(columns[pos_fields[0]]), dtype=bool)
    for f in pos_fields:
        keep &= np.isfinite(columns[f])
    if not keep.any():
        return keep
    sub = {f: np.where(keep, np.asarray(columns[f], dtype=np.float64), 0.0) for f in pos_fields}
    d = _separations(sub, pos_fields, centre, periods)
    keep &= (d[0] ** 2 + d[1] ** 2 + d[2] ** 2) <= radius * radius
    return keep


def instantaneous_sfr(chunks: Chunks, *, pos_fields, centre, periods, radius: float,
                      sfr_field: str, mass_field: str, sfr_factor: float, mass_factor: float,
                      stop=None, progress=None) -> dict:
    """The rate of the gas inside the aperture: the sum of its ``sfr`` column
    times ``sfr_factor`` (to Msun/yr), with the gas mass and the mass of the
    star-forming particles (sfr > 0) for context. One pass."""
    passes = _Passes(chunks, stop, progress)
    centre = np.asarray(centre, dtype=np.float64)
    rows = forming = 0
    rate = gas_mass = forming_mass = 0.0
    invalid = 0
    for columns in passes.run():
        keep = _within(columns, pos_fields, centre, periods, radius)
        if not keep.any():
            continue
        sfr = np.asarray(columns[sfr_field], dtype=np.float64)[keep]
        mass = (np.asarray(columns[mass_field], dtype=np.float64)[keep] if mass_field
                else np.zeros(sfr.size))
        good = np.isfinite(sfr) & (sfr >= 0)
        invalid += int((~good).sum())
        rows += int(keep.sum())
        positive = good & (sfr > 0)
        forming += int(positive.sum())
        rate += float(sfr[good].sum())
        m = np.where(np.isfinite(mass), mass, 0.0)
        gas_mass += float(m.sum())
        forming_mass += float(m[positive].sum())
    return {"sfr_msun_yr": rate * sfr_factor, "gas_rows": rows, "star_forming_rows": forming,
            "invalid_sfr_rows": invalid,
            "gas_mass_msun": gas_mass * mass_factor if mass_field else None,
            "star_forming_gas_mass_msun": forming_mass * mass_factor if mass_field else None}


def history_edges(age_myr: float, bin_width_myr: float) -> np.ndarray:
    """Lookback edges 0, w, 2w, ... and the age itself as the last one."""
    if not (math.isfinite(bin_width_myr) and bin_width_myr > 0):
        raise ValueError("The bin width must be positive.")
    n = max(1, math.ceil(age_myr / bin_width_myr - 1e-9))
    if n > MAX_BINS:
        raise ValueError(f"A bin width of {bin_width_myr:g} Myr makes {n} bins over "
                         f"{age_myr:.0f} Myr; at most {MAX_BINS} are made (use at least "
                         f"{age_myr / MAX_BINS:.3g} Myr).")
    return np.minimum(np.arange(n + 1) * bin_width_myr, age_myr)


def star_formation_history(chunks: Chunks, *, pos_fields, centre, periods, radius: float,
                           age_field: str, mass_field: str, mass_factor: float,
                           clock: CosmicClock, a_snap: float, bin_width_myr: float,
                           stop=None, progress=None) -> dict:
    """Mass formed per lookback-time bin by the stars inside the aperture.

    ``age_field`` holds the formation scale factor, ``mass_field`` the mass
    summed (times ``mass_factor`` to Msun). A star counts in bin
    floor(lookback / width), lookback = t(a_snap) - t(a_form); its rate there
    is the bin's mass over the bin's width in yr. Rows with a formation
    scale factor that is not finite, not positive or after the snapshot, or
    with a mass that is not finite and >= 0, are counted apart, so
    binned + dropped = the stars in the aperture, in rows and (for the first
    two kinds) in mass. One pass."""
    t_snap = float(clock.time_myr(a_snap))
    edges = history_edges(t_snap, bin_width_myr)
    n = len(edges) - 1
    passes = _Passes(chunks, stop, progress)
    centre = np.asarray(centre, dtype=np.float64)
    mass_bins, count_bins = np.zeros(n), np.zeros(n, dtype=np.int64)
    selected = invalid_age = invalid_mass = 0
    age_mass = 0.0
    a_limit = a_snap * (1.0 + A_TOLERANCE)
    for columns in passes.run():
        keep = _within(columns, pos_fields, centre, periods, radius)
        if not keep.any():
            continue
        a_form = np.asarray(columns[age_field], dtype=np.float64)[keep]
        mass = np.asarray(columns[mass_field], dtype=np.float64)[keep]
        selected += int(keep.sum())
        good_mass = np.isfinite(mass) & (mass >= 0)
        invalid_mass += int((~good_mass).sum())
        good_age = np.isfinite(a_form) & (a_form > 0) & (a_form <= a_limit)
        bad_age = good_mass & ~good_age
        invalid_age += int(bad_age.sum())
        age_mass += float(mass[bad_age].sum())
        ok = good_mass & good_age
        if not ok.any():
            continue
        lookback = t_snap - clock.time_myr(np.minimum(a_form[ok], a_snap))
        index = np.clip(np.floor(lookback / bin_width_myr).astype(np.int64), 0, n - 1)
        mass_bins += np.bincount(index, weights=mass[ok], minlength=n)
        count_bins += np.bincount(index, minlength=n)
    mass_msun = mass_bins * mass_factor
    width_myr = np.diff(edges)
    cumulative = np.cumsum(mass_msun[::-1])[::-1]   # formed up to each bin's cosmic end
    return {
        "bin_width_myr": float(bin_width_myr), "bins": n,
        "lookback_edges_myr": edges.tolist(),
        "cosmic_edges_myr": (t_snap - edges).tolist(),
        "width_myr": width_myr.tolist(),
        "mass_msun": mass_msun.tolist(),
        "sfr_msun_yr": (mass_msun / (width_myr * 1e6)).tolist(),
        "count": count_bins.tolist(),
        "cumulative_mass_msun": cumulative.tolist(),
        "snapshot_cosmic_time_myr": t_snap,
        "selected_rows": selected, "binned_rows": int(count_bins.sum()),
        "invalid_age_rows": invalid_age, "invalid_mass_rows": invalid_mass,
        "binned_mass_msun": float(mass_msun.sum()),
        "invalid_age_mass_msun": age_mass * mass_factor,
    }


# ── Exports ────────────────────────────────────────────────────────────────────

#: (column, unit, description) of the history table, as FITS and CSV write it.
HISTORY_COLUMNS = (
    ("lookback_lo", "Myr", "lookback time from the snapshot, start of the bin"),
    ("lookback_hi", "Myr", "lookback time from the snapshot, end of the bin"),
    ("cosmic_lo", "Myr", "cosmic time at the start of the bin (Big Bang = 0)"),
    ("cosmic_hi", "Myr", "cosmic time at the end of the bin"),
    ("mass_formed", "Msun", "mass formed in the bin"),
    ("sfr", "Msun/yr", "mass formed over the bin's width"),
    ("count", "", "stars formed in the bin"),
    ("cumulative_mass", "Msun", "mass formed from the Big Bang to the end of the bin (cosmic_hi)"),
)


def history_table(history: dict) -> dict[str, np.ndarray]:
    """The columns of ``HISTORY_COLUMNS``, one value per bin (cosmic time
    runs forward: the bin that starts at lookback_hi starts at cosmic_lo)."""
    lb = np.asarray(history["lookback_edges_myr"], dtype=np.float64)
    cosmic = np.asarray(history["cosmic_edges_myr"], dtype=np.float64)
    return {"lookback_lo": lb[:-1], "lookback_hi": lb[1:],
            "cosmic_lo": cosmic[1:], "cosmic_hi": cosmic[:-1],
            "mass_formed": np.asarray(history["mass_msun"], dtype=np.float64),
            "sfr": np.asarray(history["sfr_msun_yr"], dtype=np.float64),
            "count": np.asarray(history["count"], dtype=np.int64),
            "cumulative_mass": np.asarray(history["cumulative_mass_msun"], dtype=np.float64)}


def write_history_fits(path, history: dict, *, cards=(), notes=()) -> None:
    """The history as a FITS binary table (extension SFH, columns and units
    of ``HISTORY_COLUMNS``), the provenance in its header cards and HISTORY
    lines."""
    from astropy.io import fits  # noqa: PLC0415
    table = history_table(history)
    columns = [fits.Column(name=name.upper(), format="K" if name == "count" else "D",
                           unit=unit or None, array=table[name])
               for name, unit, _ in HISTORY_COLUMNS]
    hdu = fits.BinTableHDU.from_columns(columns, name="SFH")
    for n, (_, _, text) in enumerate(HISTORY_COLUMNS, start=1):
        hdu.header.comments[f"TTYPE{n}"] = _ascii(text)[:46]
    hdu.header["NSEL"] = (int(history["selected_rows"]), "stars in the aperture")
    hdu.header["NBINNED"] = (int(history["binned_rows"]), "stars in a bin")
    hdu.header["NBADAGE"] = (int(history["invalid_age_rows"]), "stars with no valid a_form")
    hdu.header["NBADMASS"] = (int(history["invalid_mass_rows"]), "stars with no valid mass")
    hdu.header["BINWIDTH"] = (float(history["bin_width_myr"]), "Myr")
    hdu.header["TSNAP"] = (float(history["snapshot_cosmic_time_myr"]), "Myr, cosmic time")
    for key, value, *comment in cards:
        value = _ascii(value)
        hdu.header[key] = (value, *comment) if comment else value
    for text in notes:
        for line in _wrap(_ascii(text)):
            hdu.header["HISTORY"] = line
    primary = fits.PrimaryHDU()
    primary.header["CREATOR"] = "VisIVO Visual Analytics star formation history"
    fits.HDUList([primary, hdu]).writeto(str(path), overwrite=True)


def write_history_csv(path, history: dict, *, comments=()) -> None:
    """The history as CSV: ``#`` lines with the provenance and the units of
    each column, a header row, then one row per bin."""
    table = history_table(history)
    names = [name for name, _, _ in HISTORY_COLUMNS]
    with open(path, "w", encoding="utf-8", newline="") as out:
        for line in comments:
            out.write("# " + " ".join(str(line).split()) + "\n")
        for name, unit, text in HISTORY_COLUMNS:
            out.write(f"# {name} [{unit or 'count'}]: {text}\n")
        out.write(",".join(names) + "\n")
        for i in range(len(table["count"])):
            out.write(",".join(str(int(table[k][i])) if k == "count"
                               else repr(float(table[k][i])) for k in names) + "\n")


__all__ = ["CosmicClock", "ProfileCancelled", "history_edges", "instantaneous_sfr",
           "star_formation_history", "write_history_csv", "write_history_fits"]
