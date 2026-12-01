"""Several Gaussian or Lorentzian components, plus an optional baseline, fitted
to a 1-D spectrum (issue #492).

This is the many-component form of ``worker_line_fit`` (spectral.py), which
dispatches here when the request names its components; the single-Gaussian fit
keeps its own, separately validated start search. The pieces that carry over are
the same: the fit window, the multi-start of a line's centre and width
(``_starting_centres`` / ``_starting_sigmas``), the correlated-channel
inflation of the errors (``effective_sample_factor``) and the full-covariance
propagation of the integrated flux.

Every component is parametrised by its peak height above the baseline, its
centre and its FWHM, whatever its shape. The integral of a profile is then
``k · peak · FWHM`` with a constant ``k`` per shape, which keeps the flux error
a two-term propagation for both. Parameters are fitted in coordinates scaled to
the window (a frequency axis of 1e11 Hz and a flux of 1e-3 Jy would otherwise
leave the optimiser blind), and reported back in the axis' own units.
"""
from __future__ import annotations

import warnings
from typing import Any

import numpy as np

from ._common import covariance_propagate

MAX_COMPONENTS = 8
SHAPES = ("gaussian", "lorentzian")
BASELINES = ("none", "constant", "linear")

_FWHM_PER_SIGMA = 2.0 * np.sqrt(2.0 * np.log(2.0))
#: Integral of a unit-height profile of unit FWHM.
_AREA = {"gaussian": float(np.sqrt(np.pi / (4.0 * np.log(2.0)))),
         "lorentzian": float(np.pi / 2.0)}
_BASELINE_PARAMS = {"none": 0, "constant": 1, "linear": 2}
_START_MAXFEV = 2000


def profile(shape: str, x, peak: float, center: float, fwhm: float):
    """One line profile, ``peak`` high at ``center``, ``fwhm`` wide."""
    if shape == "gaussian":
        sigma = fwhm / _FWHM_PER_SIGMA
        return peak * np.exp(-0.5 * ((x - center) / sigma) ** 2)
    half = 0.5 * fwhm
    return peak / (1.0 + ((x - center) / half) ** 2)


def integral(shape: str, peak: float, fwhm: float) -> float:
    return _AREA[shape] * peak * fwhm


def noise_estimate(y: np.ndarray) -> float:
    """Channel noise from the scatter of adjacent differences. A line is smooth
    on that scale, so unlike the spread of the data it is not inflated by it."""
    d = np.diff(np.asarray(y, dtype=np.float64))
    if d.size < 3:
        return 0.0
    mad = float(np.median(np.abs(d - np.median(d))))
    return 1.4826 * mad / np.sqrt(2.0)


def select_window(axis, values, x_min=None, x_max=None) -> tuple[np.ndarray, np.ndarray]:
    """Finite (x, y) pairs sorted by x, limited to ``[x_min, x_max]`` (either
    may be omitted, order free)."""
    x = np.asarray(axis, dtype=np.float64)
    y = np.asarray(values, dtype=np.float64)
    if x.shape != y.shape:
        raise ValueError("values and axis must have the same length.")
    good = np.isfinite(x) & np.isfinite(y)
    bounds = [b for b in (x_min, x_max) if b is not None]
    if not all(np.isfinite(b) for b in bounds):
        raise ValueError("The fit window bounds must be finite numbers.")
    if x_min is not None and x_max is not None:
        lo, hi = min(x_min, x_max), max(x_min, x_max)
    else:
        lo, hi = x_min, x_max
    if lo is not None:
        good &= x >= lo
    if hi is not None:
        good &= x <= hi
    order = np.argsort(x[good], kind="stable")
    return x[good][order], y[good][order]


