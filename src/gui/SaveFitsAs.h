#ifndef SAVE_FITS_AS_H
#define SAVE_FITS_AS_H
// SaveFitsAs.h
// What File > Save FITS As... of the image window tells the user and suggests
// (issue #860): which unit the file is written in, and a file name. Pure logic, no
// widgets: unit-tested in tests/test_save_fits_as.cpp.
//
// The window's brightness unit (UNITS, #582) applies to the base image only; the layers
// added over it are written as read. The command writes the copy in the unit shown, so a
// converted file is announced before the save sheet opens rather than found out in the
// header afterwards.

#include <QFileInfo>
#include <QString>

namespace visivo::savefits {

/// The sentence for the confirmation, or empty when the file is written as it is.
/// @p baseLayer: the layer is the window's base image. @p fileUnit: the unit its file
/// carries (BUNIT). @p writtenUnit: the unit the window shows for the base image, as the
/// file offers it ("" when the window has not changed it).
inline QString unitNote(bool baseLayer, const QString &fileUnit, const QString &writtenUnit)
{
    const QString file = fileUnit.trimmed();
    const QString shown = writtenUnit.trimmed();
    if (!baseLayer) {
        // The unit chosen for the window does not reach this layer: say so only when there
        // is a choice that could be mistaken for applying to it.
        if (shown.isEmpty() || shown == file)
            return {};
        return QStringLiteral("This layer is written as it was read%1: the brightness unit "
                              "chosen for the window (%2) applies to the base image only.")
                .arg(file.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(file), shown);
    }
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
