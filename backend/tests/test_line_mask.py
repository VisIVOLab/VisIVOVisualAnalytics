"""The default mask of a spectral-line cube's 3-D view (issue #755):
smooth + clip + link, on synthetic cubes only."""
import base64
import os
import struct
import zlib
from pathlib import Path

import numpy as np
import pytest

from app.line_mask import MIN_CHANNELS, default_line_mask, link, pixel_noise, reliable_size
from tests.test_noise_structure import _cube, _write

NEAR_LINE = (slice(26, 55), slice(54, 107), slice(54, 107))      # around _cube's line blob


def _in_line(mask):
    box = np.zeros(mask.shape, bool)
    box[NEAR_LINE] = True
    return int((mask & box).sum()), int((mask & ~box).sum())


def test_a_faint_line_under_heavy_spikes_is_the_mask_and_the_spikes_are_not():
    # Isolated spikes of 5-60 sigma and a line whose peak is 2 sigma per channel.
    cube = _cube(spikes=9000, spike_lo=5.0, spike_hi=60.0, line=2.0, big=40)
    found = default_line_mask(cube)
    assert found is not None
    inside, outside = _in_line(found.mask)
    assert inside > 800 and outside == 0
    # The colour range is the line's (a few sigma), not the spikes'.
    assert found.low < 0.5 and 2.0 < found.high < 8.0 < 0.2 * float(cube.max())
    # A plain threshold has to be well above the line to keep the spikes out.
    assert found.threshold == pytest.approx(found.median)


def test_heavy_tailed_noise_alone_gives_no_mask():
    rng = np.random.default_rng(7)
    cube = rng.standard_t(3, (80, 160, 160)).astype(np.float32)
    assert default_line_mask(cube) is None


def test_gaussian_noise_gives_no_mask_and_no_crash():
    assert default_line_mask(_cube(seed=3)) is None
    assert default_line_mask(_cube(seed=4, spikes=5000, spike_lo=5.0, spike_hi=40.0)) is None


def test_a_compact_bright_source_is_kept():
    cube = _cube(source=200.0)
    found = default_line_mask(cube)
    assert found is not None
    z, y, x = np.nonzero(found.mask)
    assert found.voxels > 100
    assert (abs(z - 20) < 8).all() and (abs(y - 40) < 8).all() and (abs(x - 40) < 8).all()
    assert found.high > 50.0           # the source's own height is the range's top


def test_a_strong_line_is_all_in_the_mask_and_more():
    # Gaussian HI-like emission well above the noise: every voxel a plain
    # threshold keeps is in the mask, which reaches further out to the faint wings.
    from app.noise_threshold import default_threshold, stride_for
    cube = _cube(line=9.0)
    found = default_line_mask(cube)
    t = default_threshold(cube[::stride_for(cube.size), ::2, ::2], cube.size)
    plain = cube > t
    assert (plain & found.mask).sum() >= 0.97 * plain.sum()
    assert found.mask.sum() > 1.3 * plain.sum()


def test_a_noisy_stripe_of_the_map_does_not_light_up():
    # The noise of some columns is 4 times the field's: a global cut lights the
    # whole stripe, the per-pixel noise scaling does not.
    rng = np.random.default_rng(11)
    cube = _cube(seed=9, line=3.0)
    cube[:, :, :8] = rng.normal(0.0, 4.0, cube[:, :, :8].shape).astype(np.float32)
    found = default_line_mask(cube)
    assert found is not None
    inside, outside = _in_line(found.mask)
    assert inside > 500 and outside < 0.05 * inside
    assert not found.mask[:, :, :8].any()


def test_blank_voxels_are_never_in_the_mask():
    cube = _cube(line=4.0)
    cube[:, :, 100:] = np.nan
    cube[40, 80, 60] = np.nan
    found = default_line_mask(cube)
    assert found is not None
    assert not found.mask[~np.isfinite(cube)].any()


def test_a_voxel_whose_two_neighbours_are_blank_does_not_lose_the_mask():
    cube = _cube(line=4.0)
    cube[39, 80, 80] = cube[41, 80, 80] = np.nan      # the line's centre voxel, between two blanks
    assert default_line_mask(cube) is not None


def test_a_cube_with_too_few_channels_or_no_noise_has_no_mask():
    assert default_line_mask(np.random.default_rng(1).normal(size=(MIN_CHANNELS - 1, 90, 90))) is None
    assert default_line_mask(np.zeros((40, 60, 60), np.float32)) is None
    assert default_line_mask(np.full((40, 60, 60), np.nan, np.float32)) is None


def test_link_keeps_the_components_of_enough_voxels():
    above = np.zeros((20, 20, 20), bool)
    above[2:5, 2:5, 2:5] = True          # 27
    above[10, 10, 10:13] = True          # 3
    above[15, 15, 15] = True
    kept = link(above, 24)
    assert kept.sum() == 27 and kept[3, 3, 3] and not kept[10, 10, 10]
    assert not link(np.zeros((5, 5, 5), bool)).any()


def _smooth_noise(shape, seed, sky_sigma=2.0, spec_sigma=0.0):
    """Unit noise as an interferometer makes it: correlated over its beam
    (``sky_sigma`` voxels) and, with ``spec_sigma``, over neighbouring channels."""
    from scipy import ndimage
    a = np.random.default_rng(seed).standard_normal(shape).astype(np.float32)
    a = ndimage.gaussian_filter(a, (spec_sigma, sky_sigma, sky_sigma))
    return (a / a.std()).astype(np.float32)


@pytest.mark.parametrize("sky,spec", [(0.0, 0.0), (1.0, 0.0), (2.0, 0.0), (3.0, 1.0)])
def test_noise_correlated_over_the_beam_gives_no_mask(sky, spec):
    # Noise smooth over a beam fills a noise peak with far more than 24 voxels:
    # with the fixed size cut most of these cubes got a mask (issue #769).
    for seed in range(100, 106):
        assert default_line_mask(_smooth_noise((80, 160, 160), seed, sky, spec)) is None