class _Spec:
    """One validated component request."""

    def __init__(self, raw: dict[str, Any], index: int):
        shape = str(raw.get("type", "gaussian")).lower()
        if shape not in SHAPES:
            raise ValueError(f"Component {index + 1}: type must be one of {', '.join(SHAPES)}.")
        self.shape = shape
        self.center = _opt(raw, "center", index)
        self.fwhm = _opt(raw, "fwhm", index)
        self.amplitude = _opt(raw, "amplitude", index)
        if self.fwhm is not None and self.fwhm <= 0:
            raise ValueError(f"Component {index + 1}: the FWHM must be positive.")
        self.fix = {k: bool(raw.get(f"fix_{k}", False)) for k in ("center", "fwhm", "amplitude")}
        for key in ("center", "fwhm", "amplitude"):
            if self.fix[key] and getattr(self, key) is None:
                raise ValueError(f"Component {index + 1}: {key} is fixed but has no value.")
        rng = raw.get("range")
        self.range: tuple[float, float] | None = None
        if rng is not None:
            if len(rng) != 2 or not all(np.isfinite(float(v)) for v in rng) or float(rng[0]) == float(rng[1]):
                raise ValueError(f"Component {index + 1}: range needs two different finite numbers.")
            self.range = (min(float(rng[0]), float(rng[1])), max(float(rng[0]), float(rng[1])))


def _opt(raw: dict[str, Any], key: str, index: int) -> float | None:
    value = raw.get(key)
    if value is None:
        return None
    value = float(value)
    if not np.isfinite(value):
        raise ValueError(f"Component {index + 1}: {key} must be a finite number.")
    return value


def _baseline_model(kind: str, v: np.ndarray, coeffs: np.ndarray):
    if kind == "none":
        return np.zeros_like(v)
    if kind == "constant":
        return np.full_like(v, coeffs[0])
    return coeffs[0] + coeffs[1] * v


class _Problem:
    """The fit in scaled coordinates ``u = (x - x_ref)/x_scale`` and
    ``v = (y)/y_scale``: the model, which parameters are free, their bounds."""

    def __init__(self, x, y, specs, baseline, x_ref, x_scale, y_scale, dx):
        self.u = (x - x_ref) / x_scale
        self.v = y / y_scale
        self.x, self.y = x, y
        self.specs, self.baseline = specs, baseline
        self.x_ref, self.x_scale, self.y_scale = x_ref, x_scale, y_scale
        self.dx_scaled = dx / x_scale
        self.n_lines = len(specs)
        self.n_base = _BASELINE_PARAMS[baseline]
        self.span = float(self.u[-1] - self.u[0]) or 1.0

    # Layout: [peak, center, fwhm] per component, then the baseline terms.
    def full_model(self, u, p):
        out = _baseline_model(self.baseline, u, p[3 * self.n_lines:])
        for i, s in enumerate(self.specs):
            out = out + profile(s.shape, u, p[3 * i], p[3 * i + 1], p[3 * i + 2])
        return out

    def fixed_mask(self) -> np.ndarray:
        fixed = np.zeros(3 * self.n_lines + self.n_base, dtype=bool)
        for i, s in enumerate(self.specs):
            fixed[3 * i] = s.fix["amplitude"]
            fixed[3 * i + 1] = s.fix["center"]
            fixed[3 * i + 2] = s.fix["fwhm"]
        return fixed

    def bounds(self, p0: np.ndarray):
        lo = np.full(p0.size, -np.inf)
        hi = np.full(p0.size, np.inf)
        for i in range(self.n_lines):
            if p0[3 * i] >= 0:
                lo[3 * i] = 0.0
            else:
                hi[3 * i] = 0.0
            lo[3 * i + 1], hi[3 * i + 1] = self.u[0], self.u[-1]
            lo[3 * i + 2], hi[3 * i + 2] = 0.2 * self.dx_scaled, 2.0 * self.span
        return lo, hi

    def fit(self, p0: np.ndarray, maxfev: int):
        """Joint fit from ``p0``; ``(p, cov, chi2)`` in scaled units, ``cov`` of
        the full vector with zero rows for the fixed parameters."""
        from scipy.optimize import curve_fit, OptimizeWarning  # noqa: PLC0415

        free = ~self.fixed_mask()
        p0 = np.array(p0, dtype=np.float64)
        lo, hi = self.bounds(p0)
        # Keep the start inside its bounds; a typed centre outside the window
        # would otherwise be refused by the optimiser instead of fitted.
        p0 = np.where(free, np.clip(p0, lo, hi), p0)
        template = p0.copy()

        def f(u, *pf):
            p = template.copy()
            p[free] = pf
            return self.full_model(u, p)

        p = template.copy()
        cov = np.zeros((p.size, p.size))
        if free.any():
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", OptimizeWarning)
                # trf, named: with every free parameter unbounded (all the line
                # terms fixed, only a baseline left) scipy would pick lm, which
                # has no x_scale="jac".
                popt, pcov = curve_fit(f, self.u, self.v, p0=p0[free],
                                       bounds=(lo[free], hi[free]), maxfev=maxfev,
                                       method="trf", x_scale="jac")
            p[free] = popt
            cov[np.ix_(free, free)] = pcov
        chi2 = float(np.sum((self.v - self.full_model(self.u, p)) ** 2))
        return p, cov, chi2


