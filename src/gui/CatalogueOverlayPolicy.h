#ifndef CatalogueOverlayPolicy_h
#define CatalogueOverlayPolicy_h

// CatalogueOverlayPolicy.h
// The small rules behind several catalogue overlays on one image (#889), kept
// apart from the window so they are unit-tested (tests/test_catalogue_overlays.cpp).
// Pure QtCore.

#include <QString>
#include <QStringList>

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

}   // namespace visivo::overlays

#endif   // CatalogueOverlayPolicy_h