def test_the_size_cut_follows_the_noises_own_components():
    # What the cut's mirror image makes is what the noise makes: equal samples of
    # positive and negative components keep nothing, a sample with big positive
    # ones keeps them above the noise's largest.
    rng = np.random.default_rng(5)
    noise = rng.geometric(0.05, 400)                       # sizes of the noise's components, ~20 voxels
    assert reliable_size(rng.geometric(0.05, 400), noise) is None
    emission = np.concatenate([rng.geometric(0.05, 400), [2500, 1800, 900]])
    size = reliable_size(emission, noise)
    assert size is not None and size > 2 * noise.max() and size <= 900
    # A handful of components all as large as the noise's own is not emission.
    assert reliable_size(np.array([40, 35, 33]), noise) is None
    # Nothing to size when no component reaches the floor.
    assert reliable_size(np.array([5, 7]), noise) is None
    # Where the noise makes few components its tail says nothing: no size cut
    # (a component's height decides, in default_line_mask).
    few = np.array([1, 2], dtype=int)
    assert reliable_size(np.array([61, 30]), few) is None
    assert reliable_size(emission, few) is None and reliable_size(emission, np.zeros(0, int)) is None


def _blob(shape, centre, widths, amp):
    z, y, x = np.indices(shape)
    return (amp * np.exp(-0.5 * sum(((a - c) / w) ** 2 for a, c, w in zip((z, y, x), centre, widths)))
            ).astype(np.float32)


def test_absorption_beside_emission_does_not_veto_it():
    # An absorption feature broader than the emission is the largest negative
    # component of the cube; taken as the noise's size it used to reject the
    # emission (and the whole mask).
    shape = (80, 128, 128)
    noise = np.random.default_rng(42).standard_normal(shape).astype(np.float32)
    source = _blob(shape, (40, 40, 40), (3, 5, 5), 8.0)
    alone = default_line_mask(noise + source)
    both = default_line_mask(noise + source + _blob(shape, (40, 90, 90), (5, 10, 10), -4.0))
    assert alone is not None and both is not None
    core = (slice(34, 47), slice(30, 51), slice(30, 51))
    assert both.mask[core].sum() >= 0.9 * alone.mask[core].sum() > 500
    assert not both.mask[36:45, 84:97, 84:97].any()               # the absorption itself is not in it


def test_a_decimated_preview_keeps_the_source_the_full_cube_has():
    # Every 3rd and 5th voxel of a cube with a 2 sigma source: the preview has
    # few negative components (the noise's tail is short) but the source's are
    # far larger than any of them. Local (preview) and Remote (full) agree.
    shape = (96, 192, 192)
    cube = np.random.default_rng(7).standard_normal(shape).astype(np.float32) \
        + _blob(shape, (48, 96, 96), (6, 12, 12), 2.0)
    assert default_line_mask(cube) is not None
    for stride in (3, 5):
        found = default_line_mask(np.ascontiguousarray(cube[::stride, ::stride, ::stride]))
        assert found is not None and found.voxels > 100
        z, y, x = np.nonzero(found.mask)
        for axis, centre in ((z, 48), (y, 96), (x, 96)):
            assert (abs(axis * stride - centre) < 45).all()


def test_heavy_tailed_and_strongly_correlated_noise_still_gets_no_mask():
    # Cases a review found: correlated Student-t(2) noise reaches further than a
    # Gaussian's extreme, and a 24 x 24 x 24 cube smoothed over 3 voxels has a
    # single noise blob of a third of its voxels.
    from scipy import ndimage
    a = ndimage.gaussian_filter(np.random.default_rng(3).standard_t(2, (40, 64, 64)).astype(np.float32), (1, 1, 1))
    assert default_line_mask(a / a.std()) is None
    b = ndimage.gaussian_filter(np.random.default_rng(8).standard_normal((24, 24, 24)).astype(np.float32), (1, 3, 3))
    assert default_line_mask(b / b.std()) is None


def test_a_decimated_preview_keeps_emission_beside_absorption():
    # Fewer than 60 noise components in the preview: the size cut gives nothing,
    # and the absorption must not raise the height the emission has to reach.
    # (A preview of 20 x 39 x 39 voxels, stride 5, has too few noise components
    # to tell absorption from the patches of a heavy-tailed field: no mask there,
    # as for the field below; the full cube, which Remote reads, keeps it.)
    shape = (96, 192, 192)
    cube = np.random.default_rng(7).standard_normal(shape).astype(np.float32) \
        + _blob(shape, (48, 55, 55), (6, 12, 12), 2.0) + _blob(shape, (48, 140, 140), (6, 12, 12), -2.0)
    assert default_line_mask(cube) is not None
    found = default_line_mask(np.ascontiguousarray(cube[::3, ::3, ::3]))
    assert found is not None and found.voxels > 100
    z, y, x = np.nonzero(found.mask)
    assert (abs(y * 3 - 55) < 50).all() and (abs(x * 3 - 55) < 50).all()


def test_a_heavy_tailed_field_with_two_deep_patches_gets_no_mask():
    # Student-t(2) patches smooth over 8 voxels, on unit noise: at a wide scale
    # every negative component is deep and big, which must not read as absorption
    # and drop the bar for the positive patches beside them.
    from scipy import ndimage
    r = np.random.default_rng(4)
    corr = ndimage.zoom(r.standard_t(2, (4, 8, 8)).astype(np.float32), (4, 8, 8), order=1)
    cube = r.standard_normal((16, 64, 64)).astype(np.float32) + corr
    assert default_line_mask(cube) is None


def test_a_tiny_cube_of_correlated_noise_gets_no_mask():
    # A noise tail of a few components says nothing: 40 cubes of 2048 voxels.
    for seed in range(40):
        assert default_line_mask(_smooth_noise((8, 16, 16), seed, 1.0)) is None


def test_a_faint_extended_line_is_found_at_the_wider_scales():
    # A line 0.9 sigma per voxel at its peak, 12 channels x 25 voxels wide: a
    # 3 x 3 x 3 average does not lift it above the cut, a wider one does.
    cube = _smooth_noise((100, 200, 200), 31, sky_sigma=1.0)
    z, y, x = np.indices(cube.shape)
    cube += (0.9 * np.exp(-0.5 * (((z - 50) / 12) ** 2 + ((y - 100) / 25) ** 2
                                   + ((x - 100) / 25) ** 2))).astype(np.float32)
    narrow = default_line_mask(cube, kernels=((3, 3),))
    wide = default_line_mask(cube)
    assert wide is not None
    box = np.zeros(cube.shape, bool)
    box[20:81, 40:161, 40:161] = True
    assert int((wide.mask & ~box).sum()) == 0                    # nothing outside the line
    assert wide.voxels > 2500
    assert narrow is None or wide.voxels > 4 * narrow.voxels