def _half_width(u: np.ndarray, r: np.ndarray, i: int) -> float:
    """Half-maximum width of the feature at index ``i`` of residual ``r``."""
    peak = abs(float(r[i]))
    sign = 1.0 if r[i] >= 0 else -1.0
    lo = hi = i
    while lo > 0 and sign * r[lo - 1] >= 0.5 * peak:
        lo -= 1
    while hi < r.size - 1 and sign * r[hi + 1] >= 0.5 * peak:
        hi += 1
    step = float(np.median(np.diff(u))) if u.size > 1 else 1.0
    return max(float(u[hi] - u[lo]) + step, step)


def _initial_guess(problem: _Problem, base0: np.ndarray) -> list[list[float] | None]:
    """Per component ``[peak, center, fwhm]`` from what the user gave (typed
    values, or the peak inside a dragged range); ``None`` for a component left
    to the automatic search."""
    u, v = problem.u, problem.v
    resid = v - _baseline_model(problem.baseline, u, base0)
    guesses: list[list[float] | None] = []
    for s in problem.specs:
        if s.range is None and s.center is None:
            guesses.append(None)
            continue
        guess = [0.0, 0.0, 0.0]
        if s.range is not None:
            lo, hi = (s.range[0] - problem.x_ref) / problem.x_scale, (s.range[1] - problem.x_ref) / problem.x_scale
            inside = np.where((u >= lo) & (u <= hi))[0]
            if inside.size == 0:
                raise ValueError("A component's range holds no channel of the fit window.")
            k = int(inside[np.argmax(np.abs(resid[inside]))])
            guess = [float(resid[k]), float(u[k]),
                     min(_half_width(u[inside], resid[inside], k - int(inside[0])), hi - lo)]
        if s.center is not None:
            guess[1] = (s.center - problem.x_ref) / problem.x_scale
            k = int(np.argmin(np.abs(u - guess[1])))
            guess[0] = float(resid[k]) if guess[0] == 0.0 else guess[0]
            if guess[2] == 0.0:
                guess[2] = _half_width(u, resid, k)
        # Fallbacks for what was not typed, then what was typed over them: a
        # value the user fixed must come out as typed, not nudged to a start.
        if guess[0] == 0.0:
            guess[0] = float(np.max(np.abs(resid))) or 1.0
        guess[2] = max(guess[2], problem.dx_scaled)
        guess = _typed(s, guess, problem)
        guesses.append(guess)
    return guesses


