#ifndef LutPanelTarget_h
#define LutPanelTarget_h

// What the cube window's colour map panel edits, decided from the active pane.
// Pure, so the rule can be tested without a window.

namespace visivo {

enum class LutPanelTarget { None, Slice, Volume, Pane };

// The kind of view the active pane holds, as far as the colour map is concerned.
enum class LutPaneKind { Other, Slice2D, View3D, ImageProduct };

// @p want is what an Edit button asked for, valid while @p wantPane is still the
// active pane; otherwise the panel follows the pane: a product pane edits its
// own colour map, the slice (or moment) its shared one, the 3-D view the volume,
// and anything else (a spectrum, an empty pane) has none.
inline LutPanelTarget resolveLutPanelTarget(LutPanelTarget want, int wantPane, int activePane,
                                            LutPaneKind kind)
{
    if (want != LutPanelTarget::None && wantPane == activePane)
        return want;
    switch (kind) {
    case LutPaneKind::ImageProduct:
        return LutPanelTarget::Pane;
    case LutPaneKind::Slice2D:
        return LutPanelTarget::Slice;
    case LutPaneKind::View3D:
        return LutPanelTarget::Volume;
    case LutPaneKind::Other:
        break;
    }
    return LutPanelTarget::None;
}

} // namespace visivo

#endif