def test_the_view_starts_at_the_masked_voxels_own_low_end():
    cube = _cube(line=9.0)
    found = default_line_mask(cube)
    values = cube[found.mask]
    low = float(np.quantile(values, 0.05))
    assert found.low == found.threshold == pytest.approx(max(low, found.median), rel=1e-3)
    assert found.median <= found.low < found.high
    # Not above the faint wings' own level, not at the brightest voxel.
    assert found.high < float(cube[found.mask].max())


def test_a_wide_scale_does_not_draw_a_fringe_around_a_bright_source():
    # A bright compact source: what the wider average adds along its edge is
    # noise at the source's foot, and must stay out.
    cube = _cube(source=200.0)
    narrow = default_line_mask(cube, kernels=((3, 3),))
    wide = default_line_mask(cube)
    z, y, x = np.nonzero(wide.mask)
    assert (abs(z - 20) < 12).all() and (abs(y - 40) < 12).all() and (abs(x - 40) < 12).all()
    assert wide.voxels < 3 * narrow.voxels


# -- public cubes, when the disk has them -----------------------------------------

DEMO = Path(os.environ.get("VISIVO_DEMO_DATA", "~/Downloads/DemoData")).expanduser()


def _open_cube(name, stride=1):
    from astropy.io import fits
    path = DEMO / name
    if not path.exists():
        pytest.skip(f"{path} is not on this disk")
    with fits.open(path, memmap=True) as hdul:
        data = hdul[0].data
        while data.ndim > 3:
            data = data[0]
        return np.asarray(data[::stride, ::stride, ::stride], dtype=np.float32)


def test_hcg44_mask_agrees_with_the_published_reference_masks():
    # The HI cube of Hickson Compact Group 44 (public) and its two reference
    # masks: SoFiA-2 on the cube, and the published one (Serra et al. 2013).
    from astropy.io import fits
    cube = _open_cube("hgc44.fits")
    refs = []
    for name in ("hgc44-run5_mask.fits", "hcg44_serra2013_binmask.fits"):
        if not (DEMO / name).exists():
            pytest.skip(f"{name} is not on this disk")
        with fits.open(DEMO / name) as hdul:
            ref = np.asarray(hdul[0].data)
            while ref.ndim > 3:
                ref = ref[0]
            refs.append(ref > 0)
    found = default_line_mask(cube)
    single = default_line_mask(cube, kernels=((3, 3),), margin=1e-9)

    def scores(mask, ref):
        both = float((mask & ref).sum())
        return both / ref.sum(), both / mask.sum()

    recall, precision = scores(found.mask, refs[0])
    recall0, precision0 = scores(single.mask, refs[0])
    assert recall > 0.7 and recall > 1.4 * recall0                 # ~0.79 against ~0.44
    assert precision > 0.8 and precision > precision0 - 0.05
    assert scores(found.mask, refs[1])[1] > 0.95                    # what it keeps is in the published mask


def test_a_faint_hi_cube_keeps_its_source_and_not_the_noise():
    # A public ATCA HI cube read every third voxel (the desktop's preview): a
    # few sources over a noise of negative and positive blobs of the same
    # size. The mask is those sources, drawn from the low end of their values.
    cube = _open_cube("ATCA/ATCAcube.fits", stride=3)
    found = default_line_mask(cube)
    assert found is not None
    from scipy import ndimage
    _, count = ndimage.label(found.mask)
    assert count <= 8 and found.voxels > 300          # a few sources, not a fog of noise blobs
    assert found.threshold >= found.median
    assert found.high > 5 * found.sigma


def test_pixel_noise_reads_each_pixels_own_sigma():
    rng = np.random.default_rng(2)
    cube = rng.normal(0.0, 1.0, (96, 30, 30)).astype(np.float32)
    cube[:, :, :5] *= 3.0
    cube[:, 0, 0] = np.nan
    median, sigma = pixel_noise(cube)
    assert sigma[15, 2] == pytest.approx(3.0, rel=0.35) and sigma[15, 20] == pytest.approx(1.0, rel=0.3)
    assert abs(float(median[15, 20])) < 0.3
    assert pixel_noise(cube[:10]) is None


# -- the preview carries it ----------------------------------------------------

def _decode(block, shape):
    assert block["compression"] == "qt-zlib"
    raw = base64.b64decode(block["data_base64"])
    assert struct.unpack(">I", raw[:4])[0] == int(np.prod(shape))
    return np.frombuffer(zlib.decompress(raw[4:]), np.uint8).reshape(shape).astype(bool)


def test_the_preview_of_a_spectral_cube_carries_the_mask_on_its_grid(tmp_path):
    from app.compute import worker_cube_preview
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    path = _write(tmp_path, cube)
    answer = worker_cube_preview(str(path), 1, None)
    block = answer["default_mask"]
    shape = (answer["depth"], answer["height"], answer["width"])
    mask = _decode(block, shape)
    assert block["voxels"] == int(mask.sum()) > 300
    # The view through it, and the plain view to switch back to.
    assert block["threshold"] < block["plain_threshold"]
    assert block["range"][0] < 0.5 < block["range"][1] < 10.0
    assert block["plain_threshold"] == pytest.approx(answer["default_threshold"])
    # The top-level defaults stay the plain view's (a client that does not know the mask).
    z, y, x = np.nonzero(mask)
    assert (abs(z - 32) < 20).mean() > 0.95
    # A decimated preview has its own, smaller grid.
    half = worker_cube_preview(str(path), 2, None)
    assert half["default_mask"] is not None
    assert _decode(half["default_mask"], (half["depth"], half["height"], half["width"])).any()


