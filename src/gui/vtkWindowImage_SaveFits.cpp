// File > Save FITS As... of the image window (issue #860), partial class of vtkWindowImage.
//
// It was "Export to Workspace as FITS..." in the Tools menu: it copied the window's source
// file into the backend's Workspace Exports under a name asked in a text box, and said so.
// It is a File command now. It asks which layer (the window may hold several), tells when
// the file will be written in another brightness unit than the one it carries, asks where
// to save it with the same file sheet as the other viewers, and writes it there. The copy
// in Workspace Exports stays, as the cutout save does, so it can be found again from the
// Data Hub.

#include "vtkWindowImage.h"

#include "BackendLocality.h"
#include "CommandGate.h"
#include "FileSheet.h"
#include "LayerListModel.h"   // src/, not src/gui/
#include "SaveFitsAs.h"
#include "app/BackendClient.h"
#include "ui_vtkWindowImage.h"

#include <QAction>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QStatusBar>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;

namespace {

struct SaveOutcome
{
    bool ok{ false };
    QString error;
    QString workspaceName;
    QString writtenUnit;   ///< BUNIT of the saved file
};

}   // namespace

void vtkWindowImage::setupSaveFitsAs()
{
    m_actExportToWorkspace = new QAction(u"Save FITS As…"_s, this);
    m_actExportToWorkspace->setToolTip(
            u"Write a layer of this window as a FITS file where you choose. A copy stays in "
            u"Workspace Exports. A brightness unit chosen under UNITS is written into the file "
            u"(values and BUNIT), for another layer when its own unit converts to it; the dialog "
            u"says so."_s);
    QObject::connect(m_actExportToWorkspace, &QAction::triggered, this,
                     &vtkWindowImage::saveFitsAs);
    if (ui->menuFile) {
        ui->menuFile->addAction(m_actExportToWorkspace);
        ui->menuFile->setToolTipsVisible(true);
    }
    CommandGate::applyGate(m_actExportToWorkspace.data(),
                           CommandGate::needsBackendDataset(!this->remoteDatasetId.isEmpty()));
}

