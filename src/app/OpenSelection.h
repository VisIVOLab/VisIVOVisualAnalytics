#ifndef OPENSELECTION_H
#define OPENSELECTION_H

// What File > Open does with several files picked at once (issue #577), the part
// that does not depend on any widget. Two-dimensional images become the layers
// of one window, the first one its base image; every other kind of file (a cube,
// a catalogue, a table) opens in a window of its own, as when it is picked alone.

#include <QString>
#include <QStringList>

#include <functional>

namespace visivo::openselection {

struct Split
{
    /// Images for one window: the first is the window's image, the rest its layers.
    QStringList images;
    /// Everything else, one window each, in the order picked.
    QStringList others;
};

/// Sort @p paths into those @p isImage accepts and the rest. A path picked twice
/// counts once, and an empty one not at all: a second copy would open a second
/// layer of the same file.
inline Split splitSelection(const QStringList &paths,
                            const std::function<bool(const QString &)> &isImage)
{
    Split out;
    for (const QString &path : paths) {
        if (path.isEmpty() || out.images.contains(path) || out.others.contains(path))
            continue;
        (isImage(path) ? out.images : out.others).append(path);
    }
    return out;
}

} // namespace visivo::openselection

#endif
