"""The Remote isosurface is one colour, the desktop's *Surface color*, at every
level (issue #1109). It took the colour map's colour at the level, which is near
black for the low levels of most maps."""
from __future__ import annotations

import numpy as np
import pytest

vtk = pytest.importorskip("vtk")

from app.render_session import RenderSession  # noqa: E402
from app.render_session._common import (  # noqa: E402
    ISO_SURFACE_COLOR,
    SessionViewState,
    parse_hex_color,
)
from tests.test_render_stereo import _can_render  # noqa: E402

N = 32


def _session(level: float):
    """A session with a real isosurface of a blob that peaks at 1, at ``level``."""
    from vtk.util.numpy_support import numpy_to_vtk

    z, y, x = np.mgrid[0:N, 0:N, 0:N] - (N - 1) / 2
    cube = np.exp(-(x * x + y * y + z * z) / (2 * 5.0 ** 2)).astype(np.float32)
    image = vtk.vtkImageData()
    image.SetDimensions(N, N, N)
    image.GetPointData().SetScalars(numpy_to_vtk(cube.ravel(), deep=True))

    s = object.__new__(RenderSession)
    s.session_id, s.view = "t", SessionViewState(cube_render_mode="isosurface")
    s._image_data, s._renderer = image, vtk.vtkRenderer()
    s._threshold_or_vmin = lambda: level
    s._apply_cube_render_mode_on_thread = lambda mode: None
    s.request_idr = lambda: None
    s._build_isosurface_on_thread()
    return s


def test_the_surface_is_one_colour_and_not_the_maps_at_its_level():
    s = _session(0.02)
    assert not s._iso_mapper.GetScalarVisibility()
    assert s._iso_actor.GetProperty().GetColor() == ISO_SURFACE_COLOR == (1.0, 0.5, 1.0)


def test_the_client_picks_the_surface_colour():
    s = _session(0.5)
    s._apply_command_on_thread({"type": "set_iso_color", "color": "#00ff80"})
    assert s._iso_actor.GetProperty().GetColor() == pytest.approx((0.0, 1.0, 128 / 255))
    s._apply_command_on_thread({"type": "set_iso_color", "color": "green"})
    assert s._iso_actor.GetProperty().GetColor() == pytest.approx((0.0, 1.0, 128 / 255))


@pytest.mark.parametrize("text", [None, 5, "", "#fff", "#gg0000", "#-10000", "0000000"])
def test_only_rrggbb_is_a_colour(text):
    assert parse_hex_color(text) is None


@pytest.mark.skipif(not _can_render(), reason="needs macOS with a logged-in user, or "
                                           "VISIVO_TEST_EGL_RENDER=1 on a GPU host")
def test_a_low_level_is_drawn_lit_and_bright():
    """The pixel at the middle of the surface, which faces the headlight."""
    from vtk.util.numpy_support import vtk_to_numpy

    s = _session(0.02)
    window = vtk.vtkRenderWindow()
    window.SetOffScreenRendering(1)
    window.SetSize(101, 101)
    window.AddRenderer(s._renderer)
    s._renderer.ResetCamera()
    window.Render()
    grab = vtk.vtkWindowToImageFilter()
    grab.SetInput(window)
    grab.Update()
    rgb = vtk_to_numpy(grab.GetOutput().GetPointData().GetScalars()).reshape(101, 101, -1)
    r, g, b = (int(c) for c in rgb[50, 50, :3])
    window.Finalize()
    assert r > 180 and b > 180 and 0.35 * r < g < 0.65 * r, (r, g, b)