def _typed(spec: _Spec, guess: list[float], problem: _Problem) -> list[float]:
    """``guess`` with the values the user typed for this component put over it."""
    out = list(guess)
    # A free start of exactly 0 would have no gradient to leave from, so only a
    # fixed amplitude may be zero.
    if spec.amplitude is not None and (spec.amplitude != 0.0 or spec.fix["amplitude"]):
        out[0] = spec.amplitude / problem.y_scale
    if spec.fwhm is not None:
        out[2] = spec.fwhm / problem.x_scale
    return out


def _starts(problem: _Problem, resid: np.ndarray, sign: float) -> list[tuple[float, float, float]]:
    """Candidate ``(peak, center, fwhm)`` starts for one more line in
    ``resid``: the strongest channel of the residual and of its smoothings,
    with the widths the single-line fit tries."""
    from .spectral import _starting_centres, _starting_sigmas  # noqa: PLC0415

    # Automatic lines all take the sign of the strongest feature (emission or
    # absorption); a line of the other sign has to be given its amplitude.
    one_sided = np.clip(sign * resid, 0.0, None)
    out: list[tuple[float, float, float]] = []
    for i, amp in _starting_centres(one_sided):
        for sigma in _starting_sigmas(problem.u, one_sided, i):
            out.append((sign * (amp or float(one_sided[i])), float(problem.u[i]),
                        float(sigma) * _FWHM_PER_SIGMA))
    return out


