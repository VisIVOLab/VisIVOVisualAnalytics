"""MinIP reads the voxels as they are (#981): a linear sample between a voxel and a
blank or excluded neighbour is a value of its own, drawn as a bright rim along the
edge of the footprint. MIP and Composite stay linear."""
from __future__ import annotations

import pytest

vtk = pytest.importorskip("vtkmodules.all")

from app.render_session import RenderSession


def _session():
    s = object.__new__(RenderSession)
    s._volume_mapper = vtk.vtkGPUVolumeRayCastMapper()
    s._volume_property = vtk.vtkVolumeProperty()
    s._line_mask_on = False
    return s


def test_minip_samples_nearest_and_the_others_linear():
    s = _session()
    s._apply_blend_mode_on_thread(2)
    assert s._volume_mapper.GetBlendMode() == vtk.vtkVolumeMapper.MINIMUM_INTENSITY_BLEND
    assert s._volume_property.GetInterpolationType() == vtk.VTK_NEAREST_INTERPOLATION
    s._apply_blend_mode_on_thread(0)
    assert s._volume_mapper.GetBlendMode() == vtk.vtkVolumeMapper.COMPOSITE_BLEND
    assert s._volume_property.GetInterpolationType() == vtk.VTK_LINEAR_INTERPOLATION
    s._apply_blend_mode_on_thread(2)
    s._apply_blend_mode_on_thread(1)
    assert s._volume_mapper.GetBlendMode() == vtk.vtkVolumeMapper.MAXIMUM_INTENSITY_BLEND
    assert s._volume_property.GetInterpolationType() == vtk.VTK_LINEAR_INTERPOLATION
