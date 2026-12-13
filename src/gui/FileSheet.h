#ifndef FILE_SHEET_H
#define FILE_SHEET_H
// FileSheet.h
// A file or folder picker that is a sheet of the window it was asked from.
//
// QFileDialog::getSaveFileName is application modal: on macOS the native panel runs a
// modal session of its own, and when it ends the system picks the window to give the key
// to. The Data Hub (the application's main window) was seen in front of the cube window
// for 50 to 90 ms after the panel closed (#836). A window-modal panel is a sheet of the
// window that asked: it opens from its title bar and, when it ends, the key goes straight
// back to that window. Elsewhere it is a modal dialog of that window, so the behaviour
// stays the same on every platform.
//
// Every file picker a viewer opens goes through here, the open ones too (#855): Cancel or
// Open on a free-standing native panel gave the key to the Data Hub, not the viewer.
// Whatever the platform does when the panel ends, the viewer is raised and activated after
// it.

#include "FileSheetPath.h"
#include "app/PaneDebug.h"

#include <QDialog>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QStandardPaths>
#include <QString>
#include <QWidget>

namespace visivo {

/// What the picker asks for: a file to write, a file to read, or a folder.
enum class FileSheetKind { SaveFile, OpenFile, Folder };

/// Brings the window of @p host back in front and gives it the key. A picker that ends
/// leaves the choice of the next key window to the system, which may pick another window
/// of the application (the Data Hub) over the viewer the user was in.
inline void raiseHostWindow(QWidget *host)
{
    QWidget *window = host ? host->window() : nullptr;
    if (!window || !window->isVisible() || window->isMinimized())
        return;
    window->raise();
    window->activateWindow();
}

/// The file or colour sheet that is up now, if any. A sheet runs its own event loop; a second
/// one opened from another window (a detached Inspector, say) would nest a loop that must
/// unwind out of order, so only one sheet is open at a time.
inline QPointer<QDialog> &openSheet()
{
    static QPointer<QDialog> sheet;
    return sheet;
}

/// True when a sheet is already up: it is raised and the caller returns as if cancelled.
inline bool anotherSheetIsUp()
{
    QDialog *sheet = openSheet();
    if (!sheet)
        return false;
    if (sheet->isVisible()) {
        sheet->raise();
        sheet->activateWindow();
    }
    return true;
}

/// The path a save panel returned, with an extension it carries twice ("ov.fits.fits", the
/// native panel adds the one it pre-fills) reduced to one. The panel confirmed an overwrite of
/// the name it handed back, not of the shortened one, so when that file exists the user is
/// asked; empty when they decline. @p filters and @p defaultSuffix name the extensions.
inline QString chosenWithoutDoubledExtension(QWidget *parent, const QString &caption,
                                             const QString &chosen, const QString &filters,
                                             const QString &defaultSuffix = QString())
{
    const QString fixed = filesheet::withoutDoubledExtension(chosen, filters, defaultSuffix);
    if (fixed == chosen || !QFileInfo::exists(fixed))
        return fixed;
    const auto answer = QMessageBox::question(
            parent, caption,
            QStringLiteral("%1 already exists. Replace it?").arg(QFileInfo(fixed).fileName()),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    return answer == QMessageBox::Yes ? fixed : QString();
}

/// Runs the picker as a sheet of @p host and returns the chosen path (empty when
/// cancelled), then raises @p host's window. A host that is not on screen cannot carry a
/// sheet; the picker is then the ordinary modal one. @p path is the folder to start in, or,
/// for a file to write, the suggested full path. @p filter is the usual
/// "A (*.a);;B (*.b)" list.
///
/// A @p path without a folder (a bare file name, or nothing) starts in the folder last used
/// for that kind of file, else @p dataFolder (where the data the file belongs to lives), else
/// Documents (#877); the native panel otherwise opens in the process working directory,
/// which can be a huge source tree. A folder that was picked is remembered for next time.
/// A name that comes back with its extension twice ("ov.fits.fits": the native panel adds
/// the one it pre-fills) loses one copy, so every save panel behaves the same.
///
/// VISIVO_PANE_DEBUG=1 prints how long the panel took to build and to open ([pane-debug]
/// lines, "file sheet"), to tell a slow panel from slow work before it.
///
/// The sheet runs a local event loop, so @p host can be closed from elsewhere while it is up
/// (its product removed in the Data Hub, say). Then the answer is empty, as if cancelled: a
/// caller that returns on an empty path (every caller does) never touches its deleted `this`.
inline QString runFileSheet(QWidget *host, FileSheetKind kind, const QString &caption,
                            const QString &path, const QString &filter = QString(),
                            const QString &dataFolder = QString())
{
    if (anotherSheetIsUp())
        return QString();
    visivo::panedebug::Laps laps(QStringLiteral("file sheet"));
    const QString kindKey = kind == FileSheetKind::Folder
            ? QStringLiteral("folder")
            : filesheet::folderKey(filter);
    const QString start = filesheet::startingPath(
            path, filesheet::lastFolder(kindKey), dataFolder,
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    const QPointer<QWidget> hostGuard(host);
    const QPointer<QFileDialog> dlg(new QFileDialog(host, caption, start, filter));
    laps.lap(QStringLiteral("built: %1").arg(caption));
    openSheet() = dlg;
    if (kind == FileSheetKind::SaveFile) {
        dlg->setAcceptMode(QFileDialog::AcceptSave);
        dlg->setFileMode(QFileDialog::AnyFile);
    } else if (kind == FileSheetKind::OpenFile) {
        dlg->setAcceptMode(QFileDialog::AcceptOpen);
        dlg->setFileMode(QFileDialog::ExistingFile);
    } else {
        dlg->setFileMode(QFileDialog::Directory);
        dlg->setOption(QFileDialog::ShowDirsOnly, true);
    }
    const bool sheet = host && host->isVisible() && !host->isMinimized();
    bool accepted = false;
    if (sheet) {
        // open() shows it window-modal; a local loop keeps the call synchronous like the
        // static pickers it replaces.
        QEventLoop loop;
        QObject::connect(dlg.data(), &QDialog::finished, &loop, &QEventLoop::quit);
        QObject::connect(dlg.data(), &QObject::destroyed, &loop, &QEventLoop::quit);
        dlg->open();
        laps.lap(QStringLiteral("opened as a sheet"));
        loop.exec();
        accepted = dlg && dlg->result() == QDialog::Accepted;
    } else {
        laps.lap(QStringLiteral("about to open modal"));
        accepted = dlg->exec() == QDialog::Accepted;
    }
    openSheet() = nullptr;
    QString chosen;
    if (accepted && dlg && !dlg->selectedFiles().isEmpty())
        chosen = dlg->selectedFiles().constFirst();
    if (!chosen.isEmpty() && kind == FileSheetKind::SaveFile && hostGuard)
        chosen = chosenWithoutDoubledExtension(hostGuard, caption, chosen, filter);
    if (!chosen.isEmpty())
        filesheet::rememberFolder(kindKey, chosen, kind == FileSheetKind::Folder);
    if (dlg)
        dlg->deleteLater();
    if (!hostGuard)
        return QString();   // the host went while the sheet was up: nothing to give back to
    raiseHostWindow(hostGuard);
    return chosen;
}

}   // namespace visivo

#endif   // FILE_SHEET_H
