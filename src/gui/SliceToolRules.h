#ifndef SLICE_TOOL_RULES_H
#define SLICE_TOOL_RULES_H
// SliceToolRules.h
// Two small decision tables of the cube viewer, as pure inline logic (no Qt widgets, no VTK;
// unit-tested in tests/test_slice_tool_rules.cpp).
//
// 1. WHERE a slice tool listens (#1001). Extract Spectrum and the PV path act on the 2-D slice
//    pipeline. While a moment map is the slice's background, the pane that showed the channels
//    keeps showing them (a display-only mirror) and the map sits in the slice pane; with the
//    slice on screen, a moment map in its own pane is the other candidate. Both are armed
//    targets, and a press on the one the tool is not drawing on moves the tool there.
// 2. WHERE the PV path is drawn (#1001): on the pane where it was drawn or is edited, while its
//    diagram is open; other sky maps only wear a thin line when the user asked for it.

namespace visivo::slicetool {

/// What an armed tool listens to.
enum class ToolFamily {
    None,
    /// Extract Spectrum, PV path: they act on the slice pipeline and nowhere else.
    SliceOnly,
    /// Box / Circle / Polygon / Annulus / Polyline: they also draw straight on every sky map
    /// in a pane (#355), so they need no move.
    Region,
};

/// What a pane shows, as far as the tools care.
struct PaneFacts
{
    /// The pane holds the 2-D slice view (with or without a map as its background).
    bool sliceView{ false };
    /// A product pane showing the channels while a map is the slice's background.
    bool channelMirror{ false };
    /// A product pane showing a map the slice can take as background (a moment on the
    /// slice's pixel grid).
    bool backdropCandidate{ false };
    /// A product pane showing a sky map the region tools draw on (#355).
    bool regionMap{ false };
};

/// Does the pane keep the tool's input (amber frame, cross cursor, hint)?
inline bool isArmedTarget(ToolFamily tool, const PaneFacts &pane)
{
    if (tool == ToolFamily::None)
        return false;
    if (pane.sliceView)
        return true;
    if (tool == ToolFamily::Region)
        return pane.regionMap;
    return pane.channelMirror || pane.backdropCandidate;
}

/// What a press on a pane that is not the slice pane does to the tool's surface.
enum class Retarget {
    None,
    /// The map is dropped: the slice goes back to this pane and shows the channels.
    ToChannels,
    /// This pane's map becomes the slice's background.
    ToMap,
};

inline Retarget retargetFor(ToolFamily tool, const PaneFacts &pane)
{
    if (tool != ToolFamily::SliceOnly || pane.sliceView)
        return Retarget::None;
    if (pane.channelMirror)
        return Retarget::ToChannels;
    return pane.backdropCandidate ? Retarget::ToMap : Retarget::None;
}

/// How much of the PV path one pane shows.
enum class PathLook {
    Hidden,
    /// The line only: no handles, no vertex numbers, no width edges.
    Thin,
    /// The line with what belongs to the drawing surface (band edges, numbers, and handles
    /// while editing).
    Full,
};

/// @p diagramOpen: its diagram is in a pane, or the path is being drawn / edited, or its first
/// diagram is on the way. @p drawnHere: the pane is where the path was drawn or is edited.
/// @p onAllMaps: the user's per-diagram option.
inline PathLook pathLook(bool diagramOpen, bool drawnHere, bool onAllMaps)
{
    if (!diagramOpen)
        return PathLook::Hidden;
    if (drawnHere)
        return PathLook::Full;
    return onAllMaps ? PathLook::Thin : PathLook::Hidden;
}

}   // namespace visivo::slicetool

#endif   // SLICE_TOOL_RULES_H
