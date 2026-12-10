#ifndef LutPanelTarget_h
#define LutPanelTarget_h

// What the cube window's colour map panel edits, decided from the active pane.
// Pure, so the rule can be tested without a window.

#include <string>

namespace visivo {

// Field is one field added to a simulation view (Add Field): the card selected in the
// FIELDS list asks for it (never the pane's own choice), and it holds while that pane is
// the active one.
enum class LutPanelTarget { None, Slice, Volume, Pane, Field };

// The kind of view the active pane holds, as far as the colour map is concerned.
enum class LutPaneKind { Other, Slice2D, View3D, ImageProduct };

// A pane as the request saw it: its slot, and what the slot shows (the kind of
// view and, for a product, which one). A slot refilled with another view is a
// different pane for this purpose.
struct LutPaneId
{
    int slot = -1;
    int view = 0;           // the window's own view kind, opaque here
    std::string product;

    bool operator==(const LutPaneId &o) const
    {
        return slot == o.slot && view == o.view && product == o.product;
    }
    bool operator!=(const LutPaneId &o) const { return !(*this == o); }
};

// @p want is what an Edit button asked for, valid while @p wantPane is still the
// active pane, showing the same thing; otherwise the panel follows the pane: a product pane edits its
// own colour map, the slice (or moment) its shared one, the 3-D view the volume,
// and anything else (a spectrum, an empty pane) has none.
inline LutPanelTarget resolveLutPanelTarget(LutPanelTarget want, const LutPaneId &wantPane,
                                            const LutPaneId &activePane, LutPaneKind kind)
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
