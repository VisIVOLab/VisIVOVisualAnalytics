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

#include <QEventLoop>
#include <QFileDialog>
#include <QPointer>
#include <QString>
#include <QWidget>

namespace visivo {

/// What the picker asks for: a file to write, or a folder.
enum class FileSheetKind { SaveFile, Folder };

/// Runs the picker as a sheet of @p host and returns the chosen path (empty when
/// cancelled). A host that is not on screen cannot carry a sheet; the picker is then the
/// ordinary modal one. @p path is the folder to start in, or, for a file, the suggested
/// full path.
inline QString runFileSheet(QWidget *host, FileSheetKind kind, const QString &caption,
                            const QString &path, const QString &filter = QString())
{
    const QPointer<QFileDialog> dlg(new QFileDialog(host, caption, path, filter));
    if (kind == FileSheetKind::SaveFile) {
        dlg->setAcceptMode(QFileDialog::AcceptSave);
        dlg->setFileMode(QFileDialog::AnyFile);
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
        loop.exec();
        accepted = dlg && dlg->result() == QDialog::Accepted;
    } else {
        accepted = dlg->exec() == QDialog::Accepted;
    }
    QString chosen;
    if (accepted && dlg && !dlg->selectedFiles().isEmpty())
        chosen = dlg->selectedFiles().constFirst();
    if (dlg)
        dlg->deleteLater();
    return chosen;
}

}   // namespace visivo

#endif   // FILE_SHEET_H