def test_the_preview_mask_can_be_left_out_and_follows_the_unit(tmp_path):
    from app.compute import worker_cube_preview
    path = _write(tmp_path, _cube(shape=(64, 160, 160), line=3.0))
    assert worker_cube_preview(str(path), 1, None, 1.0, False)["default_mask"] is None
    a = worker_cube_preview(str(path), 1, None)["default_mask"]
    b = worker_cube_preview(str(path), 1, None, 1000.0)["default_mask"]
    assert b["threshold"] == pytest.approx(1000.0 * a["threshold"], rel=1e-5, abs=1e-3)
    assert b["range"][1] == pytest.approx(1000.0 * a["range"][1], rel=1e-5)


def test_other_volumes_and_noise_have_no_mask(tmp_path):
    from app.compute import worker_cube_preview
    # The third axis is not spectral (a simulation's volume, a velocity field...).
    path = _write(tmp_path, _cube(shape=(64, 160, 160), line=3.0), spectral=False)
    assert worker_cube_preview(str(path), 1, None)["default_mask"] is None
    # A spectral cube of noise.
    sub = tmp_path / "noise"
    sub.mkdir()
    path = _write(sub, _cube(shape=(64, 160, 160), seed=5))
    answer = worker_cube_preview(str(path), 1, None)
    assert answer["default_mask"] is None and answer["default_threshold"] is not None


def test_the_response_model_accepts_the_mask(tmp_path):
    from app.compute import worker_cube_preview
    from app.schemas import CubePreviewResponse
    path = _write(tmp_path, _cube(shape=(64, 160, 160), line=3.0))
    response = CubePreviewResponse(valid=True, error="", **worker_cube_preview(str(path), 1, None))
    assert response.default_mask is not None and response.default_mask.voxels > 0


def test_the_mask_costs_little_on_a_large_preview():
    import time
    rng = np.random.default_rng(3)
    cube = rng.normal(0.0, 1.0, (200, 400, 400)).astype(np.float32)        # 32 M voxels
    cube[80:120, 150:250, 150:250] += 0.8
    t = time.perf_counter()
    found = default_line_mask(cube)
    elapsed = time.perf_counter() - t
    assert found is not None and found.voxels > 10_000
    assert elapsed < 10.0         # ~0.3 s on a laptop; a shared CI runner has taken over 3 s


# -- the render session ----------------------------------------------------------

def _session_with_cube(cube):
    """A render session holding ``cube`` as an in-core one does, the VTK steps
    that need a window left out."""
    from vtkmodules.util.numpy_support import numpy_to_vtk
    import vtk
    from app.render_session import RenderSession
    sess = RenderSession("feedc0de", "/data/cube.fits")
    sess._cube_np = cube
    sess._vmin, sess._vmax = float(cube.min()), float(cube.max())
    arr = numpy_to_vtk(cube.ravel(), deep=True, array_type=vtk.VTK_FLOAT)
    sess._vtk_intensity_array = arr
    sess._cube_flat_view = cube.ravel()
    sess._image_data = vtk.vtkImageData()
    sess._default_threshold = 6.0
    sess._default_range = None
    for name in ("_rebuild_volume_tfs_on_thread", "_rebuild_isosurface_value_on_thread", "request_idr"):
        setattr(sess, name, lambda *a: None)
    return sess


def test_the_session_draws_through_the_mask_and_switches_back():
    from vtkmodules.util.numpy_support import vtk_to_numpy
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        # Found, but the view starts plain: a client that does not know the mask
        # is not changed under it.
        assert sess._line_mask is not None and not sess._line_mask_on
        assert sess._default_threshold == 6.0
        assert sess.levels()["default_mask"]["enabled"] is False
        sess._set_default_mask_on_thread(True)
        assert sess._line_mask_on and sess._default_threshold < 6.0
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        keep = sess._line_mask
        assert np.array_equal(drawn[keep], cube[keep])
        assert (drawn[~keep] == sess._vmin).all()
        assert np.array_equal(sess._cube_np, cube)            # the slices read the cube itself
        levels = sess.levels()["default_mask"]
        assert levels["enabled"] and levels["voxels"] == int(keep.sum())
        assert sess.view.threshold == pytest.approx(levels["threshold"])
        # Switch back: the volume is the cube again, the plain defaults return.
        sess._set_default_mask_on_thread(False)
        assert np.array_equal(vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape), cube)
        assert not sess._line_mask_on and sess._default_threshold == 6.0
        assert sess.levels()["default_mask"]["enabled"] is False
        assert sess.view.threshold == 6.0
        sess._set_default_mask_on_thread(True)
        assert sess._line_mask_on and sess.view.threshold == pytest.approx(levels["threshold"])
    finally:
        sess._executor.shutdown(wait=False)


def test_a_threshold_the_client_sent_wins_over_the_switch():
    cube = _cube(shape=(64, 160, 160), line=3.0)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._threshold_from_client = True
        sess.view.threshold = 3.3
        sess._set_default_mask_on_thread(True)
        assert sess._line_mask_on and sess.view.threshold == 3.3
        sess._set_default_mask_on_thread(False)
        assert sess.view.threshold == 3.3
    finally:
        sess._executor.shutdown(wait=False)


def test_reset_gives_the_switch_the_default_again():
    cube = _cube(shape=(64, 160, 160), line=3.0)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._apply_command_on_thread({"type": "set_threshold", "value": 3.3})
        sess._apply_command_on_thread({"type": "reset"})
        sess._set_default_mask_on_thread(True)
        assert sess.view.threshold == pytest.approx(sess._line_mask_info["threshold"])
    finally:
        sess._executor.shutdown(wait=False)


def test_a_session_without_a_mask_reports_none_and_ignores_the_switch():
    sess = _session_with_cube(_cube(shape=(64, 160, 160), seed=8))
    try:
        sess._start_line_mask(sess._cube_np, sess._vmin, sess._vmax)
        assert sess._line_mask is None and not sess._line_mask_on
        sess._vmin, sess._vmax = -4.0, 9.0
        assert sess.levels()["default_mask"] is None
        sess._set_default_mask_on_thread(True)
        assert not sess._line_mask_on
    finally:
        sess._executor.shutdown(wait=False)


