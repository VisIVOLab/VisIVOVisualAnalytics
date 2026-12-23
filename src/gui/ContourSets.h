#ifndef ContourSets_h
#define ContourSets_h

// ContourSets.h
// Which contour sets a window can edit, with no widget and no VTK so that it can
// be unit-tested (issues #578, #681). The "Contours of" box of the shared
// contour block (ContourToolBlock) lists them for every viewer:
//  - image window: every loaded image layer can have a set of its own, besides
//    the sets of other FITS files; a layer without a set yet is still listed, so
//    that a set can be started from it. The layers are known by their identity
//    (the address of their actor), never by their row: rows move when a layer
//    above is removed or the list is reordered;
//  - cube window: the 2-D slice, every 2-D product (a moment map...) a pane
//    shows or has a set for, every map added from another file, and the PV
//    diagram while it is there. Products, added maps and the PV diagram are
//    known by their product id.
// A viewer with another kind of source adds one more
// Target::Kind and one list builder here; the block and the settings panel do
// not change.

#include <QString>
#include <QVector>

#include <algorithm>

namespace visivo::contours {

/// A loaded image layer, as the layer list has it.
struct LayerInfo
{
    const void *key{ nullptr };   ///< the layer's identity (its actor)
    QString name;
    bool master{ false };         ///< "This image": its set is the window's own
};

/// A set of contours that exists, other than the master layer's own.
struct SetInfo
{
    bool fromLayer{ false };           ///< drawn from an image layer, not from a FITS file
    const void *layerKey{ nullptr };   ///< that layer's identity; null once the layer is gone
    const void *setKey{ nullptr };     ///< the set's own identity (its ContourLayer)
    QString label;
    bool visible{ true };
};

/// One line of the "Contours of" box.
struct Target
{
    /// Layer / File: image window. Slice / Product / AddedMap / Pv: cube window.
    enum class Kind { Layer, File, Slice, Product, AddedMap, Pv };
    Kind kind{ Kind::Layer };
    int layerRow{ -1 };        ///< Layer: the layer's row in the layer list
    int setIndex{ -1 };        ///< into the sets; -1 when the layer has no set yet
    bool master{ false };      ///< the window's own set (not in the sets): the image, the slice
    const void *key{ nullptr };   ///< what it stands for: the layer, or the file's set
    QString id;                ///< Product / AddedMap / Pv: the product id (a source known by name, not address)
    bool hasSet{ false };
    bool visible{ false };
    QString label;             ///< what the box shows
    QString name;              ///< the layer's or file's name alone
};

/// The index of the set drawn from @p key, or -1.
inline int setOfLayer(const QVector<SetInfo> &sets, const void *key)
{
    if (!key)
        return -1;
    for (int i = 0; i < sets.size(); ++i)
        if (sets.at(i).fromLayer && sets.at(i).layerKey == key)
            return i;
    return -1;
}

/// The lines of the box: every layer in list order (the master as "This image"),
/// then the sets of files. A set that exists but is hidden says so. The master's
/// own set exists once it was started (@p masterHasSet); @p masterVisible says
/// whether it is shown.
inline QVector<Target> contourTargets(const QVector<LayerInfo> &layers,
                                      const QVector<SetInfo> &sets, bool masterHasSet,
                                      bool masterVisible)
{
    QVector<Target> out;
    const auto labelled = [](const QString &name, bool hasSet, bool visible) {
        return hasSet && !visible ? name + QStringLiteral(" (hidden)") : name;
    };
    for (int row = 0; row < layers.size(); ++row) {
        const LayerInfo &layer = layers.at(row);
        Target t;
        t.layerRow = row;
        t.key = layer.key;
        t.master = layer.master;
        t.name = layer.master ? QStringLiteral("This image") : layer.name;
        if (layer.master) {
            t.hasSet = masterHasSet;
            t.visible = masterVisible;
        } else {
            t.setIndex = setOfLayer(sets, layer.key);
            t.hasSet = t.setIndex >= 0;
            t.visible = t.hasSet && sets.at(t.setIndex).visible;
        }
        t.label = labelled(t.name, t.hasSet, t.visible);
        out.append(t);
    }
    for (int i = 0; i < sets.size(); ++i) {
        if (sets.at(i).fromLayer)
            continue;
        Target t;
        t.kind = Target::Kind::File;
        t.setIndex = i;
        t.key = sets.at(i).setKey;
        t.hasSet = true;
        t.visible = sets.at(i).visible;
        t.name = sets.at(i).label;
        t.label = labelled(t.name, true, t.visible);
        out.append(t);
    }
    return out;
}

/// The line of the box for layer @p row, or -1.
inline int targetOfLayerRow(const QVector<Target> &targets, int row)
{
    for (int i = 0; i < targets.size(); ++i)
        if (targets.at(i).kind == Target::Kind::Layer && targets.at(i).layerRow == row)
            return i;
    return -1;
}

/// The sets drawn from a layer that is no longer loaded (@p live holds the
/// identities of the layers that are), highest index first so that they can be
/// removed one after the other. The sets of files are never stale.
inline QVector<int> staleSets(const QVector<SetInfo> &sets, const QVector<const void *> &live)
{
    QVector<int> out;
    for (int i = sets.size() - 1; i >= 0; --i) {
        const SetInfo &set = sets.at(i);
        if (set.fromLayer && (!set.layerKey || !live.contains(set.layerKey)))
            out.append(i);
    }
    return out;
}

/// The line of the box that stands for @p key (a layer or a file's set), or -1.
inline int targetOfKey(const QVector<Target> &targets, const void *key)
{
    if (!key)
        return -1;
    for (int i = 0; i < targets.size(); ++i)
        if (targets.at(i).key == key)
            return i;
    return -1;
}

/// Where the box stands after it was rebuilt: on what it stood on (@p stayAt, -1
/// when that is gone), else on the layer the layer list has selected, else on
/// the first line.
inline int targetToShow(const QVector<Target> &targets, int stayAt, int selectedRow)
{
    if (stayAt >= 0 && stayAt < targets.size())
        return stayAt;
    if (const int selected = targetOfLayerRow(targets, selectedRow); selected >= 0)
        return selected;
    return targets.isEmpty() ? -1 : 0;
}

// ── Cube window ─────────────────────────────────────────────────────────────

/// A 2-D product the cube window can contour.
struct ProductInfo
{
    QString id;
    QString name;
    bool shown{ true };   ///< a pane shows it now (its set is drawn there only then)
};

/// The set of contours of a product.
struct ProductSetInfo
{
    QString productId;
    const void *setKey{ nullptr };   ///< the set's own identity (its ContourLayer)
    bool visible{ true };
};

/// The index of the set of product @p id, or -1.
inline int setOfProduct(const QVector<ProductSetInfo> &sets, const QString &id)
{
    if (id.isEmpty())
        return -1;
    for (int i = 0; i < sets.size(); ++i)
        if (sets.at(i).productId == id)
            return i;
    return -1;
}

/// How a source's line reads: a hidden set says so, a set whose map no pane
/// shows says that.
inline QString sourceLabel(const QString &name, bool hasSet, bool visible, bool shown)
{
    QString text = name;
    if (hasSet && !visible)
        text += QStringLiteral(" (hidden)");
    else if (hasSet && !shown)
        text += QStringLiteral(" (not on screen)");
    return text;
}

/// The line of a map of kind @p kind (Product or AddedMap), known by its id.
inline Target productTarget(Target::Kind kind, const ProductInfo &p,
                            const QVector<ProductSetInfo> &sets)
{
    Target t;
    t.kind = kind;
    t.id = p.id;
    t.name = p.name.isEmpty() ? p.id : p.name;
    t.setIndex = setOfProduct(sets, p.id);
    t.hasSet = t.setIndex >= 0;
    t.key = t.hasSet ? sets.at(t.setIndex).setKey : nullptr;
    t.visible = t.hasSet && sets.at(t.setIndex).visible;
    t.label = sourceLabel(t.name, t.hasSet, t.visible, p.shown);
    return t;
}

/// The lines of the box of the cube window: the 2-D slice first (when it is on
/// screen, or has a set), then every product in @p products, a product without
/// a set yet included. A set whose product no pane shows says so, as does a
/// hidden one.
inline QVector<Target> cubeContourTargets(bool sliceListed, bool sliceHasSet, bool sliceVisible,
                                          const QVector<ProductInfo> &products,
                                          const QVector<ProductSetInfo> &sets)
{
    QVector<Target> out;
    if (sliceListed || sliceHasSet) {
        Target t;
        t.kind = Target::Kind::Slice;
        t.master = true;
        t.name = QStringLiteral("2D Slice");
        t.hasSet = sliceHasSet;
        t.visible = sliceHasSet && sliceVisible;
        t.label = sourceLabel(t.name, t.hasSet, t.visible, true);
        out.append(t);
    }
    for (const ProductInfo &p : products)
        out.append(productTarget(Target::Kind::Product, p, sets));
    return out;
}

/// The lines of the box for the maps added from other files (a product each, on
/// the cube's sky grid), to append to the cube's lines. Every map in @p maps is
/// listed, shown in a pane or not: its lines are drawn over the slice and the
/// other maps too, so a set can be started without a pane of its own. A set
/// says when it is hidden or its map is not on screen. Sets are known by the
/// map's id, like products'.
inline QVector<Target> addedMapContourTargets(const QVector<ProductInfo> &maps,
                                              const QVector<ProductSetInfo> &sets)
{
    QVector<Target> out;
    for (const ProductInfo &m : maps)
        out.append(productTarget(Target::Kind::AddedMap, m, sets));
    return out;
}

/// The ids of the sets whose product is gone (@p live holds the ids of the
/// products that exist).
inline QVector<QString> staleProductSets(const QVector<ProductSetInfo> &sets,
                                         const QVector<QString> &live)
{
    QVector<QString> out;
    for (const ProductSetInfo &set : sets)
        if (!live.contains(set.productId))
            out.append(set.productId);
    return out;
}

/// The lines of the box for a PV diagram (the window has one per cut, #1028): none, or one. The
/// diagram is listed
/// while it is @p exists and on screen (@p shown), or has a set (@p hasSet, which
/// then says it is not on screen, as for a map). It is known by the id of its
/// product. Append the result to the cube's lines (cubeContourTargets()).
inline QVector<Target> pvContourTargets(const QString &productId, bool exists, bool shown,
                                        bool hasSet, bool visible,
                                        const QString &name = QStringLiteral("PV diagram"))
{
    QVector<Target> out;
    if (productId.isEmpty() || !exists || !(shown || hasSet))
        return out;
    Target t;
    t.kind = Target::Kind::Pv;
    t.id = productId;
    t.name = name;
    t.hasSet = hasSet;
    t.visible = hasSet && visible;
    t.label = t.name;
    if (hasSet && !visible)
        t.label += QStringLiteral(" (hidden)");
    else if (hasSet && !shown)
        t.label += QStringLiteral(" (not on screen)");
    out.append(t);
    return out;
}

/// The line of the box of product @p id (a map, a map added from a file or the PV
/// diagram), or -1.
inline int targetOfProduct(const QVector<Target> &targets, const QString &id)
{
    if (id.isEmpty())
        return -1;
    for (int i = 0; i < targets.size(); ++i)
        if ((targets.at(i).kind == Target::Kind::Product
             || targets.at(i).kind == Target::Kind::AddedMap
             || targets.at(i).kind == Target::Kind::Pv)
            && targets.at(i).id == id)
            return i;
    return -1;
}

/// The line of the box of the cube window that stands for the same source as
/// @p before (the slice, or the same product, added map or PV diagram), or -1.
inline int cubeTargetOfSource(const QVector<Target> &targets, const Target &before)
{
    if (before.kind == Target::Kind::Product || before.kind == Target::Kind::AddedMap
        || before.kind == Target::Kind::Pv)
        return targetOfProduct(targets, before.id);
    for (int i = 0; i < targets.size(); ++i)
        if (targets.at(i).kind == Target::Kind::Slice && before.kind == Target::Kind::Slice)
            return i;
    return -1;
}

/// Where the cube's box stands after it was rebuilt: on what it stood on
/// (@p stayAt, -1 when that is gone), else on the product @p preferId (the
/// active pane's), else on the first line.
inline int cubeTargetToShow(const QVector<Target> &targets, int stayAt, const QString &preferId)
{
    if (stayAt >= 0 && stayAt < targets.size())
        return stayAt;
    if (const int at = targetOfProduct(targets, preferId); at >= 0)
        return at;
    return targets.isEmpty() ? -1 : 0;
}

// ── Show Contours (cube window) ─────────────────────────────────────────────

/// What a press of Show Contours does. The entry is a toggle, so a press while
/// the tool is on would always turn it off; but with the slice's set on and the
/// user working in a map pane, the press means "contours for this map too".
enum class ShowContoursPress {
    TurnOn,        ///< the tool was off: on, with what it hid and one source started
    StartSource,   ///< the tool is on; the source in use has no set shown: show its set only
    TurnOff,       ///< the tool is on and the source in use is shown (or there is none)
};

/// @p toolOn: the tool before the press. @p hasSource: a pane (or the slice)
/// whose contours can be drawn. @p sourceShown: that source's set exists and is
/// visible.
inline ShowContoursPress showContoursPress(bool toolOn, bool hasSource, bool sourceShown)
{
    if (!toolOn)
        return ShowContoursPress::TurnOn;
    return hasSource && !sourceShown ? ShowContoursPress::StartSource
                                     : ShowContoursPress::TurnOff;
}

/// A set was just removed (deleted from the box, its map closed, the PV diagram gone): does
/// Show Contours go off with it? Only when NO set exists any more (a hidden one still counts,
/// it comes back with the tool) and the box is not on another source that is waiting for its
/// first set: that block is being configured and must not close under the user's hands.
/// @p edited is the box's current line (null when the box is empty); @p removedKind/@p removedId
/// say which line the removal was.
inline bool contoursToolGoesOffAfterRemoval(int setsLeft, const Target *edited,
                                            Target::Kind removedKind, const QString &removedId)
{
    if (setsLeft > 0)
        return false;
    if (!edited)
        return true;
    const bool editedIsTheRemoved = edited->kind == removedKind && edited->id == removedId;
    return edited->hasSet || editedIsTheRemoved;
}

}   // namespace visivo::contours

#endif   // ContourSets_h
