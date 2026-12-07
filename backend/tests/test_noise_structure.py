"""Spikes against emission in the default view (issue #755): a default
threshold and colour range from the 3-D structure of the voxels above the
noise cut. Synthetic cubes only."""
import numpy as np
import pytest

from app.noise_threshold import (array_pieces, clamp_range, default_threshold,
                                 stride_for, structured_defaults)

SHAPE = (80, 160, 160)


def _cube(shape=SHAPE, seed=1, spikes=0, spike_lo=6.0, spike_hi=30.0, both_sides=False,
          line=0.0, source=0.0, big=0):
    """Unit Gaussian noise, isolated single-voxel spikes, an extended line
    (a 3-D Gaussian blob, ``line`` σ at its peak) and a compact bright source."""
    rng = np.random.default_rng(seed)
    cube = rng.normal(0.0, 1.0, shape).astype(np.float32)
    if spikes:
        idx = tuple(rng.integers(0, n, spikes) for n in shape)
        amp = rng.uniform(spike_lo, spike_hi, spikes)
        if both_sides:
            amp *= rng.choice([-1.0, 1.0], spikes)
        cube[idx] += amp.astype(np.float32)
    if big:    # a few very bright spikes, away from the line
        idx = (rng.integers(0, 20, big), rng.integers(0, 40, big), rng.integers(0, 40, big))
        cube[idx] += 60.0
    z, y, x = np.indices(shape)
    if line:
        cube += (line * np.exp(-0.5 * (((z - 40) / 5) ** 2 + ((y - 80) / 8) ** 2
                                       + ((x - 80) / 8) ** 2))).astype(np.float32)
    if source:
        cube += (source * np.exp(-0.5 * (((z - 20) / 1.5) ** 2 + ((y - 40) / 1.5) ** 2
                                         + ((x - 40) / 1.5) ** 2))).astype(np.float32)
    return cube


def _defaults(cube):
    st = stride_for(cube.size)
    sample = cube[::st, ::st, ::st]
    return default_threshold(sample, cube.size), structured_defaults(sample, array_pieces(cube), cube.size)


def test_gaussian_noise_keeps_todays_default():
    t0, d = _defaults(_cube())
    assert d.threshold == t0
    assert d.low is None and d.high is None


def test_a_faint_line_in_gaussian_noise_keeps_todays_default():
    t0, d = _defaults(_cube(line=9.0))
    assert d.threshold == t0 and d.high is None


def test_a_compact_bright_source_is_kept_and_not_saturated():
    cube = _cube(source=200.0)
    t0, d = _defaults(cube)
    assert d.threshold == t0
    # No range of its own: the data's maximum, the source's peak, stands.
    assert d.high is None
    assert float(cube.max()) > 150.0


def test_spikes_raise_the_cut_to_the_line_and_the_range_ignores_them():
    cube = _cube(spikes=9000, spike_lo=5.0, spike_hi=14.0, line=20.0, big=40)
    t0, d = _defaults(cube)
    assert d.threshold > t0 + 5.0
    z, y, x = np.nonzero(cube > d.threshold)
    near_line = (abs(z - 40) < 12) & (abs(y - 80) < 20) & (abs(x - 80) < 20)
    assert near_line.mean() > 0.5 and near_line.sum() > 200   # mostly the line, not the dots
    # The colour range stops at the line, not at the spikes' maximum.
    assert d.high is not None and 15.0 < d.high < 0.6 * float(cube.max())
    assert d.low is not None and d.low < 0.0


def test_spikes_with_no_line_leave_the_cut_and_still_trim_the_range():
    cube = _cube(spikes=9000, spike_lo=5.0, spike_hi=40.0)
    t0, d = _defaults(cube)
    assert d.threshold == t0                      # nothing connected to show
    assert d.high is not None and d.high < float(cube.max())


def test_noise_that_is_as_spiky_below_as_above_has_no_emission_to_protect():
    cube = _cube(spikes=9000, spike_lo=5.0, spike_hi=40.0, both_sides=True, line=22.0)
    t0, d = _defaults(cube)
    # Spikes on both sides: the noise cut stays where the mirrored tail puts it.
    assert d.threshold == t0


