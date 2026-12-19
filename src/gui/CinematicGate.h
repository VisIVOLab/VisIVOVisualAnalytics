#pragma once

// CinematicGate.h
// Where "Cinematic lighting" of the 3-D cube acts, and what its checkbox says (issue #1002).
//
// Shading and ambient occlusion are Composite concepts: a MIP / MinIP ray has no
// surface. Measured offscreen on vtkGPUVolumeRayCastMapper, the screen-space occlusion
// pass (VTK's volume SSAO) leaves nothing on screen in MIP and MinIP, while Composite
// and the isosurface keep their picture. So the lighting is applied only where it
// acts; the user's choice is kept and comes back when the view does.
//
// No widgets, so it can be tested.

#include <QString>

namespace visivo::cinematic {

struct Gate
{
    bool enabled = true;   ///< the checkbox can be used, and the lighting is applied when it is on
    QString tooltip;
};

/// The volume's blend modes (the combo's entries): 0 Composite, 1 MIP, 2 MinIP.
constexpr int kCompositeBlend = 0;

/// @p isosurface the 3-D pane shows the isosurface (it has its own lighting, so only the
/// occlusion shows; the blend mode of the hidden volume does not matter). @p remote the
/// view on screen is the backend's (drawn on this machine only). @p blendMode the volume's.
inline Gate gate(bool isosurface, bool remote, int blendMode)
{
    Gate g;
    if (remote) {
        g.enabled = false;
        g.tooltip = QStringLiteral("Drawn on this machine only: switch the 3-D view to Local "
                                   "(View \u25B8 Rendering) to light it.");
        return g;
    }
    if (isosurface) {
        g.tooltip = QStringLiteral("Darkens the creases and hollows of the surface (ambient "
                                   "occlusion). Most visible on large folded surfaces, barely "
                                   "on small isolated blobs.");
        return g;
    }
    if (blendMode != kCompositeBlend) {
        g.enabled = false;
        g.tooltip = QStringLiteral("Acts in Composite only");
        return g;
    }
    g.tooltip = QStringLiteral("Lights the volume from its own gradients and darkens its creases "
                               "(ambient occlusion): the 3-D shape reads better in a figure or a "
                               "talk. Colours, threshold and colour bar keep their meaning.");
    return g;
}

/// Whether the lighting is drawn: the user asked for it and the view is one it acts in.
inline bool applied(bool wanted, const Gate &g)
{
    return wanted && g.enabled;
}

} // namespace visivo::cinematic
