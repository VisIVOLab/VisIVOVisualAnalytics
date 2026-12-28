"""The Remote isosurface is one colour, the desktop's *Surface color*, at every
level (issue #1109). It took the colour map's colour at the level, which is near
black for the low levels of most maps."""
from __future__ import annotations

import io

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


def test_the_surface_is_lit_as_the_desktops_is():
    """The values of ``src/vtk/IsoSurfaceLook.h``: the headlight alone, no
    highlight, and point normals from the data's gradient (issue #1113)."""
    s = _session(0.5)
    s._iso_filter.Update()
    assert s._iso_filter.GetOutput().GetNumberOfPolys() > 0
    assert s._iso_filter.GetOutput().GetPointData().GetNormals() is not None
    prop = s._iso_actor.GetProperty()
    assert (prop.GetAmbient(), prop.GetDiffuse(), prop.GetSpecular()) == (0.0, 1.0, 0.0)


#: The mean colour of the surface below as the desktop draws it, measured and
#: pinned by ``tests/test_iso_surface_look.cpp``.
DESKTOP_SURFACE_MEAN = (163.9, 81.9, 163.9)


def _textured_blob() -> np.ndarray:
    """A blob with structure a few voxels across, as noise is: smooth and faceted
    normals light it very differently (163.9 and 183.5). The same formula as the
    desktop test's."""
    k, j, i = np.mgrid[0:48, 0:48, 0:48]
    r2 = (i - 23.5) ** 2 + (j - 23.5) ** 2 + (k - 23.5) ** 2
    return (np.exp(-r2 / 162.0)
            + 0.15 * np.sin(2.1 * i) * np.sin(2.3 * j) * np.sin(2.7 * k)).astype(np.float32)


@pytest.mark.skipif(not _can_render(), reason="needs macOS with a logged-in user, or "
                                           "VISIVO_TEST_EGL_RENDER=1 on a GPU host")
async def test_the_remote_frame_has_the_desktops_brightness(tmp_path):
    from PIL import Image
    from astropy.io import fits

    path = tmp_path / "blob.fits"
    fits.PrimaryHDU(_textured_blob()).writeto(path)
    session = RenderSession("look", str(path))
    await session.initialize()
    try:
        for command in (
                {"type": "resize", "width": 400, "height": 400},
                {"type": "set_show_outline", "visible": False},
                {"type": "set_show_axes", "visible": False},
                {"type": "set_cutting_plane", "visible": False},
                {"type": "set_cube_render_mode", "mode": "isosurface"},
                {"type": "set_threshold", "value": 0.2},
                {"type": "set_camera", "position": [23.5, 23.5, 173.5],
                 "focal_point": [23.5, 23.5, 23.5], "view_up": [0, 1, 0],
                 "view_angle": 30.0}):
            await session.apply_command(command)
        # What the view draws (bottom-up RGBA), then the JPEG sent to the client.
        drawn, _ = await session.render_rgb_frame()
        drawn = drawn[::-1, :, :3].copy()
        jpeg = np.asarray(Image.open(io.BytesIO(await session.render_frame())).convert("RGB"))
    finally:
        await session.close()
    surface = drawn.astype(int).sum(axis=2) > 40
    assert surface.sum() > 10000
    assert drawn[surface].mean(axis=0) == pytest.approx(DESKTOP_SURFACE_MEAN, abs=4.0)
    # The encoding takes nothing away: the same pixels, a level or two apart.
    assert jpeg[surface].mean(axis=0) == pytest.approx(DESKTOP_SURFACE_MEAN, abs=4.0)