def test_pieces_have_consecutive_channels_and_read_a_memmap_in_part(tmp_path):
    shape = (300, 400, 400)                       # 48 M voxels
    path = tmp_path / "cube.f32"
    mm = np.lib.format.open_memmap(path.with_suffix(".npy"), mode="w+", dtype=np.float32, shape=shape)
    mm[:] = np.arange(shape[0], dtype=np.float32)[:, None, None]
    pieces = array_pieces(mm, voxels=2_000_000)
    assert sum(p.size for p in pieces) <= 2_100_000
    for p in pieces:
        assert p.shape[0] == 3
        assert np.all(np.diff(p[:, 0, 0]) == 1.0)         # consecutive channels
    small = np.zeros((10, 20, 20), np.float32)
    assert array_pieces(small)[0].shape == small.shape


@pytest.mark.parametrize("low,high,expect", [
    (None, 5.0, None), (-3.0, 5.0, (-3.0, 5.0)), (-30.0, 50.0, (-10.0, 20.0)),
    (4.0, 3.0, None), (30.0, 50.0, None)])
def test_a_default_range_is_never_wider_than_the_data(low, high, expect):
    assert clamp_range(low, high, -10.0, 20.0) == expect


# -- the same defaults from the desktop's preview and from a render session ----

def _spiky():
    return _cube(shape=(64, 160, 160), spikes=9000, spike_lo=5.0, spike_hi=14.0, line=20.0, big=40)


def _write(tmp_path, cube, spectral=True):
    from astropy.io import fits
    path = tmp_path / "spiky.fits"
    hdu = fits.PrimaryHDU(cube)
    for axis, ctype in ((1, "RA---SIN"), (2, "DEC--SIN"), (3, "VRAD" if spectral else "LINEAR")):
        hdu.header[f"CTYPE{axis}"] = ctype
        hdu.header[f"CDELT{axis}"] = 1e-3 if axis < 3 else 1000.0
        hdu.header[f"CRPIX{axis}"] = 1.0
        hdu.header[f"CRVAL{axis}"] = 0.0
    hdu.writeto(path)
    return path


def test_the_preview_answers_the_structured_threshold_and_range(tmp_path):
    from app.compute import worker_cube_preview
    cube = _spiky()
    path = _write(tmp_path, cube)
    a = worker_cube_preview(str(path), 1, None)
    t0, expected = _defaults(cube)
    assert a["default_threshold"] == pytest.approx(expected.threshold, rel=1e-6)
    assert a["default_threshold"] > t0 + 5.0
    lo, hi = a["default_range"]
    assert a["range_min"] <= lo < 0.0 < 15.0 < hi < a["range_max"]
    # The unit the viewer shows (a scale of 1000: Jy to mJy): the defaults follow.
    b = worker_cube_preview(str(path), 1, None, 1000.0)
    assert b["default_threshold"] == pytest.approx(1000.0 * a["default_threshold"], rel=1e-5)
    assert b["default_range"][1] == pytest.approx(1000.0 * hi, rel=1e-5)


def test_a_cube_without_spikes_answers_no_range(tmp_path):
    from app.compute import worker_cube_preview
    a = worker_cube_preview(str(_write(tmp_path, _cube(shape=(64, 160, 160), line=9.0))), 1, None)
    assert a["default_range"] is None


def test_the_brick_pyramid_preview_gives_the_same_defaults(tmp_path, monkeypatch):
    from app.brick_pyramid import build_pyramid, default_pyramid_path
    from app.compute import worker_cube_preview
    monkeypatch.setenv("VISIVO_PYRAMID_DIR", str(tmp_path / "pyr"))
    path = _write(tmp_path, _spiky())
    pyr = build_pyramid(path, default_pyramid_path(path, 0), hdu=0, brick=32)
    strided = worker_cube_preview(str(path), 2, None)
    bricks = worker_cube_preview(str(path), 2, str(pyr))
    assert bricks["source"] == "pyramid"
    assert bricks["default_threshold"] == pytest.approx(strided["default_threshold"], rel=0.05)
    assert bricks["default_range"] is not None
    assert bricks["default_range"][1] == pytest.approx(strided["default_range"][1], rel=0.35)


