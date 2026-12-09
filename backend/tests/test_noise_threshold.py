"""The default 3-D threshold from the cube's noise (issue #93): about
NOISE_VOXELS noise voxels of the whole cube lie above it."""
from __future__ import annotations

import numpy as np
import pytest
from scipy.stats import norm

from app.noise_threshold import (NOISE_VOXELS, SIGNED_SHARE, STRUCTURE_FRACTION, _MAX_TAIL_EXCESS,
                                 default_threshold, noise_threshold, prefers_log,
                                 structure_threshold, structured_defaults)

N = 2_000_000


def _noise(rng, n=N, scale=1.0):
    return (scale * rng.standard_normal(n)).astype(np.float32)


def test_gaussian_noise_leaves_about_the_chosen_number_of_voxels_above():
    rng = np.random.default_rng(1)
    cube = _noise(rng)
    t = noise_threshold(cube, cube.size)
    assert t == pytest.approx(norm.isf(NOISE_VOXELS / N), rel=0.05)
    assert 50 <= np.count_nonzero(cube > t) <= 170


def test_the_cut_rises_with_the_size_of_the_cube():
    # The same noise, as a sample of a cube 1000 times larger: k grows from
    # about 4.1 to about 5.5 rather than staying at a fixed nσ.
    sample = _noise(np.random.default_rng(2))
    small = noise_threshold(sample, N)
    large = noise_threshold(sample, 1000 * N)
    assert large == pytest.approx(norm.isf(NOISE_VOXELS / (1000 * N)), rel=0.08)
    assert large > small + 1.0


def test_heavy_tailed_noise_raises_the_cut_by_itself():
    rng = np.random.default_rng(3)
    # Tails about as heavy as the APERTIF cube's (k raised ×1.4 there).
    cube = (rng.standard_t(10, N) / np.sqrt(10 / 8)).astype(np.float32)   # unit variance
    t = noise_threshold(cube, cube.size)
    gaussian = np.median(cube) + norm.isf(NOISE_VOXELS / N) * 1.4826 * np.median(
        np.median(cube) - cube[cube < np.median(cube)])
    assert np.count_nonzero(cube > gaussian) > 3 * NOISE_VOXELS
    assert 30 <= np.count_nonzero(cube > t) <= 2.5 * NOISE_VOXELS


