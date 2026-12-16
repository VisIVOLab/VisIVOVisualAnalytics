#ifndef CatalogueOverlayPolicy_h
#define CatalogueOverlayPolicy_h

// CatalogueOverlayPolicy.h
// The small rules behind several catalogue overlays on one image (#889), kept
// apart from the window so they are unit-tested (tests/test_catalogue_overlays.cpp).
// Pure QtCore.

#include "CatalogueOverlayUtils.h"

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

/// The hidden sources of an overlay that the same catalogue replaces (a re-query, the file
/// loaded again) keep their place: the ones of @p replacement that are the sources
/// @p hidden names in @p previous, found by identity because the order may differ.
inline QSet<int> carryHiddenEntries(const std::vector<CatalogueOverlayEntry> &previous,
                                    const QSet<int> &hidden,
                                    const std::vector<CatalogueOverlayEntry> &replacement)
{
    QSet<int> carried;
    if (hidden.isEmpty())
        return carried;
    QSet<QString> hiddenKeys;
    for (const int i : hidden)
        if (i >= 0 && static_cast<std::size_t>(i) < previous.size())
            hiddenKeys.insert(entryIdentity(previous[static_cast<std::size_t>(i)]));
    for (std::size_t i = 0; i < replacement.size(); ++i)
        if (hiddenKeys.contains(entryIdentity(replacement[i])))
            carried.insert(static_cast<int>(i));
    return carried;
}

}   // namespace visivo::overlays

#endif   // CatalogueOverlayPolicy_h