def test_a_minimum_intensity_projection_through_the_mask_skips_the_excluded_voxels():
    """In MinIP the excluded voxels hold a value above the data, where the opacity
    is closed: a ray crossing one does not pick a transparent minimum over the
    emission the mask keeps. The other blend modes keep the cube's minimum."""
    import vtk
    from vtkmodules.util.numpy_support import vtk_to_numpy

    class _Mapper:
        def SetBlendModeToMaximumIntensity(self): pass
        def SetBlendModeToMinimumIntensity(self): pass
        def SetBlendModeToComposite(self): pass

    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    sess = _session_with_cube(cube)
    sess._volume_mapper = _Mapper()
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._set_default_mask_on_thread(True)
        keep = sess._line_mask
        sess.view.blend_mode = 2
        sess._apply_blend_mode_on_thread(2)
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        excluded = sess._line_mask_excluded_value()
        assert excluded is not None and excluded > float(np.nanmax(cube))
        assert np.array_equal(drawn[keep], cube[keep])
        assert (drawn[~keep] == np.float32(excluded)).all()
        # The opacity of the data is kept up to its maximum and is 0 at the excluded value.
        tf = vtk.vtkPiecewiseFunction()
        tf.AddPoint(sess._vmin, 0.0)
        tf.AddPoint(sess._vmax, 1.0)
        sess._close_opacity_above_data(tf)
        assert tf.GetValue(float(np.nanmax(cube))) == pytest.approx(1.0)
        assert tf.GetValue(excluded) == 0.0
        # Back to composite: the minimum again, and the opacity is left alone.
        sess.view.blend_mode = 0
        sess._apply_blend_mode_on_thread(0)
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert (drawn[~keep] == np.float32(sess._vmin)).all()
        assert sess._line_mask_excluded_value() is None
    finally:
        sess._executor.shutdown(wait=False)


def test_the_excluded_value_stays_above_a_large_narrow_cube():
    """A cube far from zero with a narrow range: the value above the data must
    not round onto the data maximum in float32."""
    cube = np.full((8, 8, 8), 1.0e8, dtype=np.float32)
    cube[0, 0, 0] = np.float32(100000008.0)
    sess = _session_with_cube(cube)
    try:
        sess._line_mask = np.zeros(cube.shape, dtype=bool)
        sess._line_mask_on = True
        sess.view.blend_mode = 2
        assert np.float32(sess._line_mask_excluded_value()) > np.float32(cube.max())
    finally:
        sess._executor.shutdown(wait=False)


def test_the_isosurface_keeps_the_minimum_outside_the_mask_in_minip():
    """The isosurface reads the volume's array: switching to it from a MinIP
    volume gives the excluded voxels the minimum again, and back to volume the
    value above the data."""
    from vtkmodules.util.numpy_support import vtk_to_numpy
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._set_default_mask_on_thread(True)
        keep = sess._line_mask
        sess.view.blend_mode = 2
        sess._refresh_line_mask_fill_on_thread()
        sess.view.cube_render_mode = "isosurface"
        sess._apply_cube_render_mode_on_thread("isosurface")
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert (drawn[~keep] == np.float32(sess._vmin)).all()
        sess.view.cube_render_mode = "volume"
        sess._apply_cube_render_mode_on_thread("volume")
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert (drawn[~keep] > np.float32(np.nanmax(cube))).all()
    finally:
        sess._executor.shutdown(wait=False)


def test_no_excluded_value_above_a_maximum_at_the_float32_limit():
    cube = np.zeros((8, 8, 8), dtype=np.float32)
    cube[0, 0, 0] = np.finfo(np.float32).max
    sess = _session_with_cube(cube)
    try:
        sess._line_mask = np.zeros(cube.shape, dtype=bool)
        sess._line_mask_on = True
        sess.view.blend_mode = 2
        assert sess._line_mask_excluded_value() is None
    finally:
        sess._executor.shutdown(wait=False)


def _log_session(blend=0):
    """A session with the mask on and the log scale on (issue #768)."""
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    cube = np.abs(cube) + np.float32(0.01)      # positive: a log10 value everywhere
    cube[3, 4, 5] = 0.0                         # one voxel with none (the floor)
    sess = _session_with_cube(cube)
    sess._start_line_mask(cube, sess._vmin, sess._vmax)
    assert sess._line_mask is not None
    sess.view.blend_mode = blend
    return cube, sess


def test_the_log_copy_is_drawn_through_the_mask():
    from app.render_session._common import log_floor, to_log10
    cube, sess = _log_session()
    try:
        sess._set_default_mask_on_thread(True)
        sess._set_log_scalars_on_thread(True)
        keep = sess._line_mask
        floor = log_floor(cube)
        drawn = sess._log_flat.reshape(cube.shape)
        plain = to_log10(cube, floor).reshape(cube.shape)
        assert np.array_equal(drawn[keep], plain[keep])         # kept voxels in log10
        assert (drawn[~keep] == np.float32(floor)).all()        # the others below any threshold
        # The array the image holds is the masked log copy.
        assert sess._image_data.GetPointData().GetScalars() is sess._log_array
        # Switching the mask off and on again, on the log scale.
        sess._set_default_mask_on_thread(False)
        assert np.array_equal(sess._log_flat.reshape(cube.shape), plain)
        sess._set_default_mask_on_thread(True)
        assert (sess._log_flat.reshape(cube.shape)[~keep] == np.float32(floor)).all()
    finally:
        sess._executor.shutdown(wait=False)


def test_the_mask_follows_the_scale_both_ways():
    from vtkmodules.util.numpy_support import vtk_to_numpy
    cube, sess = _log_session()
    try:
        sess._set_log_scalars_on_thread(True)
        sess._set_default_mask_on_thread(True)                  # masked while log is drawn
        keep = sess._line_mask
        sess._set_log_scalars_on_thread(False)                  # back to values: masked too
        lin = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert np.array_equal(lin[keep], cube[keep]) and (lin[~keep] == sess._vmin).all()
        sess._set_default_mask_on_thread(False)
        sess._set_log_scalars_on_thread(True)
        sess._set_default_mask_on_thread(False)
        sess._set_log_scalars_on_thread(False)
        assert np.array_equal(vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape), cube)
        # Mask off in log, then on in values: the log copy is plain when drawn again.
        sess._set_log_scalars_on_thread(True)
        assert sess._line_mask_log_fill is None
    finally:
        sess._executor.shutdown(wait=False)


