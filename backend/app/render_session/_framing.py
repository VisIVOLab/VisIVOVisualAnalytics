"""Keeps the remote 3-D view's box inside the part of the pane the user can see.

The desktop's pane is wide and short when two panes are stacked, and its channel slider
floats over the bottom of the frame; the backend renders at the pane's size but fitted its
camera once, at the session's first size and with the whole frame in view. A box that fills
the frame then ends up under the slider, and a tall pane cuts it at the sides, because
VTK's perspective camera keeps a fixed VERTICAL view angle.

This is the twin of src/gui/CameraFraming.h (the local view's rule): the same maths, the
same numbers in the tests, applied to the backend's camera when a ``resize`` command says
the pane changed shape (``bottom_inset`` is the covered strip in pixels).

No VTK import: the camera is duck-typed, so the rules run (and are tested) without a GPU.
"""
from __future__ import annotations

import math
from dataclasses import dataclass

MIN_ASPECT = 1.0 / 50.0     # a sliver of a pane never sends the camera to infinity
MAX_ASPECT = 50.0
MAX_BOTTOM_FRACTION = 0.6   # a strip never takes most of the view


@dataclass(frozen=True)
class ViewShape:
    """What a pane shows of the 3-D view: its aspect (width / height) and the share of
    its height covered at the bottom by an overlay."""
    aspect: float = 1.0
    bottom_fraction: float = 0.0


def clamp_aspect(aspect: float) -> float:
    return min(MAX_ASPECT, max(MIN_ASPECT, aspect))


def clamp_fraction(fraction: float) -> float:
    return min(MAX_BOTTOM_FRACTION, max(0.0, fraction))


def shape_of(width: float, height: float, bottom_inset: float = 0.0) -> ViewShape:
    """The shape of a pane ``width`` x ``height`` px with ``bottom_inset`` px covered."""
    if not (width > 0 and height > 0):
        return ViewShape()
    return ViewShape(clamp_aspect(width / height), clamp_fraction(bottom_inset / height))


def fit_distance(radius: float, view_angle_deg: float, shape: ViewShape) -> float:
    """Distance from the centre at which a sphere of ``radius`` fits the visible part of the
    pane: the vertical half-angle shrinks with the covered strip, the horizontal one is the
    pane's own."""
    half = math.tan(math.radians(min(179.0, max(1e-3, view_angle_deg))) / 2.0)
    vertical = half * (1.0 - clamp_fraction(shape.bottom_fraction))
    horizontal = half * clamp_aspect(shape.aspect)
    return radius / max(1e-6, math.sin(math.atan(min(vertical, horizontal))))


def distance_factor(view_angle_deg: float, old: ViewShape, new: ViewShape) -> float:
    """Factor for the camera distance when the pane goes from ``old`` to ``new``: the box
    keeps its place relative to the fitted one, so the user's zoom survives."""
    return fit_distance(1.0, view_angle_deg, new) / fit_distance(1.0, view_angle_deg, old)


def parallel_scale_factor(old: ViewShape, new: ViewShape) -> float:
    """The same for a parallel projection (the scale is half the whole pane's height)."""
    def need(s: ViewShape) -> float:
        return max(1.0 / (1.0 - clamp_fraction(s.bottom_fraction)),
                   1.0 / clamp_aspect(s.aspect))
    return need(new) / need(old)


def window_center_y(shape: ViewShape) -> float:
    """The camera's vertical window centre that puts the middle of the visible part on the
    camera axis. VTK moves the picture DOWN for a positive value, so the strip at the
    bottom asks for a negative one."""
    return -clamp_fraction(shape.bottom_fraction)


def reframe_camera(cam, old: ViewShape, new: ViewShape) -> bool:
    """Moves ``cam`` (a vtkCamera) from the framing of ``old`` to that of ``new``, keeping
    its direction and relative zoom, and puts the visible part's middle on its axis.
    Returns whether anything changed."""
    moved = False
    centre = cam.GetWindowCenter()
    target = window_center_y(new)
    if abs(centre[1] - target) > 1e-12:
        cam.SetWindowCenter(centre[0], target)
        moved = True
    if cam.GetParallelProjection():
        factor = parallel_scale_factor(old, new)
        if abs(factor - 1.0) > 1e-12:
            cam.SetParallelScale(cam.GetParallelScale() * factor)
            moved = True
    else:
        factor = distance_factor(cam.GetViewAngle(), old, new)
        if abs(factor - 1.0) > 1e-12:
            position = cam.GetPosition()
            focal = cam.GetFocalPoint()
            cam.SetPosition(*(f + (p - f) * factor for p, f in zip(position, focal)))
            moved = True
    return moved
