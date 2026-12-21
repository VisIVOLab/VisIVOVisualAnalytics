#ifndef CatalogueOverlayPolicy_h
#define CatalogueOverlayPolicy_h

// CatalogueOverlayPolicy.h
// The small rules behind several catalogue overlays on one image (#889), kept
// apart from the window so they are unit-tested (tests/test_catalogue_overlays.cpp).
// Pure QtCore.

#include "CatalogueOverlayUtils.h"

#include <QGuiApplication>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include <vector>

namespace visivo::overlays {

/// The colours a new catalogue overlay takes in turn. The first is the orange the
/// overlay has always had. Cyan and yellow are left out: they are the colours of
/// the selection ring and of the hover, and must stay distinguishable from a layer.
inline const QStringList &cataloguePalette()
{
    static const QStringList palette{ QStringLiteral("#ff7326"), QStringLiteral("#46dc78"),
                                      QStringLiteral("#e65ae6"), QStringLiteral("#5aaaff"),
                                      QStringLiteral("#ff5a64"), QStringLiteral("#b4e633") };
    return palette;
}

/// The first palette colour that no overlay of the image uses; when all are taken
/// the palette starts over, so the n-th overlay still gets a colour.
inline QString nextCatalogueColour(const QStringList &inUse)
{
    const QStringList &palette = cataloguePalette();
    for (const QString &c : palette)
        if (!inUse.contains(c, Qt::CaseInsensitive))
            return c;
    return palette.at(inUse.size() % palette.size());
}

/// The display name of a new overlay among those on the image. Two files of the same name
/// from different folders must not take one another's place, so a clash is told apart by
/// @p qualifier (the folder), and by a number when that clashes too.
inline QString uniqueOverlayName(const QStringList &taken, const QString &name,
                                 const QString &qualifier)
{
    if (!taken.contains(name))
        return name;
    const QString qualified = qualifier.isEmpty() ? name
                                                  : QStringLiteral("%1 (%2)").arg(name, qualifier);
    if (!taken.contains(qualified))
        return qualified;
    for (int n = 2;; ++n) {
        const QString numbered = QStringLiteral("%1 #%2").arg(qualified).arg(n);
        if (!taken.contains(numbered))
            return numbered;
    }
}

/// Which outlines of an overlay are drawn (1) and which are not (0). An outline is left out
/// when its band is toggled off or when the source it belongs to is hidden (#950); the
/// sources own the runs [sourceFirst, sourceFirst + sourceCount) of the outlines.
inline std::vector<char> shownPolylines(const std::vector<int> &sourceFirst,
                                        const std::vector<int> &sourceCount,
                                        const std::vector<QString> &polylineBand,
                                        const QSet<QString> &hiddenBands,
                                        const QSet<int> &hiddenEntries, std::size_t polylineCount)
{
    std::vector<char> shown(polylineCount, 1);
    for (std::size_t p = 0; p < polylineCount && p < polylineBand.size(); ++p) {
        if (!polylineBand[p].isEmpty() && hiddenBands.contains(polylineBand[p]))
            shown[p] = 0;
    }
    for (const int source : hiddenEntries) {
        if (source < 0 || static_cast<std::size_t>(source) >= sourceFirst.size()
            || static_cast<std::size_t>(source) >= sourceCount.size())
            continue;
        for (int p = sourceFirst[static_cast<std::size_t>(source)],
                 end = p + sourceCount[static_cast<std::size_t>(source)];
             p < end; ++p) {
            if (p >= 0 && static_cast<std::size_t>(p) < polylineCount)
                shown[static_cast<std::size_t>(p)] = 0;
        }
    }
    return shown;
}

/// What a source is, for telling it again in a catalogue loaded a second time: its name, band
/// and place (the sky position when it has one, else the pixel).
inline QString entryIdentity(const CatalogueOverlayEntry &e)
{
    const bool sky = e.frame == CatalogueOverlayEntry::Frame::Sky || e.hasSkyPosition;
    return QStringLiteral("%1|%2|%3|%4").arg(e.label, e.band,
            QString::number(sky ? e.raDeg : e.pixelX, 'f', 6),
            QString::number(sky ? e.decDeg : e.pixelY, 'f', 6));
}

/// The sources of @p replacement that are the sources @p chosen names in @p previous: what a
/// hidden or picked set becomes when the same catalogue replaces its overlay (a re-query, the
/// file loaded again), or when the overlay was replaced while a menu on it was open. A source
/// that is still at the same place in the list keeps it; the others are found by identity,
/// because the order may differ. Two sources with the same identity are told apart by being
/// taken in turn, so one of two twins chosen is one of two twins found.
inline QSet<int> carryHiddenEntries(const std::vector<CatalogueOverlayEntry> &previous,
                                    const QSet<int> &chosen,
                                    const std::vector<CatalogueOverlayEntry> &replacement)
{
    QSet<int> carried;
    if (chosen.isEmpty())
        return carried;
    QHash<QString, int> wanted;   // identity -> how many of that identity are still to find
    for (const int i : chosen) {
        if (i < 0 || static_cast<std::size_t>(i) >= previous.size())
            continue;
        const QString id = entryIdentity(previous[static_cast<std::size_t>(i)]);
        if (static_cast<std::size_t>(i) < replacement.size()
            && entryIdentity(replacement[static_cast<std::size_t>(i)]) == id)
            carried.insert(i);
        else
            ++wanted[id];
    }
    for (std::size_t j = 0; j < replacement.size() && !wanted.isEmpty(); ++j) {
        if (carried.contains(static_cast<int>(j)))
            continue;
        const auto it = wanted.find(entryIdentity(replacement[j]));
        if (it == wanted.end())
            continue;
        carried.insert(static_cast<int>(j));
        if (--it.value() == 0)
            wanted.erase(it);
    }
    return carried;
}

/// How many sources @p subset (indices of @p entries) holds: the bands of one VLKB source
/// (the entries sharing a groupKey) are one source, so counts say "sources" and not rows.
inline int distinctSources(const std::vector<CatalogueOverlayEntry> &entries, const QSet<int> &subset)
{
    QSet<QString> seen;
    int n = 0;
    for (const int i : subset) {
        if (i < 0 || static_cast<std::size_t>(i) >= entries.size())
            continue;
        const QString &key = entries[static_cast<std::size_t>(i)].groupKey;
        if (key.isEmpty())
            ++n;
        else if (!seen.contains(key)) {
            seen.insert(key);
            ++n;
        }
    }
    return n;
}

inline int distinctSources(const std::vector<CatalogueOverlayEntry> &entries)
{
    QSet<QString> seen;
    int n = 0;
    for (const auto &e : entries) {
        if (e.groupKey.isEmpty())
            ++n;
        else if (!seen.contains(e.groupKey)) {
            seen.insert(e.groupKey);
            ++n;
        }
    }
    return n;
}

/// Whether the add key (Cmd on macOS, Ctrl elsewhere) went with the click being answered. The
/// interactor's key state comes with the click event itself; the application-wide state is only
/// the last one Qt saw, which a window that lost the focus while Cmd was down leaves stale and
/// turns every later click into an add (#1019). Without an interactor the application's is used.
template<class Interactor>
inline bool addKeyHeld(Interactor *interactor)
{
    return interactor ? interactor->GetControlKey() != 0
                      : QGuiApplication::keyboardModifiers().testFlag(Qt::ControlModifier);
}

/// The sources chosen together after a click on the picture. @p picked is the set held so far
/// (the ones picked with Cmd-click), @p selected the single source chosen now (-1 for none),
/// @p clicked the source under the pointer (-1 on empty sky) and @p add whether the add key
/// (Cmd, Ctrl elsewhere) was held. A plain click chooses that one source and drops the rest; a
/// plain click on empty sky clears them; with the add key the clicked source is added or, if it
/// was in, taken out, and a miss leaves the set as it is. The source chosen before the first
/// Cmd-click is the first of the set. The image and the cube window share this rule (#1019).
inline QSet<int> sourcesAfterClick(const QSet<int> &picked, int selected, int clicked, bool add)
{
    if (!add)
        return clicked >= 0 ? QSet<int>{ clicked } : QSet<int>{};
    QSet<int> set = picked;
    if (set.isEmpty() && selected >= 0)
        set.insert(selected);
    if (clicked < 0)
        return set;
    if (set.contains(clicked))
        set.remove(clicked);
    else
        set.insert(clicked);
    return set;
}

/// The sources a catalogue table tints: the ones ringed on the picture, i.e. the picked set and
/// the source chosen now (-1 for none).
inline QSet<int> tintedSources(const QSet<int> &picked, int selected)
{
    QSet<int> set = picked;
    if (selected >= 0)
        set.insert(selected);
    return set;
}

/// The source a catalogue table's selection stands for: the source already chosen while its row
/// is still selected, else the current row when it is selected, else none (-1). Cmd-click the
/// current row off and on again fires no currentRowChanged, so the choice is drawn from the
/// selection and not only from that signal (#1016). @p current is the entry of the table's
/// current row (-1 when none); @p selected the entries of the selected rows.
inline int sourceForTableSelection(int chosen, int current, const QSet<int> &selected)
{
    if (chosen >= 0 && selected.contains(chosen))
        return chosen;
    if (current >= 0 && selected.contains(current))
        return current;
    return -1;
}

/// How many sources are not drawn when @p hidden says, per entry, whether it is (by the user
/// or by a band switched off): a source is hidden when all its entries are. The same count
/// the export and the figure agree with.
inline int hiddenSourceCount(const std::vector<CatalogueOverlayEntry> &entries,
                             const std::vector<char> &hidden)
{
    QSet<int> shown;
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (i >= hidden.size() || !hidden[i])
            shown.insert(static_cast<int>(i));
    return distinctSources(entries) - distinctSources(entries, shown);
}

/// The sources the user hides when only @p keep are to be shown, of @p sourceCount: every
/// other index. The image and the cube window both answer "Show only selected" with it.
inline QSet<int> hiddenExcept(int sourceCount, const QSet<int> &keep)
{
    QSet<int> hidden;
    for (int i = 0; i < sourceCount; ++i)
        if (!keep.contains(i))
            hidden.insert(i);
    return hidden;
}

/// Whether the ring of hover or selection may be drawn on source @p index: it is a source of
/// the overlay and not one the user hid (#967). A hidden row can still be selected in the table
/// (its info shows), but a hidden source is never drawn, ring included.
inline bool canHighlight(int index, std::size_t sourceCount, const QSet<int> &hiddenEntries)
{
    return index >= 0 && static_cast<std::size_t>(index) < sourceCount
            && !hiddenEntries.contains(index);
}

/// Whether a click on a source adds it to the picked set (Cmd-click on macOS, Ctrl elsewhere) in
/// the cube window (#974): a modifier on the plain source pick, never a tool of its own. With a
/// pointer tool armed the click belongs to the tool, as it does without the modifier.
inline bool picksSeveralSources(bool controlHeld, bool pointerToolArmed)
{
    return controlHeld && !pointerToolArmed;
}

/// How many sources are hidden by the user alone (the cube window has no bands to switch
/// off): the bands of one VLKB source are one source, hidden when all its entries are.
inline int hiddenSourceCount(const std::vector<CatalogueOverlayEntry> &entries,
                             const QSet<int> &hiddenEntries)
{
    std::vector<char> hidden(entries.size(), 0);
    for (const int i : hiddenEntries)
        if (i >= 0 && static_cast<std::size_t>(i) < hidden.size())
            hidden[static_cast<std::size_t>(i)] = 1;
    return hiddenSourceCount(entries, hidden);
}

/// The sources that get a label on the cube's slice: those with some text that are not
/// hidden (#967), the first @p maxLabels of them in file order.
inline std::vector<int> labelledSources(const QStringList &labels, const QSet<int> &hiddenEntries,
                                        std::size_t sourceCount, int maxLabels)
{
    std::vector<int> indices;
    for (std::size_t i = 0; i < sourceCount && static_cast<int>(indices.size()) < maxLabels; ++i) {
        if (hiddenEntries.contains(static_cast<int>(i)))
            continue;
        if (!labels.value(static_cast<qsizetype>(i)).trimmed().isEmpty())
            indices.push_back(static_cast<int>(i));
    }
    return indices;
}

/// Whether the export has radii, angles or outlines to write: some exported source (one of
/// @p entries not in @p notExported) has a size or is not a point.
inline bool exportHasGeometry(const std::vector<CatalogueOverlayEntry> &entries,
                              const QSet<int> &notExported)
{
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (notExported.contains(static_cast<int>(i)))
            continue;
        const CatalogueOverlayEntry &e = entries[i];
        if (e.radiusX > 0.0 || e.radiusY > 0.0 || e.shape != CatalogueOverlayEntry::Shape::Marker)
            return true;
    }
    return false;
}

}   // namespace visivo::overlays

#endif   // CatalogueOverlayPolicy_h
