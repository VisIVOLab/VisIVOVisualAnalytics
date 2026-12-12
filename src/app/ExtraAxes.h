#pragma once
// ExtraAxes.h
// The non-degenerate axes a cube window does not show, each at its first plane
// (a STOKES axis of a polarisation cube: RA, DEC, FREQ, STOKES). The backend
// lists them in the open answer (extra_axes); the cube window names the plane
// it shows and knows the file carries Stokes planes of its own (#875). Header-
// only and free of widgets and VTK: tests/ covers it.

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace visivo {

struct ExtraAxis
{
    QString ctype;
    int size{ 1 };
    int indexShown{ 0 };   ///< 0-based plane the window shows
    double value{ 0. };    ///< the axis value at that plane
    QString label;         ///< "I", "Q", ... for a STOKES axis, else empty

    bool isStokes() const { return ctype.trimmed().compare(QLatin1String("STOKES"), Qt::CaseInsensitive) == 0; }
};

inline QList<ExtraAxis> parseExtraAxes(const QJsonArray &array)
{
    QList<ExtraAxis> axes;
    for (const QJsonValue &v : array) {
        const QJsonObject o = v.toObject();
        ExtraAxis a;
        a.ctype = o.value(QStringLiteral("ctype")).toString();
        a.size = o.value(QStringLiteral("size")).toInt(1);
        a.indexShown = o.value(QStringLiteral("index_shown")).toInt(0);
        a.value = o.value(QStringLiteral("value")).toDouble();
        a.label = o.value(QStringLiteral("label")).toString();
        axes.append(a);
    }
    return axes;
}

/// The file has a STOKES axis with several planes of its own: Q and U are in
/// it, no companion files are needed.
inline bool hasOwnStokesAxis(const QList<ExtraAxis> &axes)
{
    for (const ExtraAxis &a : axes)
        if (a.isStokes() && a.size > 1)
            return true;
    return false;
}

/// "Stokes Q (plane 1 of 4)", or "TIME = 12.5 (plane 1 of 8)" for another axis.
inline QString describeExtraAxis(const ExtraAxis &a)
{
    const QString plane = QStringLiteral("plane %1 of %2").arg(a.indexShown + 1).arg(a.size);
    if (a.isStokes())
        return QStringLiteral("Stokes %1 (%2)")
                .arg(a.label.isEmpty() ? QString::number(a.value, 'g', 6) : a.label, plane);
    return QStringLiteral("%1 = %2 (%3)")
            .arg(a.ctype.trimmed().isEmpty() ? QStringLiteral("extra axis") : a.ctype.trimmed(),
                 QString::number(a.value, 'g', 6), plane);
}

/// "Stokes Q", for a badge with no room for the plane count.
inline QString describeExtraAxisShort(const ExtraAxis &a)
{
    if (a.isStokes())
        return QStringLiteral("Stokes %1")
                .arg(a.label.isEmpty() ? QString::number(a.value, 'g', 6) : a.label);
    return a.ctype.trimmed().isEmpty() ? QStringLiteral("extra axis") : a.ctype.trimmed();
}

/// All of them, for the badge and the status line; empty when there are none.
inline QString describeExtraAxes(const QList<ExtraAxis> &axes)
{
    QStringList parts;
    for (const ExtraAxis &a : axes)
        parts << describeExtraAxis(a);
    return parts.join(QStringLiteral(", "));
}

}   // namespace visivo