def test_a_render_session_starts_with_the_same_defaults_as_the_preview(tmp_path):
    from app.compute import worker_cube_preview
    from tests.test_render_levels import _streaming_session
    cube = _spiky()
    preview = worker_cube_preview(str(_write(tmp_path, cube)), 1, None)
    sess = _streaming_session(cube)
    sess._spectral_axis = True
    try:
        sess._cube_reader.events = [{"event": "complete", "vmin": float(cube.min()),
                                     "vmax": float(cube.max())}]
        sess._poll_cube_chunks()
        levels = sess.levels()
    finally:
        sess._cube_reader = None
        sess._executor.shutdown(wait=False)
    assert levels["threshold"] == pytest.approx(preview["default_threshold"], rel=1e-6)
    assert levels["default_range"] == pytest.approx(preview["default_range"], rel=1e-6)


def test_a_default_range_never_cuts_below_a_real_brighter_source():
    # Connected emission at 15, spikes at 20, a connected source at 100: the
    # brightest voxel is emission, so the data's range stands.
    cube = _cube(shape=(64, 160, 160), spikes=3000, spike_lo=19.0, spike_hi=21.0,
                 line=15.0, source=100.0)
    _, d = _defaults(cube)
    assert d.high is None


def test_a_feature_crossing_the_edge_of_a_piece_is_not_called_isolated():
    from app.noise_threshold import _above
    piece = np.zeros((3, 4, 4), np.float32)
    piece[0, 1, 1] = piece[1, 1, 1] = 50.0     # a two-channel feature across the piece's edge
    values, nb = _above([piece], 5.0)
    assert values.tolist() == [50.0] and nb.tolist() == [50.0]      # only the middle plane is read


def test_the_rule_is_for_spectral_cubes_only(tmp_path):
    # The same numbers on a volume whose third axis is not spectral: today's default.
    from app.compute import worker_cube_preview
    from tests.test_render_levels import _streaming_session
    cube = _spiky()
    a = worker_cube_preview(str(_write(tmp_path, cube, spectral=False)), 1, None)
    assert a["default_range"] is None
    t0, expected = _defaults(cube)
    assert expected.threshold > t0 + 5.0
    assert a["default_threshold"] == pytest.approx(t0, rel=1e-6)
    sess = _streaming_session(cube)          # a path that is no FITS file: no spectral axis
    try:
        sess._cube_reader.events = [{"event": "complete", "vmin": float(cube.min()),
                                     "vmax": float(cube.max())}]
        sess._poll_cube_chunks()
        assert sess.levels()["threshold"] == pytest.approx(t0, rel=1e-6)
        assert sess.levels()["default_range"] is None
    finally:
        sess._cube_reader = None
        sess._executor.shutdown(wait=False)


def test_the_cut_search_is_bounded_whatever_the_amplitudes():
    import time
    cube = _cube(shape=(80, 160, 160))
    rng = np.random.default_rng(5)
    flat = cube.reshape(-1)
    flat[rng.choice(flat.size, 1000, replace=False)] = 1e9      # isolated
    for k in range(300):                                          # connected pairs
        z, y, x = 30 + k % 30, 20 + k // 30, 20 + k % 17
        cube[z, y, x] = cube[z + 1, y, x] = 1e9
    t = time.perf_counter()
    _, d = _defaults(cube)
    assert time.perf_counter() - t < 5.0
    assert np.isfinite(d.threshold)


def test_a_cube_with_too_few_channels_is_not_read_for_structure():
    class Wide:
        shape = (2, 20000, 20000)
        size = 2 * 20000 * 20000

        def __getitem__(self, key):
            raise AssertionError("the cube was read")

    assert array_pieces(Wide()) == []
    _, d = _defaults(np.random.default_rng(1).normal(size=(2, 400, 400)).astype(np.float32))
    assert d.low is None
