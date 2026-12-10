"""The remote 3-D view frames the box inside the part of the pane the user can see.

The camera rules (app/render_session/_framing.py) are the twin of the desktop's
src/gui/CameraFraming.h; they run here on a fake camera, with no VTK and no GPU, and the
session's use of them is checked through the ``resize`` command on a stand-in session.
The four reference numbers are the ones tests/test_camera_framing.cpp asserts.
"""
from __future__ import annotations

import math

import pytest

from app.render_session._framing import (
    ViewShape,
    distance_factor,
    fit_distance,
    parallel_scale_factor,
    reframe_camera,
    shape_of,
    window_center_y,
)

ANGLE = 30.0


class FakeCamera:
    """The part of vtkCamera the framing rules use."""

    def __init__(self, position=(0.0, 0.0, 10.0), parallel=False, scale=5.0):
        self.position = tuple(position)
        self.focal = (0.0, 0.0, 0.0)
        self.parallel = parallel
        self.scale = scale
        self.centre = (0.0, 0.0)

    def GetWindowCenter(self):
        return self.centre

    def SetWindowCenter(self, x, y):
        self.centre = (x, y)

    def GetParallelProjection(self):
        return self.parallel

    def GetParallelScale(self):
        return self.scale

    def SetParallelScale(self, v):
        self.scale = v

    def GetViewAngle(self):
        return ANGLE

    def GetPosition(self):
        return self.position

    def SetPosition(self, x, y, z):
        self.position = (x, y, z)

    def GetFocalPoint(self):
        return self.focal


def test_the_numbers_match_the_desktops_twin():
    assert fit_distance(1.0, ANGLE, ViewShape(2.4, 0.25)) == pytest.approx(5.075554175374001)
    assert fit_distance(1.0, ANGLE, ViewShape(0.6, 0.25)) == pytest.approx(6.29995662028176)
    assert distance_factor(ANGLE, ViewShape(2.4, 0.0), ViewShape(2.4, 0.25)) == \
        pytest.approx(1.313650085036411)
    assert distance_factor(ANGLE, ViewShape(2.4, 0.0), ViewShape(0.6, 0.1)) == \
        pytest.approx(1.630548756648629)


def test_no_strip_is_the_aspect_only_rule():
    assert fit_distance(1.0, ANGLE, ViewShape(2.0, 0.0)) == pytest.approx(
        1.0 / math.sin(math.radians(ANGLE) / 2))
    assert distance_factor(ANGLE, ViewShape(2.0, 0.0), ViewShape(1.2, 0.0)) == pytest.approx(1.0)
    assert distance_factor(ANGLE, ViewShape(2.4, 0.0), ViewShape(0.6, 0.0)) > 1.0


def test_shape_of_turns_pixels_into_a_shape():
    s = shape_of(800, 200, 48)
    assert s.aspect == pytest.approx(4.0)
    assert s.bottom_fraction == pytest.approx(0.24)
    assert shape_of(800, 100, 5000).bottom_fraction == 0.6
    assert shape_of(0, 100, 10) == ViewShape()


def test_the_box_clears_the_strip_in_a_short_pane():
    # Stacked panes: 800 x 200 px with a 48 px slider over the bottom.
    whole, pane = ViewShape(4.0, 0.0), shape_of(800, 200, 48)
    cam = FakeCamera(position=(0.0, 0.0, fit_distance(500.0, ANGLE, whole)))
    assert reframe_camera(cam, whole, pane)
    distance = cam.position[2]
    assert distance == pytest.approx(fit_distance(500.0, ANGLE, pane))
    # The sphere's lower edge, in half-heights of the pane (+1 top), after the picture moved up.
    half = math.tan(math.radians(ANGLE) / 2)
    edge = -cam.centre[1] - math.tan(math.asin(500.0 / distance)) / half
    assert edge >= -1.0 + 2.0 * pane.bottom_fraction - 1e-9


def test_a_round_trip_and_the_users_zoom_survive():
    a, b = shape_of(800, 200, 48), shape_of(400, 700, 48)
    cam = FakeCamera(position=(0.0, 0.0, 0.4 * fit_distance(500.0, ANGLE, a)))
    reframe_camera(cam, a, b)
    assert cam.position[2] / fit_distance(500.0, ANGLE, b) == pytest.approx(0.4)
    reframe_camera(cam, b, a)
    assert cam.position[2] == pytest.approx(0.4 * fit_distance(500.0, ANGLE, a))


def test_the_direction_is_kept():
    cam = FakeCamera(position=(3.0, 4.0, 12.0))
    reframe_camera(cam, ViewShape(2.0, 0.0), ViewShape(0.5, 0.2))
    direction = [p / cam.position[2] for p in cam.position]
    assert direction == pytest.approx([3.0 / 12.0, 4.0 / 12.0, 1.0])


