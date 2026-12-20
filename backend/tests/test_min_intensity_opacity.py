"""The opacity ramp of a minimum-intensity projection (issue #1002).

A MinIP ray carries the smallest value along it, so the threshold keeps what lies
below it: opaque at the data's minimum, transparent at the threshold and above.
The desktop draws the same shape (VolumeOpacityRamp.h); the Local and the Remote
views match.
"""
import pytest

pytest.importorskip("vtk")

from app.render_session._common import (  # noqa: E402
    MIN_INTENSITY_BLEND,
    _build_opacity_tf,
)


def _tf(threshold, blend=MIN_INTENSITY_BLEND, vmin=-2.0, vmax=8.0, masked=False):
    return _build_opacity_tf(vmin, vmax, threshold, masked, blend)


def test_minip_is_opaque_low_transparent_at_and_above_the_threshold():
    tf = _tf(3.0)
    assert tf.GetValue(-2.0) == 1.0
    assert tf.GetValue(0.0) > 0.5
    assert tf.GetValue(3.0) == 0.0
    for x in (3.5, 5.0, 8.0):
        assert tf.GetValue(x) == 0.0


def test_minip_falls_towards_the_threshold():
    tf = _tf(3.0)
    values = [tf.GetValue(x) for x in (-2.0, -1.0, 1.0, 2.5, 2.95, 3.0)]
    assert values == sorted(values, reverse=True)
    # The knots mirror the other modes' ramp: 0.9 at 20 %, 0.6 at 5 %, 0.25 at 1 % of the span.
    assert tf.GetValue(3.0 - 2.0) == pytest.approx(0.9)
    assert tf.GetValue(3.0 - 0.5) == pytest.approx(0.6)
    assert tf.GetValue(3.0 - 0.1) == pytest.approx(0.25)


def test_minip_threshold_at_the_top_shows_everything_and_at_the_bottom_nothing():
    top = _tf(8.0)
    assert top.GetValue(-2.0) == 1.0
    assert top.GetValue(0.0) > 0.0
    # The whole cube, its last fraction included: a flat ramp, not one fading to the top.
    assert all(top.GetValue(x) == 1.0 for x in (-2.0, 0.0, 7.9, 8.0))
    above = _tf(50.0)                                   # past the data: taken as the top
    assert above.GetValue(-2.0) == 1.0
    assert above.GetValue(0.0) == pytest.approx(top.GetValue(0.0))
    for threshold in (-2.0, -5.0):
        bottom = _tf(threshold)
        assert all(bottom.GetValue(x) == 0.0 for x in (-2.0, 0.0, 5.0, 8.0))


def test_the_other_modes_keep_their_ramp():
    for blend in (0, 1):
        tf = _tf(3.0, blend=blend)
        assert tf.GetValue(0.0) == 0.0                    # transparent below the threshold
        assert tf.GetValue(3.0) == pytest.approx(0.25)
        assert tf.GetValue(8.0) == 1.0
    # The default is Composite's.
    assert _build_opacity_tf(-2.0, 8.0, 3.0).GetValue(8.0) == 1.0


def test_minip_through_the_mask_has_no_floor():
    # The excluded voxels sit above the data in MinIP, where the ramp is closed.
    plain, masked = _tf(3.0), _tf(3.0, masked=True)
    for x in (-2.0, 0.0, 2.9, 3.0, 5.0):
        assert masked.GetValue(x) == plain.GetValue(x)


def test_minip_without_a_range_is_flat():
    tf = _tf(1.0, vmin=2.0, vmax=2.0)
    assert tf.GetValue(2.0) == pytest.approx(0.4)   # as the desktop (VolumeOpacityRamp.h)