def test_minip_on_the_log_scale_closes_the_opacity_above_the_data_in_log10():
    import vtk
    cube, sess = _log_session(blend=2)
    sess.view.explicit_tf = ([(0.0, 1, 1, 1)], [(0.0, 0.0), (1.0, 1.0)])

    class _Mapper:
        def SetBlendModeToMaximumIntensity(self): pass
        def SetBlendModeToMinimumIntensity(self): pass
        def SetBlendModeToComposite(self): pass

    sess._volume_mapper = _Mapper()
    try:
        sess._set_default_mask_on_thread(True)
        sess._set_log_scalars_on_thread(True)
        keep = sess._line_mask
        top = float(np.log10(cube.max()))
        excluded = sess._line_mask_excluded_value()
        assert excluded is not None and excluded > top
        assert sess._line_mask_top() == pytest.approx(top)
        drawn = sess._log_flat.reshape(cube.shape)
        assert (drawn[~keep] == np.float32(excluded)).all()
        tf = vtk.vtkPiecewiseFunction()
        tf.AddPoint(0.0, 0.0)
        tf.AddPoint(top, 1.0)
        sess._close_opacity_above_data(tf)
        assert tf.GetValue(top) == pytest.approx(1.0) and tf.GetValue(excluded) == 0.0
        # Composite again: the floor, with no log10 redone (the kept voxels stay).
        before = drawn[keep].copy()
        sess.view.blend_mode = 0
        sess._apply_blend_mode_on_thread(0)
        assert (sess._log_flat.reshape(cube.shape)[~keep] < drawn[keep].min()).all()
        assert np.array_equal(sess._log_flat.reshape(cube.shape)[keep], before)
        # The values array is written again when the scale returns to values.
        sess.view.blend_mode = 2
        sess._apply_blend_mode_on_thread(2)
        sess._set_log_scalars_on_thread(False)
        from vtkmodules.util.numpy_support import vtk_to_numpy
        lin = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert (lin[~keep] == np.float32(sess._line_mask_excluded_value())).all()
    finally:
        sess._executor.shutdown(wait=False)


# -- a cube too large to hold twice: the shared-memory reader (issue #769) --------

def test_preview_stride_is_the_desktops_rule():
    from app.line_mask import PREVIEW_VOXELS, preview_stride
    assert preview_stride((100, 100, 100)) == 1
    assert preview_stride((398, 952, 1046)) == 3            # the public ATCA cube
    assert preview_stride((2000, 4000, 4000)) == 11          # ceil(cbrt(3.2e10 / 26.2e6))
    assert preview_stride((10 ** 5,) * 3) == 64              # capped
    n = PREVIEW_VOXELS
    assert preview_stride((n, 1, 1)) == 1 and preview_stride((n + 1, 1, 1)) == 2


