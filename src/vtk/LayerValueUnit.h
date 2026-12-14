#ifndef LayerValueUnit_h
#define LayerValueUnit_h

#include <string>

/**
 * The brightness unit a layer is shown in when it is not its file's own (issue #882): the
 * values it holds are the file's times @c scale, so every reader of its pixels, its colour
 * table and its histogram sees the unit shown. Kept on the layer, so it follows the layer
 * when the list is reordered and goes with it when it is removed.
 */
struct LayerValueUnit
{
    std::string unit;      ///< as shown ("mJy/beam", "µJy/beam"); empty: the file's own
    std::string fits;      ///< as an exported BUNIT spells it ("uJy/beam")
    double scale{ 1.0 };   ///< file value x scale = value held
};

#endif