def test_a_blend_mode_command_builds_the_ramp_again():
    from app.render_session import RenderSession
    from app.render_session._common import SessionViewState

    s = object.__new__(RenderSession)
    s.session_id, s.view = "t", SessionViewState()
    s.rebuilt = 0

    def rebuild():
        s.rebuilt += 1
    s._rebuild_volume_tfs_on_thread = rebuild
    s._apply_blend_mode_on_thread = lambda mode: None
    s.request_idr = lambda: None
    s._apply_command_on_thread({"type": "set_blend_mode", "mode": 2})
    assert s.view.blend_mode == 2 and s.rebuilt == 1


def test_the_rebuild_reads_the_sessions_blend_mode_and_a_threshold_of_zero():
    from app.render_session import RenderSession
    from app.render_session._common import SessionViewState

    s = object.__new__(RenderSession)
    s.view = SessionViewState()
    s._vmin, s._vmax = -2.0, 8.0
    s._threshold_from_client = True
    s._volume_property = _FakeProperty()
    s._iso_mapper = None
    s._drawn_through_mask = lambda: False
    s._close_opacity_above_data = lambda tf: None
    s._rebuild_isosurface_value_on_thread = lambda: None
    s.view.volume_lut_name = "Inferno"
    s.view.threshold = 0.0                       # a real value, not "unset"
    s.view.blend_mode = 2
    s._rebuild_volume_tfs_on_thread()
    tf = s._opacity_tf
    assert tf.GetValue(-1.0) > 0.5 and tf.GetValue(0.0) == 0.0 and tf.GetValue(4.0) == 0.0
    s.view.blend_mode = 0
    s._rebuild_volume_tfs_on_thread()
    assert s._opacity_tf.GetValue(-1.0) == 0.0 and s._opacity_tf.GetValue(8.0) == 1.0


def test_a_session_the_client_gave_no_threshold_starts_minip_from_the_whole_cube():
    # A headset's or the copilot's session switched to MinIP has no threshold of the client's:
    # it starts from the top of the range, as the desktop does on entering MinIP.
    from app.render_session import RenderSession
    from app.render_session._common import SessionViewState

    s = object.__new__(RenderSession)
    s.view = SessionViewState()
    s._vmin, s._vmax = -2.0, 8.0
    s._threshold_from_client = False
    s.view.threshold = 1.0                       # the backend's own default
    s.view.blend_mode = 2
    assert s._opacity_threshold(-2.0, 8.0) == 8.0
    s.view.blend_mode = 0
    assert s._opacity_threshold(-2.0, 8.0) == 1.0
    s.view.blend_mode = 2
    s._threshold_from_client = True              # the client chose: its value stands
    assert s._opacity_threshold(-2.0, 8.0) == 1.0


def test_zero_is_a_threshold_and_none_is_not():
    from app.render_session import RenderSession
    from app.render_session._common import SessionViewState

    s = object.__new__(RenderSession)
    s.view = SessionViewState()
    s._vmin, s._vmax = -2.0, 8.0
    s._threshold_from_client = True
    s.view.threshold = 0.0
    assert s._threshold_or_vmin() == 0.0 and s._opacity_threshold(-2.0, 8.0) == 0.0
    s.view.threshold = None                      # a cube still streaming in
    assert s._threshold_or_vmin() == -2.0
    # No threshold yet is the range's start, never a TypeError (Composite builds a ramp there).
    assert _build_opacity_tf(-2.0, 8.0, None).GetValue(8.0) == 1.0


class _FakeProperty:
    def SetColor(self, tf):
        pass

    def SetScalarOpacity(self, tf):
        pass


def test_the_desktop_draws_the_same_knots():
    """VolumeOpacityRamp.h states the same fractions and values as the backend."""
    from pathlib import Path
    import re
    header = Path(__file__).resolve().parents[2] / "src" / "gui" / "VolumeOpacityRamp.h"
    if not header.exists():
        pytest.skip("the desktop sources are not next to the backend")
    text = header.read_text()
    found = re.findall(r"ut - ([0-9.]+)\), ([0-9.]+) \}", text)
    assert found == [("0.20", "0.9"), ("0.05", "0.6"), ("0.01", "0.25")]