@pytest.mark.parametrize("stride,shape", [(1, (9, 10, 11)), (3, (10, 13, 17)), (4, (16, 9, 20))])
def test_a_strided_mask_reads_the_nearest_sample_in_slabs(stride, shape):
    from app.line_mask import StridedMask, mask_slabs
    coarse_shape = tuple(-(-n // stride) for n in shape)
    coarse = np.random.default_rng(1).random(coarse_shape) > 0.5
    strided = StridedMask(coarse, stride, shape)
    expected = np.empty(shape, dtype=bool)
    for z in range(shape[0]):
        for y in range(shape[1]):
            for x in range(shape[2]):
                expected[z, y, x] = coarse[tuple(min((i + stride // 2) // stride, n - 1)
                                                 for i, n in zip((z, y, x), coarse_shape))]
    assert np.array_equal(strided.slab(0, shape[0]), expected)
    got = np.concatenate([k for _, _, k in mask_slabs(strided, shape, voxels=shape[1] * shape[2] * 2)])
    assert np.array_equal(got, expected)
    # A cube-sized boolean array goes through the same slabs.
    got = np.concatenate([k for _, _, k in mask_slabs(expected, shape, voxels=shape[1] * shape[2] * 3)])
    assert np.array_equal(got, expected)


def _streamed_session(cube, monkeypatch, target_voxels):
    """A session holding ``cube`` as the shared-memory reader leaves it: the
    values' array is the cube itself, not a copy."""
    from vtkmodules.util.numpy_support import numpy_to_vtk
    import vtk
    import app.line_mask as lm
    import functools
    monkeypatch.setattr(lm, "preview_stride", functools.partial(lm.preview_stride, target=target_voxels))
    sess = _session_with_cube(cube)
    sess._cube_reader = object()
    sess._spectral_axis = True
    sess._vtk_intensity_array = numpy_to_vtk(cube.ravel(), deep=False, array_type=vtk.VTK_FLOAT)
    sess._image_data.GetPointData().SetScalars(sess._vtk_intensity_array)
    sess._cube_complete = True
    return sess


def _wait_for_mask(sess):
    import time
    end = time.time() + 60
    while sess._line_mask_pending and time.time() < end:
        time.sleep(0.02)
    assert not sess._line_mask_pending


def test_a_streamed_cube_gets_its_mask_from_a_decimated_read(monkeypatch):
    from vtkmodules.util.numpy_support import vtk_to_numpy
    from app.line_mask import StridedMask, default_line_mask
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    shared = cube.copy()
    sess = _streamed_session(shared, monkeypatch, target_voxels=200_000)    # stride 3
    try:
        assert sess.levels()["pending"] is False
        sess._start_line_mask_in_background()
        assert sess._line_mask_started
        _wait_for_mask(sess)
        assert sess.levels()["pending"] is False
        # The same decision, and the same mask on the preview grid, as the
        # desktop's local preview of this cube.
        local = default_line_mask(cube[::3, ::3, ::3])
        assert local is not None and isinstance(sess._line_mask, StridedMask)
        assert np.array_equal(sess._line_mask.mask, local.mask)
        levels = sess.levels()["default_mask"]
        assert levels["enabled"] is False and levels["voxels"] == local.voxels * 27
        assert levels["threshold"] == pytest.approx(local.threshold)
        # Cached: a second call does not search again.
        mask = sess._line_mask
        sess._start_line_mask_in_background()
        assert sess._line_mask is mask
        # Switched on, the volume is a copy through the mask; the cube stays whole.
        shared_array = sess._vtk_intensity_array
        sess._set_default_mask_on_thread(True)
        assert sess._line_mask_on and sess._unmasked_array is shared_array
        assert sess._vtk_intensity_array is not shared_array
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        keep = sess._line_mask.slab(0, cube.shape[0])
        assert np.array_equal(drawn[keep], cube[keep])
        assert (drawn[~keep] == sess._vmin).all()
        assert np.array_equal(shared, cube) and np.array_equal(sess._cube_np, cube)
        assert sess._image_data.GetPointData().GetScalars() is sess._vtk_intensity_array
        # Off: the shared array is the volume again and the copy is released.
        sess._set_default_mask_on_thread(False)
        assert sess._vtk_intensity_array is shared_array and sess._unmasked_array is None
        assert sess._image_data.GetPointData().GetScalars() is shared_array
        assert np.array_equal(vtk_to_numpy(shared_array).reshape(cube.shape), cube)
        sess._set_default_mask_on_thread(True)
        assert sess._line_mask_on and sess._unmasked_array is shared_array
    finally:
        sess._executor.shutdown(wait=False)


def test_a_streamed_cube_of_noise_gets_no_mask(monkeypatch):
    sess = _streamed_session(_cube(shape=(64, 160, 160), seed=8), monkeypatch, target_voxels=200_000)
    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        assert sess._line_mask is None and sess.levels()["default_mask"] is None
        sess._set_default_mask_on_thread(True)
        assert not sess._line_mask_on
    finally:
        sess._executor.shutdown(wait=False)


def test_the_masked_copy_goes_when_the_scale_turns_to_log(monkeypatch):
    from vtkmodules.util.numpy_support import vtk_to_numpy
    cube = np.abs(_cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)) + 0.1
    sess = _streamed_session(cube, monkeypatch, target_voxels=200_000)
    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        assert sess._line_mask is not None
        shared = sess._vtk_intensity_array
        sess._set_default_mask_on_thread(True)
        assert sess._unmasked_array is shared
        # Linear, masked, then log: only the log10 copy is held beside the cube.
        sess._set_log_scalars_on_thread(True)
        assert sess._unmasked_array is None and sess._vtk_intensity_array is shared
        # Mask off while in log, then back to values: still no copy.
        sess._set_default_mask_on_thread(False)
        sess._set_log_scalars_on_thread(False)
        assert sess._unmasked_array is None
        assert sess._image_data.GetPointData().GetScalars() is shared
        assert np.array_equal(vtk_to_numpy(shared).reshape(cube.shape), cube)
        # Mask on, log, back to values with the mask still on: masked again.
        sess._set_default_mask_on_thread(True)
        sess._set_log_scalars_on_thread(True)
        sess._set_log_scalars_on_thread(False)
        keep = sess._line_mask.slab(0, cube.shape[0])
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert sess._unmasked_array is shared and np.array_equal(drawn[keep], cube[keep])
        assert (drawn[~keep] == sess._vmin).all()
    finally:
        sess._executor.shutdown(wait=False)


def test_the_cube_maximum_is_read_in_slabs(monkeypatch):
    import app.render_session._scene as scene
    monkeypatch.setattr(scene, "_MASK_SLAB", 160 * 160 * 5)           # five channels at a time
    cube = _cube(shape=(64, 160, 160), line=3.0)
    cube[37, 5, 5] = np.nan
    cube[41, 7, 7] = np.inf
    cube[50, 9, 9] = 123.0
    sess = _session_with_cube(cube)
    try:
        assert sess._line_mask_top() == 123.0
        cube[:] = np.nan
        sess._line_mask_data_max = None
        sess._vmax = 7.5
        assert sess._line_mask_top() == 7.5                            # nothing finite: the cube's maximum
    finally:
        sess._executor.shutdown(wait=False)


def test_a_search_that_cannot_start_leaves_the_levels_final(monkeypatch):
    import threading
    cube = _cube(shape=(64, 160, 160), line=3.0)
    sess = _streamed_session(cube, monkeypatch, target_voxels=200_000)
    try:
        def refuse(self, *a, **k):
            raise RuntimeError("can't start new thread")
        monkeypatch.setattr(threading.Thread, "start", refuse)
        sess._start_line_mask_in_background()                          # must not raise
        assert sess._line_mask_pending is False and sess.levels()["pending"] is False
        assert sess._line_mask is None and sess.levels()["default_mask"] is None
    finally:
        sess._executor.shutdown(wait=False)


def test_a_search_at_stride_one_reads_a_copy_not_the_shared_cube(monkeypatch):
    import threading
    cube = _cube(shape=(64, 160, 160), line=3.0)
    seen = {}
    import app.line_mask as lm
    monkeypatch.setattr(lm, "default_line_mask", lambda preview: seen.setdefault("p", preview) and None)
    sess = _streamed_session(cube, monkeypatch, target_voxels=10 ** 9)  # stride 1
    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        assert seen["p"].shape == cube.shape and not np.shares_memory(seen["p"], cube)
    finally:
        sess._executor.shutdown(wait=False)


def test_a_streamed_cube_through_the_mask_in_log_and_back(monkeypatch):
    from vtkmodules.util.numpy_support import vtk_to_numpy
    cube = np.abs(_cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)) + 0.1
    sess = _streamed_session(cube, monkeypatch, target_voxels=200_000)
    try:
        sess._start_line_mask_in_background()
        _wait_for_mask(sess)
        if sess._line_mask is None:
            pytest.skip("no mask on this synthetic cube")
        sess._set_log_scalars_on_thread(True)
        sess._set_default_mask_on_thread(True)
        keep = sess._line_mask.slab(0, cube.shape[0])
        logged = sess._log_flat.reshape(cube.shape)
        assert (logged[~keep] < logged[keep].min()).all()
        # Back to values while masked: the values' array is the masked copy.
        sess._set_log_scalars_on_thread(False)
        drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
        assert np.array_equal(drawn[keep], cube[keep]) and (drawn[~keep] == sess._vmin).all()
        assert sess._image_data.GetPointData().GetScalars() is sess._vtk_intensity_array
        sess._set_default_mask_on_thread(False)
        assert sess._unmasked_array is None
        assert np.array_equal(vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape), cube)
    finally:
        sess._executor.shutdown(wait=False)


# ── The opacity floor and the range top of the masked view (issue #769) ──────


def test_the_range_top_is_the_99th_percentile_of_the_masked_voxels():
    from app import line_mask
    assert line_mask._RANGE_HIGH_QUANTILE == 0.99
    cube = _cube(line=9.0)
    found = default_line_mask(cube)
    from app.line_mask import _unspiked
    values = _unspiked(cube, found.mask)
    assert found.high == pytest.approx(float(np.quantile(values, 0.99)), rel=1e-3)
    assert found.high < float(np.quantile(values, 0.999))


def test_the_opacity_floor_is_the_one_the_desktop_has():
    # Local and Remote must draw alike: DefaultMask.h holds the same number.
    from app.render_session import _common
    assert _common.MASKED_OPACITY_FLOOR == 0.4
    assert _common.MASKED_OPACITY_FLOOR < 0.6           # under the ramp's next knee
    header = Path(__file__).resolve().parents[2] / "src" / "gui" / "DefaultMask.h"
    if not header.exists():
        pytest.skip("the desktop sources are not next to the backend")
    import re
    found = re.search(r"kMaskedOpacityFloor\s*=\s*([0-9.]+)", header.read_text())
    assert found and float(found.group(1)) == _common.MASKED_OPACITY_FLOOR


def test_through_the_mask_the_ramp_starts_from_the_floor():
    from app.render_session._common import MASKED_OPACITY_FLOOR, _build_opacity_tf
    plain = _build_opacity_tf(-1.0, 9.0, 0.5)
    masked = _build_opacity_tf(-1.0, 9.0, 0.5, True)
    assert plain.GetValue(0.5) == pytest.approx(0.25)
    assert masked.GetValue(0.5) == pytest.approx(MASKED_OPACITY_FLOOR)
    # Above the threshold it joins the plain ramp's own knees and top.
    assert masked.GetValue(1.0) == pytest.approx(0.6)
    assert masked.GetValue(2.5) == pytest.approx(0.9)
    assert masked.GetValue(9.0) == 1.0
    for x in np.linspace(0.5, 9.0, 40):
        assert masked.GetValue(x) >= plain.GetValue(x) - 1e-9
    # Below the threshold's knee nothing is drawn, as before.
    assert masked.GetValue(0.0) == 0.0 and masked.GetValue(-1.0) == 0.0


def test_the_floor_never_makes_the_excluded_voxels_visible():
    from app.render_session._common import _build_opacity_tf
    # Excluded voxels hold the minimum (Composite, MIP). A threshold at, or
    # below, the minimum would put the floor on them.
    for threshold in (-1.0, -2.0, -0.9999, -0.5):
        tf = _build_opacity_tf(-1.0, 9.0, threshold, True)
        assert tf.GetValue(-1.0) == 0.0, threshold
        # The log scale's fill lies one decade under the data: below the range.
        assert tf.GetValue(-2.0) == 0.0
    # Nothing reaches the threshold: still nothing drawn, floor or not.
    tf = _build_opacity_tf(-1.0, 9.0, 9.5, True)
    assert tf.GetValue(9.0) == 0.0


def test_a_session_asks_for_the_floor_only_through_the_mask():
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        assert not sess._drawn_through_mask()
        sess._set_default_mask_on_thread(True)
        assert sess._drawn_through_mask()
        sess._set_default_mask_on_thread(False)
        assert not sess._drawn_through_mask()
    finally:
        sess._executor.shutdown(wait=False)


def test_the_floor_keeps_the_excluded_voxels_closed_in_every_blend_mode():
    from vtkmodules.util.numpy_support import vtk_to_numpy
    from app.render_session._common import MASKED_OPACITY_FLOOR, _build_opacity_tf
    cube = _cube(shape=(64, 160, 160), spikes=6000, spike_lo=5.0, spike_hi=60.0, line=2.5)
    sess = _session_with_cube(cube)
    try:
        sess._start_line_mask(cube, sess._vmin, sess._vmax)
        sess._set_default_mask_on_thread(True)
        keep = sess._line_mask
        threshold = sess._default_threshold
        # Composite and MIP: the excluded voxels hold the minimum, which has no opacity
        # even with the threshold at the minimum.
        for thr in (threshold, sess._vmin):
            tf = _build_opacity_tf(sess._vmin, sess._vmax, thr, sess._drawn_through_mask())
            drawn = vtk_to_numpy(sess._vtk_intensity_array).reshape(cube.shape)
            assert (tf.GetValue(float(drawn[~keep][0])) == 0.0)
        tf = _build_opacity_tf(sess._vmin, sess._vmax, threshold, sess._drawn_through_mask())
        assert tf.GetValue(threshold) == pytest.approx(MASKED_OPACITY_FLOOR)
        # MinIP: closed above the data, the floor below it.
        sess.view.blend_mode = 2
        sess._apply_blend_mode_on_thread(2)
        excluded = sess._line_mask_excluded_value()
        sess._close_opacity_above_data(tf)
        assert tf.GetValue(excluded) == 0.0
        assert tf.GetValue(float(np.nanmax(cube))) == pytest.approx(1.0)
        assert tf.GetValue(threshold) == pytest.approx(MASKED_OPACITY_FLOOR)
    finally:
        sess._executor.shutdown(wait=False)


def test_a_bright_outlier_does_not_move_a_valid_threshold_up():
    from app.render_session._common import MASKED_OPACITY_FLOOR, _build_opacity_tf
    # A span of a million: faint masked emission at 1 keeps the floor's opacity.
    tf = _build_opacity_tf(-5.0, 1e6, 1.0, True)
    assert tf.GetValue(1.0) == pytest.approx(MASKED_OPACITY_FLOOR)
    assert tf.GetValue(-5.0) == 0.0


def test_a_threshold_above_the_minimum_is_never_moved_whatever_the_span():
    from app.render_session._common import MASKED_OPACITY_FLOOR, _build_opacity_tf
    tf = _build_opacity_tf(-5.0, 1e9, 1.0, True)
    assert tf.GetValue(1.0) == pytest.approx(MASKED_OPACITY_FLOOR)
