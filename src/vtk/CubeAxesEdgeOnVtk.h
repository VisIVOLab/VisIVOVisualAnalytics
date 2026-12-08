#ifndef CubeAxesEdgeOnVtk_h
#define CubeAxesEdgeOnVtk_h

#include "CubeAxesEdgeOn.h"

#include <array>
#include <string>

#include <vtkCamera.h>
#include <vtkCubeAxesActor.h>
#include <vtkSmartPointer.h>
#include <vtkStringArray.h>

// The VTK side of CubeAxesEdgeOn.h (kept apart so the rule itself is tested without
// VTK): leave out the axes of a vtkCubeAxesActor that the camera looks along. Shared by
// the 3-D catalogue view and the cube's 3-D WCS axes, so the two cannot treat an
// end-on axis differently.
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

/// What one axis of the box says while the view looks across it.
struct AxisFace {
    std::string title;
    /// The words along the axis, spaced end to end (the axis then needs a range of 0..4, see
    /// BoxAxisTicks.h); null leaves the numbers to the actor, from its own bounds.
    vtkSmartPointer<vtkStringArray> labels;
};

/// Show (@p shown) or leave out one axis of @p axes. An axis seen nearly end-on has its title
/// and labels foreshortened into a diagonal streak (issue #569). VTK offers no clean switch:
/// an axis switched off alone keeps its title and numbers, and VTK 9.6 draws no numbers on an
/// axis whose label visibility was switched off and on again. So the axis is blanked (no
/// title, empty labels, no ticks) and given its whole face back afterwards.
/// The actor rebuilds its labels only when its range changes: an axis with custom labels, or
/// a blanked one, takes 0..@p rangeTop (a value the caller changes whenever the labels may
/// have changed); an axis with the actor's own numbers takes its range from the bounds.
/// Minor ticks are not touched: a box that draws none must not get them back.
inline void setAxisFace(vtkCubeAxesActor *axes, int axis, bool shown, const AxisFace &face,
                        double rangeTop)
{
    vtkSmartPointer<vtkStringArray> labels = face.labels;
    std::string title = face.title;
    if (!shown) {
        const vtkIdType count = labels ? labels->GetNumberOfValues() : 5;
        labels = vtkSmartPointer<vtkStringArray>::New();
        for (vtkIdType i = 0; i < count; ++i)
            labels->InsertNextValue(std::string());
        title = " ";
    }
    const bool custom = labels != nullptr;
    const double lo = custom ? 0.0 : VTK_DOUBLE_MAX;
    const double hi = custom ? rangeTop : VTK_DOUBLE_MAX;
    axes->SetAxisLabels(axis, labels);
    switch (axis) {
    case 0:
        axes->SetXTitle(title.c_str());
        axes->SetXAxisRange(lo, hi);
        axes->SetXAxisVisibility(shown);
        axes->SetXAxisTickVisibility(shown);
        break;
    case 1:
        axes->SetYTitle(title.c_str());
        axes->SetYAxisRange(lo, hi);
        axes->SetYAxisVisibility(shown);
        axes->SetYAxisTickVisibility(shown);
        break;
    default:
        axes->SetZTitle(title.c_str());
        axes->SetZAxisRange(lo, hi);
        axes->SetZAxisVisibility(shown);
        axes->SetZAxisTickVisibility(shown);
        break;
    }
}

}  // namespace CubeAxesEdgeOn

#endif // CubeAxesEdgeOnVtk_h
