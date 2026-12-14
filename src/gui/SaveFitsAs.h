#ifndef SAVE_FITS_AS_H
#define SAVE_FITS_AS_H
// SaveFitsAs.h
// What File > Save FITS As... of the image window tells the user and suggests
// (issue #860): which unit the file is written in, and a file name. Pure logic, no
// widgets: unit-tested in tests/test_save_fits_as.cpp.
//
// The brightness unit of a layer (UNITS, #582 and #882) is the one the window shows it in.
// The command writes the copy in that unit, so a converted file is announced before the save
// sheet opens rather than found out in the header afterwards.

#include <QFileInfo>
#include <QString>

namespace visivo::savefits {

/// The sentence for the confirmation, or empty when the file is written as it is.
/// @p fileUnit: the unit the layer's file carries (BUNIT). @p writtenUnit: the unit the
/// window shows that layer in, as the file offers it ("" when it was not changed).
inline QString unitNote(const QString &fileUnit, const QString &writtenUnit)
{
    const QString file = fileUnit.trimmed();
    const QString shown = writtenUnit.trimmed();
    if (shown.isEmpty() || shown == file)
        return {};
    return QStringLiteral("The values and BUNIT are converted: the file is written in %1, the "
                          "unit shown in this window; the original is in %2.")
            .arg(shown, file.isEmpty() ? QStringLiteral("a unit the header does not state") : file);
}

/// A suggested file name for @p layerName, ending in .fits (a name that already ends in
/// .fits, .fit or .fts, any case, is kept). Characters a file name cannot carry become "_".
inline QString suggestedFileName(const QString &layerName)
{
    QString name = QFileInfo(layerName.trimmed()).fileName();
    if (name.isEmpty())
        name = QStringLiteral("image");
    for (QChar &c : name)
        if (c == QLatin1Char('/') || c == QLatin1Char('\\') || c == QLatin1Char(':')
            || c == QLatin1Char('*') || c == QLatin1Char('?') || c == QLatin1Char('"')
            || c == QLatin1Char('<') || c == QLatin1Char('>') || c == QLatin1Char('|'))
            c = QLatin1Char('_');
    const QString lower = name.toLower();
    if (!(lower.endsWith(QStringLiteral(".fits")) || lower.endsWith(QStringLiteral(".fit"))
          || lower.endsWith(QStringLiteral(".fts"))))
        name += QStringLiteral(".fits");
    return name;
}

/// The path the user chose with the .fits ending a FITS file is expected to have.
inline QString withFitsSuffix(const QString &path)
{
    const QString lower = path.toLower();
    if (lower.endsWith(QStringLiteral(".fits")) || lower.endsWith(QStringLiteral(".fit"))
        || lower.endsWith(QStringLiteral(".fts")))
        return path;
    return path + QStringLiteral(".fits");
}

}   // namespace visivo::savefits

#endif   // SAVE_FITS_AS_H
