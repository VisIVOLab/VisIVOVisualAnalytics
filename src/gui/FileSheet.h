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

#include <QEventLoop>
#include <QFileDialog>
#include <QPointer>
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

/// Runs the picker as a sheet of @p host and returns the chosen path (empty when
/// cancelled), then raises @p host's window. A host that is not on screen cannot carry a
/// sheet; the picker is then the ordinary modal one. @p path is the folder to start in, or,
/// for a file to write, the suggested full path. @p filter is the usual
/// "A (*.a);;B (*.b)" list.
///
/// The sheet runs a local event loop, so @p host can be closed from elsewhere while it is up
/// (its product removed in the Data Hub, say). Then the answer is empty, as if cancelled: a
/// caller that returns on an empty path (every caller does) never touches its deleted `this`.
inline QString runFileSheet(QWidget *host, FileSheetKind kind, const QString &caption,
                            const QString &path, const QString &filter = QString())
{
    const QPointer<QWidget> hostGuard(host);
    const QPointer<QFileDialog> dlg(new QFileDialog(host, caption, path, filter));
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
    if (!hostGuard)
        return QString();   // the host went while the sheet was up: nothing to give back to
    raiseHostWindow(hostGuard);
    return chosen;
}

}   // namespace visivo

#endif   // FILE_SHEET_H
