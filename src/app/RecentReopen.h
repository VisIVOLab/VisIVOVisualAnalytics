#pragma once

// Reopening a Recent Datasets entry whose file has gone (#150). The entry's id
// is the path the backend opened; once the file is deleted or moved, handing
// that path to the open route got the backend's "Unsupported file type…" (its
// supported-type check also fails for a file that is not there), which sent
// the user looking for a format problem. The reopen now asks first whether the
// file is still there, and when it is not says so on the open strip (#1021).
// The texts of the other open failures that have no choice in them live here too.

#include "DatasetName.h"

#include <QDir>
#include <QFileInfo>
#include <QString>

namespace visivo {

/// True for an entry whose file lives on the backend a reopen uses, so that
/// asking it (or this machine, for the local backend) whether the file is
/// there gives a true answer. A SKAVA entry is resolved through discovery
/// again; a SODA cutout ("soda") or a product computed on a SKAVA node
/// ("node") lives on that node, where nothing here can look; HiPS has no file.
/// SODA cutouts recorded before they had their own source are told by the
/// name they were given.
inline bool recentEntryNamesAFile(const QString &type, const QString &source,
                                  const QString &displayName = QString())
{
    if (!source.isEmpty() && source != QLatin1String("remote"))
        return false;
    if (displayName.endsWith(QLatin1String(" [SODA cutout]")))
        return false;
    return type == QLatin1String("cube") || type == QLatin1String("image")
            || type == QLatin1String("velocity") || type == QLatin1String("catalogue")
            || type == QLatin1String("vbt") || type == QLatin1String("vbt-volume");
}

/// The file to look for on this machine: the data file of a VBT field
/// reference ("<data>.bin::vbt-field=<n>"), the path itself otherwise.
inline QString recentEntryFile(const QString &id)
{
    return datasetFilePath(id);
}

enum class LocalFileState {
    Present,      ///< there (readable or not: the open says what is wrong)
    Missing,      ///< not there, and the folder that should hold it could be read
    Unreadable,   ///< cannot tell: a folder on the way may not be searched
};

/// Whether @p path is on this machine. A path under a folder we may not
/// search does not exist for QFileInfo either, and calling such a file
/// deleted would be wrong: the nearest folder that does exist must be one we
/// can read and search for "missing" to be the answer.
inline LocalFileState localFileState(const QString &path)
{
    const QFileInfo info(path);
    if (info.exists())
        return LocalFileState::Present;
    // Up by name (QDir::cdUp refuses to step into a folder that is not there).
    QString dir = info.absolutePath();
    while (!QFileInfo::exists(dir)) {
        const QString parent = QFileInfo(dir).absolutePath();
        if (parent == dir)
            break;   // the root
        dir = parent;
    }
    const QFileInfo folder(dir);
    return folder.isDir() && folder.isReadable() && folder.isExecutable()
            ? LocalFileState::Missing
            : LocalFileState::Unreadable;
}

/// The backend's classifier (POST /v1/files/classify) answers a path that is
/// not there, or lies outside the folders it may read, with this error; it
/// answers both alike so that it cannot be used to probe what exists.
inline bool classifierSaysNotFound(bool valid, const QString &error)
{
    return !valid && error == QLatin1String("File not found.");
}

/// What the open strip says when an open ends without a viewer: the classifier knows what the
/// file is and nothing opens it, a snapshot is still being written, an HDF5 hyperslab does not
/// fit (issues #1015, #1021). The backend's reason may already start with the file's name
/// ("x.fits.gz is not a valid gzip-compressed FITS file."): it is then said as it is, not with
/// the name twice. One line: the strip shows it elided, the hover has all of it.
inline QString openFailureText(const QString &fileNameIn, const QString &detail)
{
    // An empty name would match every reason below ("starts with nothing").
    const QString fileName = fileNameIn.isEmpty() ? QStringLiteral("the file") : fileNameIn;
    const QString reason = detail.simplified();
    if (reason.isEmpty())
        return QStringLiteral("Could not open %1.").arg(fileName);
    if (reason.startsWith(fileName))
        return reason;
    return QStringLiteral("Could not open %1: %2").arg(fileName, reason);
}

/// The backend does not answer the health check: what the open strip says. @p doing is what
/// was asked ("open a catalogue", "open x.fits"), @p error the check's reason (empty: no answer).
/// One line, with the way out, which the boxes it replaces gave in a second paragraph (#1023).
inline QString backendUnreachableText(const QString &doing, const QString &error)
{
    const QString reason = error.simplified();
    return QStringLiteral("Could not %1: the backend is not reachable (%2). Start a local "
                          "backend or set a remote one in Settings, then try again.")
            .arg(doing, reason.isEmpty() ? QStringLiteral("no response") : reason);
}

/// A file the backend does not find, or may not read (it answers both alike). @p where is the
/// remote backend's name, empty for the local one.
inline QString notFoundOpenText(const QString &path, const QString &where)
{
    return QStringLiteral("Could not open %1: not found on %2, or outside the folders it may "
                          "read.")
            .arg(path, where.isEmpty() ? QStringLiteral("the backend") : where);
}

/// A folder on the way to the file cannot be searched (permissions): not "deleted".
inline QString unreadableOpenText(const QString &displayName, const QString &path)
{
    return QStringLiteral("Could not open %1: a folder on the way to %2 cannot be opened "
                          "(permissions).")
            .arg(displayName, path);
}

/// What the open strip says for a Recent entry whose file has gone. @p where is empty for this
/// machine (the local backend reads its files here), or the remote backend's name. The entry is
/// forgotten from its own row in Recent Datasets, which the text points to.
inline QString recentMissingText(const QString &displayName, const QString &path,
                                 const QString &where)
{
    const QString forget = QStringLiteral(" To forget the entry, use the ✕ on its row in "
                                          "Recent Datasets.");
    if (where.isEmpty())
        return QStringLiteral("Could not open %1: there is no file at %2. It may have been "
                              "moved, renamed or deleted.%3")
                .arg(displayName, path, forget);
    return QStringLiteral("Could not open %1: not found on %2 at %3, or outside the folders "
                          "that backend may read.%4")
            .arg(displayName, where, path, forget);
}

}   // namespace visivo
