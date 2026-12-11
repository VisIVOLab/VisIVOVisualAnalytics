#pragma once

// RenderBackground.h
// The ground each 3-D page is drawn on, in one place (#846): the local renderers take their
// background from here, and the colour-bar plate that stands over a page is painted in the same
// colour, so a plate never differs from the picture beside it. Pure (no Qt, no VTK).

#include <array>

namespace visivo::renderbg {

using Rgb = std::array<double, 3>;

/// Which page of a 3-D view is on screen.
enum class Page { Local, Streamed, Raytraced };

/// The cube window's local renderer. The backend's cube session draws on the same ground
/// (`background_rgb` in render_session/_common.py), #000004: scientific colour maps need black.
inline constexpr Rgb kCube{ 0.0, 0.0, 0.0157 };
/// The particle window's local renderer.
inline constexpr Rgb kParticleLocal{ 0.06, 0.06, 0.12 };
/// The particle window's streamed session. The desktop client never sends a background, so it
/// has the backend's default, "Dark" in render_session/points.py `_BACKGROUNDS`.
inline constexpr Rgb kParticleStreamed{ 0.06, 0.06, 0.10 };
/// The ray-traced pages' picture ground (RaytraceViewport).
inline constexpr Rgb kRaytraced{ 0.0, 0.0, 0.0 };

inline constexpr Rgb cube(Page page)
{
    return page == Page::Raytraced ? kRaytraced : kCube;
}

inline constexpr Rgb particle(Page page)
{
    switch (page) {
    case Page::Raytraced:
        return kRaytraced;
    case Page::Streamed:
        return kParticleStreamed;
    case Page::Local:
        break;
    }
    return kParticleLocal;
}

}   // namespace visivo::renderbg
