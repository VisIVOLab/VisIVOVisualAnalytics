#ifndef LayerCardRoles_h
#define LayerCardRoles_h

// LayerCardRoles.h
// What a layer card (LayerCardDelegate) asks its model for, besides the name
// and the visibility tick. The image window's LayerListModel and the cube
// window's FieldCardModel both answer these, so the one delegate draws both:
// the cards are the same widget, only the rows differ.

#include <Qt>

namespace visivo::layercard {

enum Role {
    /// bool: the layer is in the set Blend acts on. A model that does not answer
    /// it (an invalid QVariant) has no Blend tick on its cards.
    BlendTick = Qt::UserRole + 1,
    ColourMap,   ///< QString: the colour map's name (its gradient is the card's strip)
    Scale,       ///< int: the LutScale::Mode of the stretch
    Opacity,     ///< double in [0, 1]
    Tag,         ///< QString: a word at the right of the first row ("base"), or empty
    Removable,   ///< bool: the card carries a remove button (x) at the right of the first row
};

}   // namespace visivo::layercard

#endif   // LayerCardRoles_h
