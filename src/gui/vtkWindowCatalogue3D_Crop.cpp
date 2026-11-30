// vtkWindowCatalogue3D_Crop.cpp
// Tools, Copy Region to This Computer (issue #601): the particles of a region
// or of the SubFind object in focus, cut out of the snapshot on the backend
// and brought here. What the window knows (its dataset, the filters applied,
// the SubFind object selected in the session) is handed to SnapshotCropDialog;
// the file that comes back is opened through the main window.

#include "vtkWindowCatalogue3D.h"

#include "SnapshotCropDialog.h"
#include "app/SnapshotCrop.h"

#include <QApplication>
#include <QMessageBox>
#include <QMetaObject>
#include <QPointer>

using namespace Qt::Literals::StringLiterals;

QString vtkWindowCatalogue3D::cropUnavailableReason() const
{
    visivo::crop::Availability a;
    a.format = this->m_tableFormat;
    a.component = this->m_componentMetadata;
    a.onBackend = !this->remoteDatasetId.isEmpty();
    return visivo::crop::unavailableReason(a);
}

void vtkWindowCatalogue3D::openCropDialog()
{
    const QString why = this->cropUnavailableReason();
    if (!why.isEmpty()) {
        QMessageBox::information(this, u"Copy Region to This Computer"_s, why);
        return;
    }
    SnapshotCropDialog::Source source;
    source.backendUrl = this->backendUrl;
    source.backendToken = this->backendToken;
    source.sessionId = this->remoteSessionId;
    source.datasetId = this->remoteDatasetId;
    source.snapshotName = this->shownName();
    source.filters = this->m_appliedFilters.filters();
    const QPointer<vtkWindowCatalogue3D> self(this);
    source.objectInFocus = [self]() -> std::optional<visivo::crop::Object> {
        return self ? self->subfindObjectInSession() : std::nullopt;
    };

    auto *dialog = new SnapshotCropDialog(std::move(source), this);
    // The region follows the filters as they are applied, as Selection Diagnostics does.
    QObject::connect(this, &vtkWindowCatalogue3D::appliedFiltersChanged, dialog,
                     &SnapshotCropDialog::setFilters);
    // Opened by the main window with this computer's own backend: the file is
    // here, and the backend this window works with may be on a cluster.
    QObject::connect(dialog, &SnapshotCropDialog::copyReady, this,
                     [](const QString &localPath, bool open) {
                         if (!open)
                             return;
                         for (QWidget *w : QApplication::topLevelWidgets()) {
                             if (w->inherits("MainWindow")) {
                                 QMetaObject::invokeMethod(w, "openLocalCopy",
                                                           Qt::QueuedConnection,
                                                           Q_ARG(QString, localPath));
                                 return;
                             }
                         }
                     });
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}