def test_the_strip_moves_the_picture_up():
    # VTK moves the picture down for a positive window centre.
    assert window_center_y(ViewShape(2.0, 0.0)) == 0.0
    assert window_center_y(ViewShape(2.0, 0.25)) == -0.25


def test_parallel_projection_follows_the_same_rule():
    cam = FakeCamera(parallel=True, scale=5.0)
    assert reframe_camera(cam, ViewShape(2.4, 0.0), ViewShape(2.4, 0.25))
    assert cam.scale == pytest.approx(5.0 * parallel_scale_factor(
        ViewShape(2.4, 0.0), ViewShape(2.4, 0.25)))
    assert cam.scale == pytest.approx(5.0 * 4.0 / 3.0)


def test_an_unchanged_shape_moves_nothing():
    cam = FakeCamera()
    assert not reframe_camera(cam, ViewShape(2.0, 0.0), ViewShape(1.5, 0.0))
    assert cam.position == (0.0, 0.0, 10.0)


def test_a_sliver_does_not_send_the_camera_to_infinity():
    assert math.isfinite(distance_factor(ANGLE, ViewShape(2.0, 0.0), shape_of(1, 1e6)))


class _Window:
    def __init__(self, w, h):
        self.size = (w, h)

    def GetSize(self):
        return self.size

    def SetSize(self, w, h):
        self.size = (w, h)


class _Renderer:
    def __init__(self, cam):
        self.cam = cam
        self.clipping_resets = 0

    def GetActiveCamera(self):
        return self.cam

    def ResetCameraClippingRange(self):
        self.clipping_resets += 1


def _session():
    """A PipelineMixin on a stand-in: the resize command and the refit after a fit."""
    from app.render_session._common import SessionViewState
    from app.render_session._pipeline import PipelineMixin

    class S(PipelineMixin):
        session_id = "t"

        def mark_dirty(self):
            self.dirty = True

    s = S()
    s.view = SessionViewState(width=1024, height=768)
    s.view.interactive = False
    s._lod_prev_size = None
    s._pane_shape = None
    s._framed_shape = None
    s._render_window = _Window(1024, 768)
    s._renderer = _Renderer(FakeCamera(position=(0.0, 0.0, fit_distance(500.0, ANGLE, shape_of(1024, 768)))))
    s.dirty = False
    return s


def test_a_resize_command_refits_the_camera_to_the_visible_pane():
    s = _session()
    s._after_camera_fit_on_thread()          # the first fit: nothing known of the pane yet
    assert s._renderer.cam.centre == (0.0, 0.0)
    s._apply_command_on_thread({"type": "resize", "width": 800, "height": 200, "bottom_inset": 48})
    pane = shape_of(800, 200, 48)
    assert s._render_window.size == (800, 200)
    assert s._renderer.cam.centre[1] == pytest.approx(-0.24)
    assert s._renderer.cam.position[2] == pytest.approx(fit_distance(500.0, ANGLE, pane))
    assert s._renderer.clipping_resets >= 1 and s.dirty
    # The same size again is not a move.
    before = s._renderer.cam.position
    s._apply_command_on_thread({"type": "resize", "width": 800, "height": 200, "bottom_inset": 48})
    assert s._renderer.cam.position == before


def test_a_fit_after_the_resize_goes_back_into_the_visible_pane():
    # reset / camera_preset fit the whole window again: the strip is allowed for afterwards.
    s = _session()
    s._after_camera_fit_on_thread()
    s._pane_shape = shape_of(800, 200, 48)
    s._render_window.SetSize(800, 200)
    s._renderer.cam.position = (0.0, 0.0, fit_distance(500.0, ANGLE, shape_of(800, 200)))
    s._after_camera_fit_on_thread()
    assert s._renderer.cam.position[2] == pytest.approx(
        fit_distance(500.0, ANGLE, shape_of(800, 200, 48)))
    assert s._framed_shape == s._pane_shape


def test_the_cameras_answer_reports_the_window_centre_for_picking():
    # The client's pick on the cutting plane unprojects through the camera it is told of:
    # the picture moved up by the strip has to be part of that answer.
    from app.render_session import RenderSession

    class Cam(FakeCamera):
        def GetViewUp(self):
            return (0.0, 1.0, 0.0)

    class Holder:
        _renderer = _Renderer(Cam())

    Holder._renderer.cam.SetWindowCenter(0.0, -0.24)
    answer = RenderSession._camera_on_thread(Holder())
    assert answer["window_center_y"] == pytest.approx(-0.24)
