#ifndef FILE_SHEET_PATH_H
#define FILE_SHEET_PATH_H
// FileSheetPath.h
// The path logic of the file pickers (FileSheet.h), kept free of widgets so it can be tested.
//
// Two things went wrong with the pickers (#877). A name typed with its extension came back
// with the extension twice ("ov.fits.fits"), because the native panel pre-fills the field
// with an extension and adds it again. And a picker given a bare file name started in the
// folder the app was launched from, which is a source tree for some users and slow to list.
// The rules for both are here; the last folder is remembered per kind of file, so a recipe
// is saved and opened in the same place and a FITS file in another.

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QString>
#include <QStringList>

namespace visivo::filesheet {

/// The extensions a filter list names, lower case and without the dot:
/// "FITS (*.fits *.fit);;All files (*)" gives {"fits", "fit"}. "*" and patterns that are
/// not a plain "*.ext" name none.
inline QStringList filterExtensions(const QString &filters)
{
    QStringList out;
    for (const QString &filter : filters.split(QStringLiteral(";;"), Qt::SkipEmptyParts)) {
        const qsizetype open = filter.lastIndexOf(QLatin1Char('('));
        const qsizetype close = filter.lastIndexOf(QLatin1Char(')'));
        const QString patterns = (open >= 0 && close > open)
                ? filter.mid(open + 1, close - open - 1)
                : filter;
        for (const QString &pattern :
             patterns.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
            if (!pattern.startsWith(QStringLiteral("*.")))
                continue;
            const QString ext = pattern.mid(2).toLower();
            if (ext.isEmpty() || ext.contains(QLatin1Char('*')) || ext.contains(QLatin1Char('?'))
                || ext.contains(QLatin1Char('[')) || out.contains(ext))
                continue;
            out.append(ext);
        }
    }
    return out;
}

/// @p path without one copy of an extension it ends with twice ("ov.fits.fits" gives
/// "ov.fits"). The extensions are those of @p filters and, when given, @p defaultSuffix. A
/// name with the extension once, or none, is returned as it is.
inline QString withoutDoubledExtension(const QString &path, const QString &filters,
                                       const QString &defaultSuffix = QString())
{
    QStringList exts = filterExtensions(filters);
    QString suffix = defaultSuffix.toLower();
    if (suffix.startsWith(QLatin1Char('.')))
        suffix.remove(0, 1);
    if (!suffix.isEmpty() && !exts.contains(suffix))
        exts.append(suffix);
    const QString lower = path.toLower();
    for (const QString &ext : exts) {
        const QString dotExt = QLatin1Char('.') + ext;
        if (lower.endsWith(dotExt + dotExt))
            return path.left(path.size() - dotExt.size());
    }
    return path;
}

/// The settings key of the folder last used for the files @p filters names: its first
/// extension ("fits"), or "any" when it names none ("All files").
inline QString folderKey(const QString &filters)
{
    const QStringList exts = filterExtensions(filters);
    return exts.isEmpty() ? QStringLiteral("any") : exts.constFirst();
}

/// Where a picker should open. A @p path that already names a folder is the caller's choice
/// and is kept. A bare file name (or nothing) gets the first folder that exists of: the last
/// one used for this kind of file, the folder of the data, the user's Documents, home.
/// Without that the native panel starts in the process working directory.
inline QString startingPath(const QString &path, const QString &lastFolder,
                            const QString &dataFolder, const QString &documentsFolder)
{
    const QString native = QDir::fromNativeSeparators(path);
    if (native.contains(QLatin1Char('/')) || QDir::isAbsolutePath(native))
        return path;
    const QStringList candidates{ lastFolder, dataFolder, documentsFolder, QDir::homePath() };
    for (const QString &dir : candidates) {
        if (dir.isEmpty() || !QFileInfo(dir).isDir())
            continue;
        return path.isEmpty() ? dir : QDir(dir).filePath(path);
    }
    return path;
}

inline QString settingsKey(const QString &key)
{
    return QStringLiteral("FileSheet/lastFolder/") + key;
}

/// The folder last used for the kind of file @p key names (see folderKey), or empty.
inline QString lastFolder(const QString &key)
{
    return QSettings().value(settingsKey(key)).toString();
}

/// Remembers the folder of @p chosenPath (a file, or a folder) for the kind @p key.
inline void rememberFolder(const QString &key, const QString &chosenPath, bool isFolder = false)
{
    if (chosenPath.isEmpty())
        return;
    const QString dir = isFolder ? chosenPath : QFileInfo(chosenPath).absolutePath();
    if (!dir.isEmpty())
        QSettings().setValue(settingsKey(key), dir);
}

}   // namespace visivo::filesheet

#endif   // FILE_SHEET_PATH_H
