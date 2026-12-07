#pragma once

// ExternalMap.h
// A 2-D map from another file (a radio continuum image, another band or
// telescope) added to a cube's Session Data (issue #584). The backend
// reprojects it onto the cube's sky grid, so in the cube window it is one more
// map of the field: the same width and height as a moment map, pixel (x, y) the
// sky of the cube's pixel (x, y). That is what lets a region drawn on it be a
// region of the cube, and a path drawn on it a PV cut of the cube, with no
// transform of its own (RegionPanePlacement.h).
//
// This header holds what is decided without a window: the record the Session
// Data row carries (and what reads it back), how the file is resampled, what a
// poor overlap is called, and where the map's contours sit on a pane.
// No widgets and no VTK, so it can be tested.

#include "RegionPanePlacement.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QString>
#include <QVariantMap>

#include <cmath>

namespace visivo::externalmap {

/// The product kind of the Session Data row (its badge is "MAP").
inline QString kind() { return QStringLiteral("externalmap"); }

/// What a Session Data row records of an external map: the file (a path on the
/// backend the cube is open on), the name shown, and how it was resampled.
struct Record
{
    QString path;
    QString label;
    int order{ 1 };   ///< 1 = bilinear, 3 = flux-conserving (the route's `order`)

    bool operator==(const Record &o) const
    {
        return path == o.path && label == o.label && order == o.order;
    }
};

/// The name a map goes by in Session Data and in the panes' menus.
inline QString defaultLabel(const QString &path)
{
    return QFileInfo(path).completeBaseName().isEmpty() ? path
                                                        : QFileInfo(path).completeBaseName();
}

/// A stable id for the product of this file: adding the same file twice
/// refreshes its row instead of listing it again.
inline QString productKey(const QString &path)
{
    const QByteArray hash =
            QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex().left(10);
    return QStringLiteral("extmap-") + QString::fromLatin1(hash);
}

inline QString resamplingName(int order)
{
    return order == 3 ? QStringLiteral("flux-conserving") : QStringLiteral("bilinear");
}

/// How to resample a file of @p sourceArcsec per pixel onto a grid of
/// @p cubeArcsec. A finer image is averaged over each coarse pixel (exact,
/// flux-conserving: bilinear would sample one point of it, a continuum image
/// at 1" on a 10" cube would come out noisier and its fluxes wrong); a coarser
/// or equal one is interpolated. Unknown sizes (0) take the interpolation.
inline int resampleOrder(double sourceArcsec, double cubeArcsec)
{
    const bool known = std::isfinite(sourceArcsec) && std::isfinite(cubeArcsec)
            && sourceArcsec > 0.0 && cubeArcsec > 0.0;
    return known && sourceArcsec < 0.75 * cubeArcsec ? 3 : 1;
}

/// The recipe, as the parameters of the row Inspector > Provenance lists (the
/// keys are what a person reads; fromParams() is its inverse).
inline QVariantMap toParams(const Record &r)
{
    QVariantMap p;
    p.insert(QStringLiteral("File"), r.path);
    p.insert(QStringLiteral("Name"), r.label);
    p.insert(QStringLiteral("Resampling"), resamplingName(r.order));
    return p;
}

/// The record a row's parameters name; an empty path when they are not the
/// parameters of an external map.
inline Record fromParams(const QVariantMap &p)
{
    Record r;
    r.path = p.value(QStringLiteral("File")).toString();
    r.label = p.value(QStringLiteral("Name")).toString();
    if (r.label.isEmpty())
        r.label = defaultLabel(r.path);
    r.order = p.value(QStringLiteral("Resampling")).toString() == resamplingName(3) ? 3 : 1;
    return r;
}

/// What to tell the user about how much of the cube's field the map covers
/// (the backend's share of finite pixels on the cube grid); empty when it is
/// enough. A map of other sky is refused, not shown blank.
inline QString coverageProblem(double finiteFraction, bool &refuse)
{
    refuse = false;
    if (!(finiteFraction >= 0.0))
        return QString();   // an older backend did not say
    if (finiteFraction <= 0.0) {
        refuse = true;
        return QStringLiteral("This map covers none of the sky of the cube, so there is nothing "
                              "to show on it.");
    }
    if (finiteFraction < 0.05)
        return QStringLiteral("This map covers only %1% of the cube's field.")
                .arg(finiteFraction * 100.0, 0, 'f', 1);
    return QString();
}

/// A file that is not a 2-D map is refused, not read at its first channel: a
/// cube picked here would be shown as one plane with no sign that the other
/// channels were left out (issue #743). @p activeAxes is the number of axes
/// longer than one pixel the backend found, @p depth the length of the third
/// one. Empty when the file is one image.
inline QString planeProblem(const QString &name, int activeAxes, int depth)
{
    if (activeAxes <= 2)
        return QString();
    const QString what = depth > 1 ? QStringLiteral("a cube of %1 planes").arg(depth)
                                   : QStringLiteral("not a single 2-D image");
    return QStringLiteral("%1 is %2, so it is not added as a 2-D map: only its first plane "
                          "would have been used. Add a single-plane image, for example a "
                          "moment map saved as FITS.")
            .arg(name, what);
}

/// The sentence for a status line or the log about the blank pixels of the map
/// (the backend's own wording, @p backendNote, when it gave one).
inline QString blankPixelsNote(double blankFraction, const QString &backendNote)
{
    if (!(blankFraction > 0.0))
        return QString();
    return backendNote.isEmpty()
            ? QStringLiteral("%1% of the map's pixels are blank: they carry no weight in the "
                             "resampling.").arg(blankFraction * 100.0, 0, 'f', 1)
            : backendNote;
}

/// Where the map's contours sit in a view's world: the map has the cube's
/// pixels, the view puts cube pixel c at world scale * c + shift on each axis.
struct Affine
{
    double scaleX{ 1.0 }, scaleY{ 1.0 };
    double shiftX{ 0.0 }, shiftY{ 0.0 };

    bool isIdentity() const
    {
        return scaleX == 1.0 && scaleY == 1.0 && shiftX == 0.0 && shiftY == 0.0;
    }
    bool operator==(const Affine &o) const
    {
        return scaleX == o.scaleX && scaleY == o.scaleY && shiftX == o.shiftX
                && shiftY == o.shiftY;
    }
};

/// The map-to-world transform of a view, from the placement the regions use
/// there (the slice's world is the cube's pixels: the identity; a moment map's
/// is its image's origin and spacing).
inline Affine affineOf(const visivo::regions::MapPlacement &placement)
{
    const auto at0 = placement.toWorld({ 0.0, 0.0 });
    const auto at1 = placement.toWorld({ 1.0, 1.0 });
    Affine a;
    a.shiftX = at0[0];
    a.shiftY = at0[1];
    a.scaleX = at1[0] - at0[0];
    a.scaleY = at1[1] - at0[1];
    return a;
}

} // namespace visivo::externalmap
