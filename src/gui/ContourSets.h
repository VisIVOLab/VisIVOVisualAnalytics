#ifndef ContourSets_h
#define ContourSets_h

// ContourSets.h
// Which contour sets an image window can edit, with no widget and no VTK so that
// it can be unit-tested (issue #578). Every loaded image layer can have a set of
// contours of its own, besides the sets of other FITS files, and the contour
// panel's "Contours of" box lists them all: a layer without a set yet is still
// listed, so that a set can be started from it. The layers are known by their
// identity (the address of their actor), never by their row: rows move when a
// layer above is removed or the list is reordered.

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
    enum class Kind { Layer, File };
    Kind kind{ Kind::Layer };
    int layerRow{ -1 };        ///< Layer: the layer's row in the layer list
    int setIndex{ -1 };        ///< into the sets; -1 when the layer has no set yet
    bool master{ false };      ///< the window's own set (not in the sets)
    const void *key{ nullptr };   ///< what it stands for: the layer, or the file's set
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

}   // namespace visivo::contours

#endif   // ContourSets_h
