#ifndef CubeAxesEdgeOnVtk_h
#define CubeAxesEdgeOnVtk_h

#include "CubeAxesEdgeOn.h"

#include <array>

#include <vtkCamera.h>
#include <vtkCubeAxesActor.h>

// The VTK side of CubeAxesEdgeOn.h (kept apart so the rule itself is tested without
// VTK): leave out the axes of a vtkCubeAxesActor that `camera` looks along. Shared by
// the 3-D catalogue view and the cube's 3-D WCS axes, which both call it before a render
// (`minorTicks` false for a box that draws none: switching the axis back on must not turn
// them on).
namespace CubeAxesEdgeOn {

/// Which axes of the box @p axes the @p camera sees across (not end-on): those carry a
/// readable title and labels.
inline std::array<bool, 3> shownAxes(vtkCubeAxesActor *axes, vtkCamera *camera)
{
    const double *bounds = axes->GetBounds();
    const double middle[3] = { 0.5 * (bounds[0] + bounds[1]), 0.5 * (bounds[2] + bounds[3]),
                               0.5 * (bounds[4] + bounds[5]) };
    // A parallel view looks along its direction of projection, a perspective
    // one from the eye at the middle of the box.
    const auto sines = axisSines(camera->GetPosition(),
                                 camera->GetParallelProjection() ? camera->GetFocalPoint() : middle);
    return { readable(sines[0]), readable(sines[1]), readable(sines[2]) };
}

inline void hideEdgeOnAxes(vtkCubeAxesActor *axes, vtkCamera *camera, bool minorTicks = true)
{
    if (!axes || !camera)
        return;
    // An axis seen nearly end-on has its title and labels foreshortened into a
    // diagonal streak (issue #569): leave it out while the view looks along it.
    // The setters change nothing when the value stays, so a render with no
    // camera change modifies nothing.
    const std::array<bool, 3> shown = shownAxes(axes, camera);
    // VTK 9.6: switching an axis' labels off and on again leaves them undrawn (its title and
    // ticks return, the numbers do not). The cube's 3-D WCS axes therefore do not use this:
    // they blank the labels instead (vtkWindowCube::refresh3dWcsAxes).
    // The axis switch alone leaves the title and labels of a near end-on axis
    // drawn; the labels switch takes the title with it.
    axes->SetXAxisVisibility(shown[0]);
    axes->SetXAxisLabelVisibility(shown[0]);
    axes->SetXAxisTickVisibility(shown[0]);
    axes->SetXAxisMinorTickVisibility(shown[0] && minorTicks);
    axes->SetYAxisVisibility(shown[1]);
    axes->SetYAxisLabelVisibility(shown[1]);
    axes->SetYAxisTickVisibility(shown[1]);
    axes->SetYAxisMinorTickVisibility(shown[1] && minorTicks);
    axes->SetZAxisVisibility(shown[2]);
    axes->SetZAxisLabelVisibility(shown[2]);
    axes->SetZAxisTickVisibility(shown[2]);
    axes->SetZAxisMinorTickVisibility(shown[2] && minorTicks);
}

}  // namespace CubeAxesEdgeOn

#endif // CubeAxesEdgeOnVtk_h