def _peak_seeds(problem: _Problem, resid: np.ndarray, count: int, sign: float) -> list[list[list[float]]]:
    """Whole-spectrum starts for ``count`` lines: the ``count`` most prominent
    peaks of the (lightly smoothed) residual, each with its half-maximum width
    scaled by 0.5, 1 and 1.5. Lines that blend into one broad bump are better
    found by looking at all the peaks at once than one at a time."""
    from scipy.signal import find_peaks  # noqa: PLC0415

    k = max(3, resid.size // 60) | 1
    sm = np.convolve(sign * resid, np.ones(k) / k, mode="same")
    idx, props = find_peaks(sm, prominence=0.0)
    if idx.size == 0:
        return []
    top = idx[np.argsort(props["prominences"])[::-1][:count]]
    top = np.sort(top)
    seeds = []
    for scale in (0.5, 1.0, 1.5):
        seed = [[float(resid[i]), float(problem.u[i]),
                 max(scale * _half_width(problem.u, sign * sm, int(i)), problem.dx_scaled)]
                for i in top]
        # Fewer peaks than lines: the shortfall starts on the strongest channel.
        while len(seed) < count:
            seed.append(list(seed[0]))
        seeds.append(seed)
    return seeds


def fit_components(
    values,
    axis,
    components: list[dict[str, Any]],
    baseline: str = "linear",
    x_min: float | None = None,
    x_max: float | None = None,
    noise: float | None = None,
) -> dict[str, Any]:
    """Fit the ``components`` and ``baseline`` to a spectrum.

    Each component is a dict: ``type`` (``gaussian`` or ``lorentzian``) and any of
    ``center``, ``fwhm``, ``amplitude`` (the peak above the baseline), each with
    ``fix_<name>``, and ``range`` ``[lo, hi]`` (the user's drag on the profile, in
    axis units). What is not given is found: the first components from their
    range or centre, the rest one at a time from the residual of those before,
    each start refitted jointly with the others.

    ``noise`` is the per-channel sigma for χ²; when omitted it is estimated from
    adjacent-channel differences. The fit itself is unweighted, and the errors
    come from the residual scatter (as the single-line fit does) inflated for
    correlated channels.
    """
    if not 1 <= len(components) <= MAX_COMPONENTS:
        raise ValueError(f"Give between 1 and {MAX_COMPONENTS} components.")
    baseline = str(baseline).lower()
    if baseline not in BASELINES:
        raise ValueError(f"baseline must be one of {', '.join(BASELINES)}.")
    specs = [_Spec(dict(c), i) for i, c in enumerate(components)]
    x, y = select_window(axis, values, x_min, x_max)
    windowed = x_min is not None or x_max is not None
    # What is actually fitted: a fixed parameter costs no channel.
    n_free = (_BASELINE_PARAMS[baseline]
              + sum(3 - sum(s.fix.values()) for s in specs))
    if x.size < n_free + 1:
        raise ValueError(
            f"Need at least {n_free + 1} finite samples to fit {len(specs)} "
            f"component(s) with a {baseline} baseline"
            + (" inside the fit window." if windowed else "."))

    span = float(x[-1] - x[0]) or 1.0
    x_ref = 0.5 * float(x[0] + x[-1])
    steps = np.diff(x)
    steps = steps[steps > 0]
    dx = float(np.median(steps)) if steps.size else span
    y_scale = float(np.max(np.abs(y - np.median(y)))) or float(np.max(np.abs(y))) or 1.0
    problem = _Problem(x, y, specs, baseline, x_ref, span, y_scale, dx)

    # Baseline start: the median of the data, flat. It is refitted with the rest.
    base0 = np.zeros(problem.n_base)
    if problem.n_base:
        base0[0] = float(np.median(problem.v))
    placed = _initial_guess(problem, base0)

    # Stage 0: the components the user located. Stage k: the k-th automatic one,
    # started from the residual of everything fitted so far.
    order = [i for i, g in enumerate(placed) if g is not None] + [i for i, g in enumerate(placed) if g is None]
    done: list[int] = []
    current = {i: list(placed[i]) for i in order if placed[i] is not None}
    base = base0.copy()
    last_error: Exception | None = None

    def assemble(indices: list[int], extra: dict[int, list[float]], b: np.ndarray):
        sub = _Problem(x, y, [specs[i] for i in indices], baseline, x_ref, span, y_scale, dx)
        p0 = np.concatenate([np.array([val for i in indices for val in extra[i]]), b])
        return sub, p0

    def refit(indices, extra, b, maxfev):
        sub, p0 = assemble(indices, extra, b)
        p, cov, chi2 = sub.fit(p0, maxfev)
        for j, i in enumerate(indices):
            extra[i] = [float(v) for v in p[3 * j:3 * j + 3]]
        return p[3 * len(indices):], cov, chi2

    centred = problem.v - _baseline_model(baseline, problem.u, base0)
    sign = 1.0 if centred[int(np.argmax(np.abs(centred)))] >= 0 else -1.0
    located = [i for i in order if placed[i] is not None]
    if located:
        base = refit(located, current, base, _START_MAXFEV)[0]
        done = list(located)
    for i in [i for i in order if placed[i] is None]:
        sub, p0 = assemble(done, current, base) if done else (None, None)
        model = (sub.full_model(problem.u, p0) if sub is not None
                 else _baseline_model(baseline, problem.u, base))
        resid = problem.v - model
        best = None
        best_resolved = None
        for peak, center, fwhm in _starts(problem, resid, sign):
            trial = dict(current)
            trial[i] = _typed(specs[i], [peak, center, max(fwhm, problem.dx_scaled)], problem)
            idx = done + [i]
            try:
                b, _, chi2 = refit(idx, trial, base, _START_MAXFEV)
            except Exception as exc:  # noqa: BLE001
                last_error = exc
                continue
            if not np.isfinite(chi2):
                continue
            resolved = trial[i][2] >= 0.5 * problem.dx_scaled and problem.u[0] <= trial[i][1] <= problem.u[-1]
            cand = (chi2, trial, b)
            if best is None or chi2 < best[0]:
                best = cand
            if resolved and (best_resolved is None or chi2 < best_resolved[0]):
                best_resolved = cand
        pick = best_resolved or best
        if pick is None:
            raise ValueError(f"The line fit did not converge: {last_error}") from last_error
        current = pick[1]
        base = pick[2]
        done = done + [i]

    # Everything together, from the staged solution, with the full budget.
    idx = list(range(len(specs)))
    autos = [i for i in order if placed[i] is None]
    try:
        base, cov, best_chi2 = refit(idx, current, base, 20000)
    except Exception as exc:  # noqa: BLE001
        raise ValueError(f"The line fit did not converge: {exc}") from exc
    # Lines that blend are often swallowed by one broad component in the staged
    # search; start the automatic ones again from the peaks seen all at once and
    # keep whichever solution leaves the smaller chi2.
    if len(autos) >= 2:
        flat = problem.v - _baseline_model(baseline, problem.u, base0)
        for seed in _peak_seeds(problem, flat, len(autos), sign):
            trial = {i: list(current[i]) for i in idx}
            for i, guess in zip(autos, seed):
                trial[i] = _typed(specs[i], guess, problem)
            try:
                b, c, chi2 = refit(idx, trial, base, 5000)
            except Exception:  # noqa: BLE001
                continue
            fine = all(trial[i][2] >= 0.5 * problem.dx_scaled for i in idx)
            if np.isfinite(chi2) and fine and chi2 < best_chi2 * (1.0 - 1e-6):
                best_chi2, base, cov, current = chi2, b, c, trial
    p = np.concatenate([np.array([val for i in idx for val in current[i]]), base])
    problem = _Problem(x, y, specs, baseline, x_ref, span, y_scale, dx)
    return _report(problem, p, cov, x, y, windowed, noise)


def _report(problem: _Problem, p: np.ndarray, cov: np.ndarray, x, y, windowed: bool,
            noise: float | None) -> dict[str, Any]:
    from .spectral import effective_sample_factor  # noqa: PLC0415

    xs, ys, xr = problem.x_scale, problem.y_scale, problem.x_ref
    n_lines, n_base = problem.n_lines, problem.n_base
    # Back to the axis' units: peak and baseline scale with y, centre and
    # width with x, the slope with y/x.
    scale = np.ones(p.size)
    for i in range(n_lines):
        scale[3 * i], scale[3 * i + 1], scale[3 * i + 2] = ys, xs, xs
    if n_base:
        scale[3 * n_lines] = ys
    if n_base == 2:
        scale[3 * n_lines + 1] = ys / xs
    phys = p * scale
    for i in range(n_lines):
        phys[3 * i + 1] += xr
    cov = cov * np.outer(scale, scale)

    fitted = problem.full_model(problem.u, p) * ys
    resid = y - fitted
    rms = float(np.std(resid))
    factor = effective_sample_factor(resid)
    cov = cov * factor

    fixed = problem.fixed_mask()
    n_free = int((~fixed).sum())
    dof = int(x.size - n_free)
    if noise is not None and noise > 0:
        sigma, sigma_from = float(noise), "given"
    else:
        sigma = noise_estimate(y)
        sigma_from = "channel differences"
        # A noise far below the data's own range is not a measurement (a
        # noiseless model has adjacent differences of rounding size): chi2
        # against it would be astronomical, so use the residual scatter.
        if not sigma > 1e-9 * (float(np.ptp(y)) or 1.0):
            sigma, sigma_from = max(rms, 1e-300), "residual"
    chi2 = float(np.sum((resid / sigma) ** 2))
    reduced = chi2 / dof if dof > 0 else None

    with np.errstate(invalid="ignore"):
        err = np.sqrt(np.diag(cov))
    err = [float(e) if np.isfinite(e) else None for e in err]
    for k in np.where(fixed)[0]:
        err[k] = 0.0

    warnings_out: list[str] = []
    lo_u, hi_u = problem.u[0], problem.u[-1]
    components = []
    for i, s in enumerate(problem.specs):
        peak, centre, fwhm = (float(v) for v in phys[3 * i:3 * i + 3])
        area = integral(s.shape, peak, fwhm)
        area_err = covariance_propagate(
            cov, (3 * i, 3 * i + 2),
            (area / peak if peak else 0.0, area / fwhm if fwhm else 0.0)) if area else None
        entry = {
            "index": i,
            "type": s.shape,
            "center": centre, "center_err": err[3 * i + 1],
            "fwhm": fwhm, "fwhm_err": err[3 * i + 2],
            "peak": peak, "peak_err": err[3 * i],
            "integrated_flux": float(area), "integrated_flux_err": area_err,
            "fixed": {"center": s.fix["center"], "fwhm": s.fix["fwhm"], "amplitude": s.fix["amplitude"]},
        }
        if s.shape == "gaussian":
            entry["sigma"] = fwhm / _FWHM_PER_SIGMA
        components.append(entry)
        tag = f"Component {i + 1}"
        if fwhm < 0.5 * float(np.median(np.diff(x))):
            warnings_out.append(f"{tag} is narrower than half a channel: its width and flux are unreliable.")
        free_c = not s.fix["center"]
        if free_c and (abs(p[3 * i + 1] - lo_u) < 1e-6 or abs(p[3 * i + 1] - hi_u) < 1e-6):
            warnings_out.append(f"{tag} sits at the edge of the fit window.")
        if free_c and not s.fix["fwhm"] and err[3 * i + 1] is None:
            warnings_out.append(f"{tag} has no uncertainty (singular covariance): the fit is degenerate.")
    centres = sorted(c["center"] for c in components)
    widths = [c["fwhm"] for c in components]
    if len(components) > 1 and min(np.diff(centres), default=np.inf) < 0.25 * min(widths):
        warnings_out.append(
            "Two components are closer than a quarter of the narrowest FWHM: they cannot be "
            "told apart, and their individual parameters are degenerate.")
    if reduced is not None and reduced > 3.0:
        warnings_out.append(
            f"chi2/dof is {reduced:.1f}: the model does not describe the spectrum "
            "(a missing component, a curved baseline, or the wrong profile).")

    base_out: dict[str, Any] = {"kind": problem.baseline, "x_ref": float(xr)}
    if n_base:
        base_out["offset"], base_out["offset_err"] = float(phys[3 * n_lines]), err[3 * n_lines]
    if n_base == 2:
        base_out["slope"], base_out["slope_err"] = float(phys[3 * n_lines + 1]), err[3 * n_lines + 1]

    # Curves for the overlay: a grid finer than the channels, so a line a few
    # channels wide does not draw as a polygon.
    n_grid = int(min(max(4 * x.size, 400), 4000))
    gx = np.linspace(float(x[0]), float(x[-1]), n_grid)
    gu = (gx - xr) / xs
    base_curve = _baseline_model(problem.baseline, gu, p[3 * n_lines:]) * ys
    comp_curves = [profile(s.shape, gx, phys[3 * i], phys[3 * i + 1], phys[3 * i + 2]).tolist()
                   for i, s in enumerate(problem.specs)]
    total = base_curve + np.sum([np.asarray(c) for c in comp_curves], axis=0)
    # A Gaussian is only evaluated at its own widths; `profile` above is in axis
    # units, so a degenerate (zero) width cannot reach here (bounded below).
    return {
        "valid": True,
        "error": "",
        "components": components,
        "baseline": base_out,
        "rms": rms,
        "noise": sigma,
        "noise_source": sigma_from,
        "chi2": chi2,
        "dof": dof,
        "reduced_chi2": reduced,
        "n_points": int(x.size),
        "n_free": n_free,
        "window": [float(x[0]), float(x[-1])],
        "spectral_correlation_factor": float(factor),
        "fit_warning": "\n".join(warnings_out),
        "curve": {
            "x": gx.tolist(),
            "total": total.tolist(),
            "baseline": base_curve.tolist(),
            "components": comp_curves,
        },
        "residual": {"x": x.tolist(), "values": resid.tolist()},
    }