def test_emission_does_not_move_the_cut():
    rng = np.random.default_rng(4)
    noise = _noise(rng)
    cube = noise.copy()
    cube[: N // 50] += rng.uniform(2, 30, N // 50).astype(np.float32)   # 2 % of voxels
    assert noise_threshold(cube, N) == pytest.approx(noise_threshold(noise, N), rel=0.03)


def test_negative_artefacts_are_capped():
    rng = np.random.default_rng(5)
    cube = _noise(rng)
    cube[: N // 200] = -50.0                       # absorption, sidelobes: 0.5 %
    t = noise_threshold(cube, N)
    assert t <= _MAX_TAIL_EXCESS * norm.isf(NOISE_VOXELS / N) * 1.02


def test_blanks_read_as_zero_are_left_out():
    rng = np.random.default_rng(6)
    noise = _noise(rng, scale=3.0)
    cube = np.concatenate([noise, np.zeros(N, dtype=np.float32)])
    assert noise_threshold(cube, N) == pytest.approx(noise_threshold(noise, N), rel=0.02)


@pytest.mark.parametrize("values", [
    np.full(N, 7.0, dtype=np.float32),                                         # constant
    np.random.default_rng(7).lognormal(0.0, 1.0, N).astype(np.float32),       # skewed, positive
    np.full(500, 1.0, dtype=np.float32),                                       # too few values
])
def test_data_that_is_not_noise_takes_the_structure_threshold(values):
    assert noise_threshold(values, values.size) is None
    assert default_threshold(values, values.size) == pytest.approx(structure_threshold(values))


def _stratified_density(n=2_000_000, decades=6.0, seed=11):
    """A density that falls by ``decades`` along one axis (a stratified
    atmosphere: the dense end holds a few per cent of the voxels, the median is
    in the middle of the scale), with a cavity of low density inside it."""
    rng = np.random.default_rng(seed)
    z = rng.random(n) ** 0.6                       # more voxels towards the dilute end
    rho = 10.0 ** (1.3 - decades * z) * np.exp(0.15 * rng.standard_normal(n))
    cavity = rng.random(n) < 0.05
    rho[cavity] *= 1e-2
    return rho.astype(np.float32)


def test_a_wide_density_opens_with_its_structure_above_the_cut_not_a_thin_band():
    rho = _stratified_density()
    t = default_threshold(rho, rho.size)
    share = float(np.mean(rho > t))
    # The 99th percentile (the former rule) kept 1 % of the voxels.
    assert float(np.mean(rho > np.percentile(rho, 99.0))) == pytest.approx(0.01, abs=1e-3)
    assert 0.2 <= share <= 0.7
    # ...and it is a quarter of the way up the LOG scale from the median.
    med, hi = float(np.median(rho)), float(rho.max())
    assert t == pytest.approx(med * (hi / med) ** STRUCTURE_FRACTION, rel=1e-6)


def test_a_floor_with_a_ripple_around_a_blob_does_not_become_a_fog():
    rng = np.random.default_rng(12)
    n = 1_000_000
    field = 1e-6 * (1.0 + 1e-3 * rng.standard_normal(n))     # vacuum with a numerical ripple
    blob = rng.random(n) < 0.01
    field[blob] = 10.0 ** rng.uniform(-3.0, 2.0, int(blob.sum()))
    field = field.astype(np.float32)
    t = default_threshold(field, n)
    assert t > 1e-6 * 1.01                                    # clear of the ripple
    above = field > t
    assert not np.any(above & ~blob)                          # nothing of the floor
    assert 0.3 * blob.mean() <= above.mean() <= blob.mean()


def test_a_field_of_few_decades_is_cut_along_its_values():
    rng = np.random.default_rng(13)
    field = (10.0 + rng.gamma(2.0, 3.0, N)).astype(np.float32)   # positive, within a factor of ~5
    assert not prefers_log(float(field.min()), float(field.max()))
    t = structure_threshold(field)
    med, hi = float(np.median(field)), float(field.max())
    assert t == pytest.approx(med + STRUCTURE_FRACTION * (hi - med), rel=1e-6)


def test_a_constant_field_has_nothing_above_its_cut_and_an_empty_sample_is_zero():
    field = np.full(1000, 7.0, dtype=np.float32)
    assert structure_threshold(field) == 7.0
    assert not np.any(field > structure_threshold(field))
    assert structure_threshold(np.array([np.nan, np.inf])) == 0.0
    assert structure_threshold(np.empty(0, dtype=np.float32)) == 0.0


def test_extreme_finite_values_give_a_finite_cut_inside_the_range():
    for field in (np.array([3e38, 3e38, 3e38, 1e-30], dtype=np.float32),
                  np.array([-1e308, -1e308, 1e308]),
                  np.array([1e-320, 1e-320, 1.0])):
        t = structure_threshold(field)
        assert np.isfinite(t)
        assert float(field.min()) <= t <= float(field.max())


def test_the_log_scale_rule_is_the_clients():
    # fields::prefersLog (FieldOverlay.h): positive and a maximum over 1000 times the minimum.
    assert prefers_log(1e-5, 20.0)
    assert prefers_log(1.0, 1000.0)
    assert not prefers_log(1.0, 999.0)
    assert not prefers_log(0.0, 1e9)
    assert not prefers_log(-1.0, 1e9)
    assert not prefers_log(1.0, float("inf"))


def test_nan_is_ignored():
    rng = np.random.default_rng(8)
    cube = _noise(rng)
    with_nan = cube.copy()
    with_nan[::3] = np.nan
    assert noise_threshold(with_nan, N) == pytest.approx(noise_threshold(cube, N), rel=0.03)


@pytest.mark.asyncio
async def test_the_preview_carries_the_default_threshold(client, opened_cube):
    resp = await client.post("/v1/cube/preview",
                             json={"dataset_id": opened_cube["dataset_id"], "downsample": 1},
                             headers=opened_cube["headers"])
    body = resp.json()
    assert body["valid"], body["error"]
    assert isinstance(body["default_threshold"], float)


@pytest.mark.parametrize("sigma", [1.0, 3.0])
def test_integer_noise_keeps_its_zeros(sigma):
    # Integer counts: 0 is the commonest noise value, not blanking.
    rng = np.random.default_rng(9)
    cube = np.round(sigma * rng.standard_normal(N)).astype(np.float32)
    t = noise_threshold(cube, N)
    assert t is not None
    # A cut on integers lands on a whole count; some noise voxels pass it.
    assert 0 < np.count_nonzero(cube > t) <= 10 * NOISE_VOXELS


def test_a_small_cube_lets_through_at_most_a_tiny_fraction():
    rng = np.random.default_rng(10)
    cube = _noise(rng, n=20_000)
    t = noise_threshold(cube, cube.size)
    assert t == pytest.approx(norm.isf(1e-4), rel=0.15)          # not isf(100/20000) = 2.6σ


def test_more_samples_than_voxels_do_not_break_the_rule():
    rng = np.random.default_rng(11)
    t = noise_threshold(_noise(rng, n=5000), 150)
    assert t is not None and np.isfinite(t)


def test_the_cut_does_not_depend_on_where_the_blanks_are_in_the_sample():
    # A slab of blanks read as zero first or last: the same threshold (the
    # quantization check looked at the first values, zeros included).
    noise = np.random.default_rng(43).standard_normal(200_000).astype(np.float32)
    zeros = np.zeros(800_000, np.float32)
    first = noise_threshold(np.concatenate([zeros, noise]), 1_000_000)
    last = noise_threshold(np.concatenate([noise, zeros]), 1_000_000)
    assert first == pytest.approx(last, rel=1e-6)


# ── A simulation's field: no noise rule, whatever its histogram looks like ──

def _jet_velocity(n=N, seed=21):
    """A velocity component: the bulk is a quiet, nearly symmetric core about
    zero and the structure a sparse tail of outflow of both signs."""
    rng = np.random.default_rng(seed)
    v = 1e-4 * rng.standard_normal(n)
    jet = rng.random(n) < 0.02
    v[jet] = rng.normal(0.0, 0.03, int(jet.sum()))
    return v.astype(np.float32)


def test_a_signed_field_starts_at_its_upper_share():
    v = _jet_velocity()
    t = structure_threshold(v)
    assert float(np.mean(v > t)) == pytest.approx(SIGNED_SHARE, abs=1e-3)
    # The cut sits in the tail, clear of the quiet core about zero.
    assert t > 10 * float(np.std(v[np.abs(v) < 5e-4]))


def test_a_simulation_never_takes_the_noise_rule():
    # The jet velocity looks like noise about a median (symmetric, centred): the
    # noise rule answers it...
    v = _jet_velocity()
    assert noise_threshold(v, v.size) is not None
    # ...and a simulation flag skips it, in both entry points.
    assert default_threshold(v, v.size, simulation=True) == pytest.approx(structure_threshold(v))
    assert structured_defaults(v, [], v.size, simulation=True) == (structure_threshold(v), None, None)
    # A radio cube (no flag) is as before.
    assert default_threshold(v, v.size) == pytest.approx(noise_threshold(v, v.size))
    assert structured_defaults(v, [], v.size).threshold == pytest.approx(noise_threshold(v, v.size))


def test_a_narrow_positive_field_is_taken_for_noise_unless_it_is_a_simulation():
    # A pressure with a narrow core and a tail: the noise rule reads it as noise
    # (a cut set by the core's spread); a simulation takes the structure rule.
    rng = np.random.default_rng(22)
    p = np.exp(rng.standard_normal(N) * 0.3 - 16.0).astype(np.float32)
    p[: N // 100] *= 30.0
    assert noise_threshold(p, p.size) is not None
    flagged = default_threshold(p, p.size, simulation=True)
    assert flagged == pytest.approx(structure_threshold(p))
    assert flagged != pytest.approx(default_threshold(p, p.size))
