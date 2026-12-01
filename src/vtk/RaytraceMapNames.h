#ifndef RaytraceMapNames_h
#define RaytraceMapNames_h

// The colour maps the ray-traced volume's Map combo offers. The backend draws
// the volume (render_session/_common.py) and resolves each name to a
// matplotlib colormap: only names it resolves belong here (the backend's
// test_raytrace_maps.py reads this list and checks them). So this is not simply
// every name of the ColorMaps registry: Run1, TenStep and the like have no
// matplotlib twin and would be drawn as Inferno.
//
// Plain data, no VTK: the tests read it directly.

#include <string_view>

namespace RaytraceMapNames {

inline constexpr std::string_view kNames[] = {
    "Inferno", "Magma", "Plasma", "Viridis", "Cividis", "Glow", "Temperature", "Coolwarm", "Gray",
    // The single-hue maps (SequentialColorTables), each with its reverse.
    "Purples", "Purples_r", "Blues", "Blues_r", "Greens", "Greens_r", "Reds", "Reds_r",
    "Greys", "Greys_r", "Oranges", "Oranges_r",
};

} // namespace RaytraceMapNames

#endif
