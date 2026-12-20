#include "OverlayFilePicker.h"

#include "BackendLocality.h"
#include "FileSheet.h"
#include "RemoteFileBrowserDialog.h"
#include "app/BackendClient.h"
#include "app/SupportedFormats.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTemporaryDir>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;

namespace visivo {

namespace {

enum class Where { Cancel, Local, Backend };

Where askWhere(QWidget *host, const QString &backendUrl, const QString &caption)
{
    QMessageBox box(QMessageBox::Question, caption,
                    u"The backend (%1) is not this computer. Where is the file?"_s.arg(
                            backendDisplayName(backendUrl)),
                    QMessageBox::NoButton, host);
    QPushButton *local = box.addButton(u"This computer"_s, QMessageBox::AcceptRole);
    QPushButton *remote = box.addButton(u"On the backend"_s, QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(remote);
    box.exec();
    if (box.clickedButton() == local)
        return Where::Local;
    if (box.clickedButton() == remote)
        return Where::Backend;
    return Where::Cancel;
}

/// Reads @p backendPath on a worker and waits for it in a local event loop, so
/// the windows stay responsive while a few megabytes come across.
BackendTextFileResult fetchText(const QString &backendUrl, const QString &token,
                                const QString &backendPath)
{
    QFutureWatcher<BackendTextFileResult> watcher;
    QEventLoop loop;
    QObject::connect(&watcher, &QFutureWatcher<BackendTextFileResult>::finished, &loop,
                     &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run([backendUrl, token, backendPath]() {
        return BackendClient(backendUrl, token).readTextFile(backendPath);
    }));
    // The host can be closed while the file comes across; the loop still ends
    // with the answer, and the caller checks its own guard.
    loop.exec();
    return watcher.result();
}

}   // namespace

PickedTextFile pickTextFileForOverlay(QWidget *host, const QString &backendUrl,
                                      const QString &backendToken, const QString &caption,
                                      const QString &localFilter, const QString &localDir)
{
    PickedTextFile picked;
    const QPointer<QWidget> hostGuard(host);
    Where where = Where::Local;
    if (!backendUrl.isEmpty() && !backendIsLocal(backendUrl))
        where = askWhere(host, backendUrl, caption);
    if (where == Where::Cancel || !hostGuard)
        return picked;

    if (where == Where::Local) {
        picked.path = runFileSheet(host, FileSheetKind::OpenFile, caption, localDir, localFilter);
        return picked;
    }

    RemoteFileBrowserDialog dialog(backendUrl, backendToken, host);
    dialog.setPurpose(caption);
    // Region files have no group of their own: start on every file.
    dialog.setFileTypes({ FileType::Catalogue, FileType::DelimitedText, FileType::AllFiles },
                        FileType::AllFiles, u"overlay"_s);
    if (dialog.exec() != QDialog::Accepted || !hostGuard)
        return picked;
    const QString remotePath = dialog.selectedFilePath();
    if (remotePath.isEmpty())
        return picked;

    const BackendTextFileResult result = fetchText(backendUrl, backendToken, remotePath);
    if (!hostGuard)
        return picked;
    if (!result.valid) {
        QMessageBox::warning(host, caption,
                             u"The file on the backend could not be read:\n%1"_s.arg(result.error));
        return picked;
    }
    auto folder = std::make_shared<QTemporaryDir>();
    // The name is the file's own: the readers use it (a region file's name is
    // shown in the region list, the format is read off its suffix).
    const QString name = QFileInfo(remotePath).fileName();
    const QString local = QDir(folder->path()).filePath(name.isEmpty() ? u"file.txt"_s : name);
    QFile out(local);
    if (!folder->isValid() || !out.open(QIODevice::WriteOnly)
        || out.write(result.text.toUtf8()) < 0) {
        QMessageBox::warning(host, caption,
                             u"The file was read on the backend but could not be saved "
                             u"temporarily on this computer."_s);
        return picked;
    }
    out.close();
    picked.path = local;
    picked.holder = std::move(folder);
    picked.fromBackend = true;
    picked.backendPath = remotePath;
    return picked;
}

}   // namespace visivo