void vtkWindowImage::saveFitsAs()
{
    if (!this->layers || this->remoteDatasetId.isEmpty())
        return;

    // Which layer: only asked when there is a choice. The layers with a file of their own.
    QList<int> rows;
    QStringList names;
    for (int row = 0; row < this->layers->rowCount(); ++row) {
        if (this->layers->layerFilepath(row).isEmpty())
            continue;
        rows.append(row);
        names.append(this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString());
    }
    // Two layers can share a name: the dialog lists them numbered and the pick is by position.
    QStringList items;
    for (qsizetype i = 0; i < names.size(); ++i)
        items.append(u"%1: %2"_s.arg(i + 1).arg(names.at(i)));
    if (rows.isEmpty())
        return;
    int pick = std::max<qsizetype>(0, rows.indexOf(this->currentLayerIndex()));
    if (rows.size() > 1) {
        bool ok = false;
        const QString chosen = QInputDialog::getItem(
                this, u"Save FITS As"_s, u"Layer to save:"_s, items, pick, /*editable=*/false, &ok);
        if (!ok)
            return;
        pick = std::max<qsizetype>(0, items.indexOf(chosen));
    }
    const int row = rows.at(pick);
    const bool base = row == this->layers->getMasterIndex();
    const QString layerName = names.at(pick);

    // The unit the file will be in, said before the sheet opens.
    // For another layer the unit is asked for only if the layer's own unit offers it.
    const QString unit = this->brightnessDisplayUnit();
    const bool unitIfOffered = !base;
    const QString note = visivo::savefits::unitNote(base, this->remoteDatasetBunit,
                                                    this->brightnessDisplayUnit());
    if (!note.isEmpty()) {
        QMessageBox ask(QMessageBox::Information, u"Save FITS As"_s,
                        u"%1\n\n%2"_s.arg(layerName, note), QMessageBox::Ok | QMessageBox::Cancel,
                        this);
        if (ask.exec() != QMessageBox::Ok)
            return;
    }

    // Next to the data when it is a file of this computer (the panel falls back to it when no
    // folder was used before). A relative name or a remote dataset id would resolve against the
    // working directory, the very folder #877 avoids, so only an absolute local path counts.
    const QFileInfo dataInfo(this->filepath);
    const QString dataFolder = (visivo::backendIsLocal(this->remoteBackendUrl) && dataInfo.isAbsolute()
                                && dataInfo.dir().exists())
            ? dataInfo.absolutePath()
            : QString();
    const QString suggested = visivo::savefits::suggestedFileName(
            base ? QFileInfo(this->filepath).fileName() : layerName);
    visivo::FileSheetOptions sheetOptions;
    sheetOptions.dataFolder = dataFolder;
    const QString chosen = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile,
                                                u"Save FITS As"_s, suggested,
                                                u"FITS (*.fits *.fit *.fts);;All files (*)"_s,
                                                sheetOptions);
    if (chosen.isEmpty())
        return;
    const QString localPath = visivo::savefits::withFitsSuffix(chosen);
    // The sheet only confirmed an overwrite of the name as typed: "cube" became "cube.fits"
    // after that, so a file of that name is asked about here instead of being replaced.
    if (localPath != chosen && QFileInfo::exists(localPath)) {
        const auto answer = QMessageBox::question(
                this, u"Save FITS As"_s,
                u"%1 already exists. Replace it?"_s.arg(QFileInfo(localPath).fileName()),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes)
            return;
    }

    const QString url = this->remoteBackendUrl;
    const QString token = this->remoteBackendToken;
    const QString session = this->remoteSessionId;
    const QString datasetId = base ? this->remoteDatasetId : QString();
    const QString layerPath = this->layers->layerFilepath(row);
    const QString basename = QFileInfo(localPath).fileName();

    this->statusBar()->showMessage(u"Saving %1…"_s.arg(basename), 0);
    QPointer<vtkWindowImage> self(this);
    auto *watcher = new QFutureWatcher<SaveOutcome>(this);
    QObject::connect(watcher, &QFutureWatcher<SaveOutcome>::finished, this,
                     [self, watcher, localPath, layerName]() {
        const SaveOutcome r = watcher->result();
        watcher->deleteLater();
        if (!self)
            return;
        self->statusBar()->clearMessage();
        if (!r.ok) {
            QMessageBox::warning(self, u"Save FITS As"_s,
                                 u"The file was not saved:\n%1"_s.arg(r.error));
            return;
        }
        // A file product, so the save is findable from this window afterwards.
        QVariantMap params;
        params.insert(u"File"_s, localPath);
        params.insert(u"Workspace filename"_s, r.workspaceName);
        params.insert(u"Storage"_s, u"Workspace Exports and the chosen file"_s);
        params.insert(u"Layer"_s, layerName);
        if (!r.writtenUnit.isEmpty())
            params.insert(u"Brightness unit"_s, r.writtenUnit);
        self->registerAnalysisProduct(u"export"_s, u"FITS saved: %1"_s.arg(QFileInfo(localPath).fileName()),
                                      params, self->scopedProductId(u"wsexport"_s));
        self->statusBar()->showMessage(
                r.writtenUnit.isEmpty() ? u"Saved %1"_s.arg(localPath)
                                        : u"Saved %1 in %2"_s.arg(localPath, r.writtenUnit),
                8000);
    });
    watcher->setFuture(QtConcurrent::run([url, token, session, datasetId, layerPath, basename, unit,
                                          unitIfOffered, localPath]() -> SaveOutcome {
        SaveOutcome out;
        BackendClient c(url, token);
        if (!session.isEmpty())
            c.setSessionId(session);
        QString id = datasetId;
        bool opened = false;
        if (id.isEmpty()) {
            // A layer is addressed by its file: open it for the copy, and close it again.
            const auto o = c.openDataset(layerPath);
            if (!o.valid || o.datasetId.isEmpty()) {
                out.error = o.error.isEmpty() ? u"The backend could not open the layer."_s : o.error;
                return out;
            }
            id = o.datasetId;
            opened = true;
        }
        // The backend gives a name already taken in Workspace Exports a numeric suffix
        // (cube_1.fits) and returns the name it used, so the copy never replaces another.
        const auto copied = c.copyDatasetToWorkspace(id, basename, unit, unitIfOffered);
        if (opened) {
            QString ignored;
            c.closeDataset(id, ignored);   // the copy is made: the backend keeps nothing of it
        }
        if (!copied.valid) {
            out.error = copied.error.isEmpty() ? u"The copy into Workspace Exports failed."_s
                                               : copied.error;
            return out;
        }
        out.writtenUnit = copied.writtenUnit;
        out.workspaceName = copied.deletedFilename;   // the field carries the copy's name here
        QString err;
        if (!c.downloadExport(copied.deletedFilename, localPath, err)) {
            out.error = err.isEmpty() ? u"The copy could not be downloaded."_s : err;
            return out;
        }
        out.ok = true;
        return out;
    }));
}
