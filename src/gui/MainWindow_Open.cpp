#include "BlackHoleHistoryDialog.h"
#include "RunLogPlotDialog.h"
#include "CatalogueFormat.h"
#include "MainWindow.h"
#include "ToolRunStrip.h"

#include "AlmaArchiveWindow.h"
#include "ConeSearchWindow.h"

#include "Hips2FitsDialog.h"
#include "ui_MainWindow.h"

#include "AboutDialog.h"
#include "AuthWrapper.h"
#include "BackendLocality.h"
#include "app/BackendClient.h"
#include "app/BackendClientFactory.h"
#include "app/BackendUrl.h"
#include "app/LaunchOptions.h"
#include "app/SampClient.h"
#include "app/SampMessageHandler.h"
#include "app/RecentDatasetsManager.h"
#include "app/ThemeManager.h"
#include "CommandPalette.h"
#include "DataHubWidget.h"
#include "DecompressBeforeOpen.h"
#include "VbtByteOrderPrompt.h"
#include "DiagnosticsWindow.h"
#include "ArepoExtractDialog.h"
#include "PlutoCartesianDialog.h"
#include "PlutoCompanionsDialog.h"
#include "AmrUniformDialog.h"
#include "ClusterProfileDialog.h"
#include "app/ClusterProfile.h"

#include <QSettings>
#include "RemoteFileBrowserDialog.h"
#include "Settings.h"
#include "SettingsDialog.h"
#include "theme/VisivoTheme.h"
#include "SourceFindDialog.h"
#include "WebViewProcess.h"
#include "vtkWindowCatalogue3D.h"
#include "vtkWindowCube.h"
#include "vtkWindowImage.h"
#include "WindowPlacement.h"
#include "vtkWindowVectorField.h"

#include <QLabel>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QStatusBar>
#include "HiPSWindow.h"
#include "vtkWindowVbt.h"
#include "vtkWindowVbtVolume.h"
#include "app/DatasetName.h"
#include "app/SnapshotState.h"
#include "app/OpenSelection.h"
#include "app/SessionRemoval.h"
#include "app/RecentReopen.h"
#include "VLKBInventoryTree.h"
#include "SkavaSearchPanel.h"
#include "SimulationDiagnosticsDialog.h"
#include "../skava/SkavaClient.h"
#include "../skava/BackendRouting.h"
#include "../Settings.h"
#include "vlkb/VlkbQueryService.h"

#include <QButtonGroup>
#include <QCloseEvent>
#include <QDebug>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>
#include <QDateTime>
#include <QFileInfo>
#include <QDoubleValidator>
#include <QFileDialog>
#include <QApplication>
#include <QCoreApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QMessageBox>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QWebChannel>
#include <QPixmap>
#include <QStyle>
#include <QPainter>
#include <QUrl>
#include <QtConcurrent>
#include <functional>
#include <QInputDialog>
#include <QPointer>

#include <memory>

#include <cmath>
#include <limits>

#include "app/DiagnosticsManager.h"
#include "PublicationFigureDialog.h"

#include <vtkImageData.h>

using namespace Qt::StringLiterals;

// ── MainWindow: Open (extracted from MainWindow.cpp) ──

namespace {

QString catalogueFormatForPath(const QString &path)
{
    return visivo::catalogueFormatForPath(path);
}

struct VbtOpenTaskResult
{
    bool valid{ false };
    QString error;
    BackendVbtOpenResult openResult;
    BackendVbtSubsetResult subsetResult;
    QString backendUrl;
    QString backendToken;
    QString sessionId;
};

static VbtOpenTaskResult runVbtOpenTask(const QString &headerPath,
                                        const QString &backendUrl,
                                        const QString &backendToken,
                                        int maxPointRows, bool userStarted)
{
    VbtOpenTaskResult out;
    out.backendUrl = backendUrl;
    out.backendToken = backendToken;

    BackendClient client(backendUrl, backendToken);
    // An open the user started sends no remembered byte order (issue #165).
    client.setUseRememberedVbtByteOrder(!userStarted);

    DiagnosticsManager::instance()->publish(
            DiagnosticsLevel::Info, DiagnosticsCategory::Remote, QStringLiteral("VBT"),
            QStringLiteral("Opening VBT: %1").arg(headerPath), QString(), QString(),
            QStringLiteral("open"));

    out.openResult = client.openVbt(headerPath);
    if (!out.openResult.valid) {
        out.error = out.openResult.error.isEmpty()
                ? QStringLiteral("The backend could not open this VBT dataset.")
                : out.openResult.error;
        DiagnosticsManager::instance()->publish(
                DiagnosticsLevel::Warning, DiagnosticsCategory::Remote, QStringLiteral("VBT"),
                QStringLiteral("Open failed: %1").arg(out.error), QString(), QString(),
                QStringLiteral("open"));
        return out;
    }

    out.sessionId = client.sessionId();

    if (out.openResult.kind == QStringLiteral("volume")) {
        const QString firstField = out.openResult.fields.empty()
                ? QString()
                : out.openResult.fields[0].name;
        out.subsetResult = client.requestVbtSubset(out.openResult.datasetId, 0, firstField);
        if (!out.subsetResult.valid) {
            out.error = out.subsetResult.error.isEmpty()
                    ? QStringLiteral("Backend returned no volume data.")
                    : out.subsetResult.error;
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Warning, DiagnosticsCategory::Remote, QStringLiteral("VBT"),
                    QStringLiteral("Volume subset failed: %1").arg(out.error),
                    out.openResult.datasetId, out.sessionId, QStringLiteral("open"));
            return out;
        }
    } else {
        // Capped, not "everything": a point table is returned as one float64
        // column per field, so asking for all rows of a large table costs more
        // than the service has. Without a cap a 21-million-row file killed it,
        // and the client reported "connection refused".
        out.subsetResult = client.requestVbtSubset(out.openResult.datasetId, maxPointRows);
        if (!out.subsetResult.valid) {
            out.error = out.subsetResult.error.isEmpty()
                    ? QStringLiteral("Backend returned no table data.")
                    : out.subsetResult.error;
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Warning, DiagnosticsCategory::Remote, QStringLiteral("VBT"),
                    QStringLiteral("Table subset failed: %1").arg(out.error),
                    out.openResult.datasetId, out.sessionId, QStringLiteral("open"));
            return out;
        }
    }

    // A truncated table must SAY it is truncated: showing two million of
    // twenty-one million particles as if they were the dataset is a quiet way
    // to draw a wrong conclusion.
    const bool truncated = out.openResult.kind != QStringLiteral("volume")
            && out.subsetResult.numRows > 0
            && out.subsetResult.numRows < out.openResult.numRows;
    if (truncated) {
        DiagnosticsManager::instance()->publish(
                DiagnosticsLevel::Warning, DiagnosticsCategory::Remote, QStringLiteral("VBT"),
                QStringLiteral("Showing %1 of %2 rows — the rest is not loaded. "
                               "Raise Settings ▸ Visualization ▸ Max glyphs to see more.")
                        .arg(out.subsetResult.numRows)
                        .arg(out.openResult.numRows),
                out.openResult.datasetId, out.sessionId, QStringLiteral("open"));
    }
    DiagnosticsManager::instance()->publish(
            DiagnosticsLevel::Info, DiagnosticsCategory::Remote, QStringLiteral("VBT"),
            QStringLiteral("Opened %1 (%2 rows, %3 fields).")
                    .arg(out.openResult.kind)
                    .arg(out.openResult.numRows)
                    .arg(out.openResult.fields.size()),
            out.openResult.datasetId, out.sessionId, QStringLiteral("open"));

    out.valid = true;
    return out;
}

}  // namespace

namespace {

/// Run @p work on a worker thread behind a cancellable progress strip in the
/// window's status bar and hand the result to @p done on the UI thread.
/// Cancelling drops the result: the request cannot be recalled from the
/// server, but the window is never frozen behind it. @p dropped, when given,
/// still receives the result of a cancelled request once the worker returns
/// (to release what the request registered).
template <typename T>
void runWithProgress(QWidget *parent, const QString &title, const QString &label,
                     std::function<T()> work, std::function<void(const T &)> done,
                     std::function<void(const T &)> dropped = {})
{
    auto *window = qobject_cast<QMainWindow *>(parent->window());
    ToolRun *run = ToolRunStrip::statusBarRun(window, u"openRun:"_s + title);
    if (run->running()) {
        // One at a time per kind: a second request would take the first one's strip and
        // drop its answer.
        window->statusBar()->showMessage(title + u" is already running; wait for it or cancel it."_s, 6000);
        return;
    }
    const quint64 runId = run->begin(label);
    const QPointer<ToolRun> runGuard(run);
    auto *watcher = new QFutureWatcher<T>(parent);
    QObject::connect(watcher, &QFutureWatcher<T>::finished, parent,
                     [watcher, runGuard, runId, done, dropped]() {
        const T result = watcher->result();
        watcher->deleteLater();
        if (!runGuard || !runGuard->owns(runId)) {
            if (dropped)
                dropped(result);   // cancelled: nobody opens it
            return;
        }
        runGuard->finish(runId, ToolRun::End::Done);
        done(result);
    });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}

/// "file:///a/b.fits" → "/a/b.fits"; empty for any other scheme.
QString pathFromFileUrl(const QString &url)
{
    if (!url.startsWith(QStringLiteral("file://")))
        return QString();
    QString tail = url.mid(7);
    if (tail.startsWith(QStringLiteral("localhost/")))
        tail = tail.mid(9);
    return QUrl::fromPercentEncoding(tail.toUtf8());
}

}  // namespace

namespace {

/// True for an entry recorded on another backend than this window's (the rule
/// reopenDataset() states): its path means nothing here.
bool recentIsOnAnotherBackend(const RecentDataset &dataset)
{
    if (dataset.source == u"skava"_s || !dataset.backendKnown)
        return false;
    const Settings::SessionBackend *session = Settings::sessionBackend();
    return dataset.backend.isEmpty()   ? session != nullptr
            : dataset.backendIsCluster ? !session || !session->ownsClusterJob
                                                 || session->name != dataset.backend
                                       : !session || session->ownsClusterJob;
}

}  // namespace

void MainWindow::reopenOnItsBackend(const RecentDataset &dataset)
{
    const Settings::SessionBackend *session = Settings::sessionBackend();
    const QString here = session ? session->name : u"the local backend"_s;
    if (dataset.backend.isEmpty()) {
        QMessageBox::information(
                this, u"Reopen %1"_s.arg(dataset.displayName),
                u"%1 was opened on the local backend, and this window runs on %2. Reopen it "
                u"from a VisIVO window on your local backend."_s.arg(dataset.displayName, here));
        return;
    }
    if (dataset.backendIsCluster) {
        QSettings raw(QDir(QDir::home().absoluteFilePath(qApp->applicationName()))
                              .absoluteFilePath(u"Settings.ini"_s),
                      QSettings::IniFormat);
        if (ClusterProfiles::find(raw, dataset.backend).isValid()) {
            QMessageBox box(this);
            box.setWindowTitle(u"Reopen %1"_s.arg(dataset.displayName));
            box.setText(u"%1 is on the cluster %2."_s.arg(dataset.displayName, dataset.backend));
            box.setInformativeText(
                    u"Open a VisIVO window on %1 and reopen it there? This submits the backend "
                    u"job on the cluster; closing that window cancels it. If a window on %1 is "
                    u"already open, reopen the dataset from that one instead."_s.arg(dataset.backend));
            auto *open = box.addButton(u"Open on %1"_s.arg(dataset.backend), QMessageBox::AcceptRole);
            box.addButton(QMessageBox::Cancel);
            box.setDefaultButton(open);
            box.exec();
            if (box.clickedButton() != open)
                return;
            QString error;
            if (!ClusterProfileDialog::openWindowOn(
                        dataset.backend, { u"--reopen-recent"_s, dataset.id }, &error))
                QMessageBox::critical(this, u"Reopen %1"_s.arg(dataset.displayName), error);
            return;
        }
        QMessageBox::information(
                this, u"Reopen %1"_s.arg(dataset.displayName),
                u"%1 was opened on the cluster %2, and there is no cluster profile with that "
                u"name any more. Create it again from the Data Hub: Connect to a cluster…"_s
                        .arg(dataset.displayName, dataset.backend));
        return;
    }
    QMessageBox::information(
            this, u"Reopen %1"_s.arg(dataset.displayName),
            u"%1 was opened on the backend %2, and this window runs on %3. Start VisIVO on %2 "
            u"(--backend) to reopen it."_s.arg(dataset.displayName, dataset.backend, here));
}

void MainWindow::reopenDataset(const RecentDataset &datasetRef)
{
    // A copy, not the reference: the classifier call below waits in a nested
    // event loop, and the Recent row that owns the referenced entry can be
    // rebuilt (and deleted) while it does.
    const RecentDataset dataset = datasetRef;
    // A dataset opened on another backend than this window's: its path means
    // nothing here (a cluster path on the local backend, or the reverse). An
    // entry of unknown backend (saved before backends were recorded) is tried
    // anywhere, as before. Between --backend windows the name is not compared:
    // by default it is host:port, and a tunnel's port changes from run to run.
    // A cluster window and a --backend one are never each other's, whatever
    // their names.
    if (recentIsOnAnotherBackend(dataset)) {
        this->reopenOnItsBackend(dataset);
        return;
    }
    // ── SKAVA-origin entries route through discovery on reopen ──
    // Re-querying SKAVA (rather than reusing the stale local path) lets
    // the operator's file move across nodes, or the visivo-backend at a
    // node be replaced, without breaking the Recent Datasets entry.
    if (dataset.source == u"skava"_s && !dataset.obsId.isEmpty()) {
        // The entry remembers the catalogue it came from and the protocol it
        // was spoken with: the reopen asks that one, even after the settings
        // moved to another service. Older entries ask the current settings.
        const bool sameService = dataset.skavaUrl.isEmpty()
                                 || dataset.skavaUrl == this->settings->getSkavaUrl();
        const QString skavaUrl = dataset.skavaUrl.isEmpty() ? this->settings->getSkavaUrl() : dataset.skavaUrl;
        const QString skavaToken = sameService ? this->settings->getSkavaToken() : QString();
        const auto protocol = SkavaClient::protocolFromString(
                dataset.skavaProtocol.isEmpty() ? this->settings->getSkavaProtocol() : dataset.skavaProtocol);
        // The VO endpoints the entry was made with (empty = derived from the
        // catalogue URL); an older entry that recorded none uses the
        // settings' when it is the current service.
        const QString tapUrl = dataset.skavaEndpointsRecorded ? dataset.skavaTapUrl
                               : sameService                   ? this->settings->getSkavaTapUrl()
                                                               : QString();
        const QString datalinkUrl = dataset.skavaEndpointsRecorded ? dataset.skavaDatalinkUrl
                                    : sameService                   ? this->settings->getSkavaDatalinkUrl()
                                                                    : QString();
        const QString obsId = dataset.obsId;
        const QString name = dataset.displayName;
        runWithProgress<SkavaDatalinkResponse>(
                this, u"Reopen from SKAVA"_s, u"Resolving %1 with SKAVA…"_s.arg(name),
                [skavaUrl, skavaToken, protocol, tapUrl, datalinkUrl, obsId]() {
                    SkavaClient client(skavaUrl, skavaToken);
                    client.setProtocol(protocol);
                    client.setTapUrl(tapUrl);
                    client.setDatalinkUrl(datalinkUrl);
                    return client.getDatalink(obsId);
                },
                [this, obsId, name](const SkavaDatalinkResponse &datalink) {
                    if (!datalink.valid) {
                        QMessageBox::warning(
                                this, u"Reopen from SKAVA"_s,
                                u"Could not reopen '%1':\n\nSKAVA query failed: %2"_s
                                        .arg(name, datalink.error.isEmpty() ? u"unknown error"_s
                                                                            : datalink.error));
                        return;
                    }
                    doOpenSkavaDataset(obsId, datalink);
                });
        return;
    }

    // From here on everything waits on the backend (the classifier, then the
    // open), and a large table takes a while: the main window says so (#159).
    // Each open below holds a scope of its own; this one covers the checks
    // before them and the catalogue path, which reports its end itself.
    visivo::BusyStatus busy(this, visivo::openingTexts(dataset.displayName));

    // A file that is no longer there is said to be missing, before any route
    // is tried: the open route answered a deleted file with "Unsupported file
    // type…", which pointed at a format problem (#150). On the local backend
    // the file is looked for here; a remote backend's classifier says whether
    // the path exists there. Only for entries whose file lives on that
    // backend: a SODA cutout or a node product is on its SKAVA node, and
    // "not found" here would be a confident wrong answer.
    std::optional<BackendClassifyResult> classified;
    if (visivo::recentEntryNamesAFile(dataset.type, dataset.source, dataset.displayName)) {
        const Settings::SessionBackend *remote = Settings::sessionBackend();
        bool missing = false;
        if (!remote) {
            const QString file = visivo::recentEntryFile(dataset.id);
            const visivo::LocalFileState state = visivo::localFileState(file);
            if (state == visivo::LocalFileState::Unreadable) {
                // Perhaps there, behind a folder we may not search: not
                // "deleted", and not worth an open that cannot read it.
                this->recordOpenRefusedHere(dataset.id);
                busy.finish(visivo::BusyOutcome::Failed, u"it cannot be read"_s);
                QMessageBox box(QMessageBox::Warning, u"Cannot read file"_s,
                                u"“%1” cannot be read: a folder on the way to\n%2\n"
                                u"cannot be opened (permissions)."_s.arg(dataset.displayName, file),
                                QMessageBox::Ok, this);
                box.setTextFormat(Qt::PlainText);
                box.exec();
                return;
            }
            missing = state == visivo::LocalFileState::Missing;
        } else {
            BackendClient client(this->settings->getBackendUrl(),
                                 this->settings->getBackendToken());
            classified = client.classifyFile(dataset.id);
            missing = visivo::classifierSaysNotFound(classified->valid, classified->error);
        }
        if (missing) {
            busy.finish(visivo::BusyOutcome::Failed, u"the file is no longer there"_s);
            this->offerToForgetMissingRecent(dataset, remote ? remote->name : QString());
            return;
        }
    }

    if (dataset.type == u"cube"_s || dataset.type == u"image"_s) {
        // The stored type is what the file was opened as at the time, not what
        // it is: an entry written before the classifier knew a 3-component
        // velocity field (or by a route that skipped it) says "image", and the
        // image viewer shows one plane of one component as an empty picture.
        // Ask the classifier again; only a velocity field changes route, so
        // every cube and image reopens exactly as before.
        if (!classified) {
            BackendClient client(this->settings->getBackendUrl(),
                                 this->settings->getBackendToken());
            classified = client.classifyFile(dataset.id);
        }
        const BackendClassifyResult &verdict = *classified;
        if (verdict.valid && verdict.opener == u"velocity"_s) {
            openVelocityFieldPath(dataset.id);
        } else {
            doOpenDataPath(dataset.id);
        }
    } else if (dataset.type == u"velocity"_s) {
        openVelocityFieldPath(dataset.id);
    } else if (dataset.type == u"catalogue"_s) {
        doOpenCataloguePath(dataset.id);
    } else if (dataset.type == u"vbt"_s || dataset.type == u"vbt-volume"_s) {
        // Recorded before VBT tables opened in the 3-D catalogue viewer (points)
        // and as cubes (volumes), issue #83: through the classifier, as File ▸ Open.
        dispatchOpenForPath(dataset.id);
    } else if (dataset.type == u"hips"_s) {
        openHiPS();
        busy.finish(visivo::BusyOutcome::Done);
    } else {
        busy.finish(visivo::BusyOutcome::Failed);
        QMessageBox::information(
                this, u"Cannot reopen"_s,
                QStringLiteral("Reopening '%1' (type: %2) is not yet supported.")
                        .arg(dataset.displayName, dataset.type));
    }
}


void MainWindow::showGasPhaseDiagram(const RecentDataset &datasetRef)
{
    // A copy: the Recent row that owns the reference can be rebuilt while the backend answers.
    const RecentDataset dataset = datasetRef;
    const QString title = u"Phase diagram of all gas"_s;
    if (recentIsOnAnotherBackend(dataset)) {
        // Its path means nothing on this backend; reopenOnItsBackend() would reopen the
        // particles, not the diagram.
        const Settings::SessionBackend *session = Settings::sessionBackend();
        QMessageBox::information(
                this, title,
                u"%1 was opened on %2, and this window runs on %3. Use ρ–T from a VisIVO "
                u"window on that backend."_s.arg(
                        dataset.displayName,
                        dataset.backend.isEmpty() ? u"the local backend"_s : dataset.backend,
                        session ? session->name : u"the local backend"_s));
        return;
    }
    const QString url = this->settings->getBackendUrl();
    const QString token = this->settings->getBackendToken();
    const QString path = dataset.id;
    // The backend registers the gas where it is in the snapshot's files: no
    // particle is read here, and no 3-D window is built.
    runWithProgress<BackendCatalogueInfo>(
            this, title, u"Reading %1 on the backend…"_s.arg(dataset.displayName),
            [url, token, path]() {
                BackendClient client(url, token);
                return client.openCatalogue(path, visivo::catalogueFormatForPath(path));
            },
            [this, dataset, title, url, token](const BackendCatalogueInfo &info) {
                if (!info.valid) {
                    QMessageBox::warning(this, title,
                                         u"%1 could not be opened: %2"_s.arg(
                                                 dataset.displayName, info.error));
                    return;
                }
                const visivo::profiles::GasPhasePreset preset =
                        visivo::profiles::gasPhasePreset(info.format, info.component);
                if (!preset.available) {
                    // Registered for the diagram only: nobody holds it, so it goes now.
                    SimulationDiagnosticsDialog::closeDatasetInBackground(
                            url, token, info.sessionId, info.datasetId);
                    QMessageBox::information(this, title, preset.unavailableReason);
                    return;
                }
                QStringList numeric;
                for (const BackendCatalogueFieldInfo &field : info.fields)
                    if (field.type != u"string"_s)
                        numeric << field.name;
                auto *dialog = new SimulationDiagnosticsDialog(url, token, info.sessionId,
                                                               info.datasetId, numeric, {}, this);
                // The registration is the dialog's own: it closes it with itself.
                dialog->setOwnsDataset(true);
                dialog->setGasPhasePreset(preset, dataset.displayName);
                dialog->show();
                dialog->raise();
                dialog->activateWindow();
            },
            // Cancelled while the backend read the gas: its registration is nobody's.
            [url, token](const BackendCatalogueInfo &info) {
                if (info.valid)
                    SimulationDiagnosticsDialog::closeDatasetInBackground(
                            url, token, info.sessionId, info.datasetId);
            });
}

void MainWindow::offerToForgetMissingRecent(const RecentDataset &dataset, const QString &where)
{
    // A failed open like any other, refused before any route: listed in the
    // Data Hub's "Last 5 jobs", before the box, whose reading time is not the
    // open's.
    this->recordOpenRefusedHere(dataset.id);
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(u"File not found"_s);
    box.setTextFormat(Qt::PlainText);
    box.setText(visivo::recentMissingText(dataset.displayName, dataset.id, where));
    box.setInformativeText(u"Remove it from Recent Datasets?"_s);
    auto *forget = box.addButton(u"Remove from Recent Datasets"_s, QMessageBox::DestructiveRole);
    // Keep by default: removing is not undone, and Return should not do it.
    box.setDefaultButton(box.addButton(u"Keep"_s, QMessageBox::RejectRole));
    box.exec();
    if (box.clickedButton() != forget || !this->recentMgr)
        return;
    // Only the entry clicked: the same path recorded on another backend is
    // another file, and an old entry of unknown backend is one entry too.
    this->recentMgr->removeEntry(dataset);
}


void MainWindow::openData()
{
    // All datasets are opened via the backend. The backend may be a localhost
    // instance or a remote server — that distinction is a deployment detail,
    // not a client-side mode. There is no "local FITS open" path.
    //
    // Reachable only from the Data Hub's old action grid, which nothing builds
    // any more (the quick-actions list offers one "Open…" instead). It is kept
    // wired rather than half-deleted, so it has to behave like the others: its
    // browser offers every kind of file, and since any file can be picked
    // there, the selection goes through the classifier rather than straight to
    // the FITS/HDF5 route.
    BackendClient client(this->settings->getBackendUrl(), this->settings->getBackendToken());
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open a dataset: the backend is not reachable.\n\n"
                u"Start a local backend or configure a remote backend URL in Settings, "
                u"then try again.\n\nError: %1"_s.arg(health.error.isEmpty()
                                                              ? u"No response"_s
                                                              : health.error));
        return;
    }

    RemoteFileBrowserDialog dialog(client.baseUrl(), client.token(), this);
    // The same types as File ▸ Open…, starting on All supported files.
    dialog.setMainOpenFileTypes();
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString path = dialog.selectedFilePath();
    if (path.isEmpty()) {
        return;
    }

    dispatchOpenForPath(path);
}


void MainWindow::doOpenSkavaDataset(const QString &obsId,
                                      const SkavaDatalinkResponse &datalink,
                                      const QString &preferredNode)
{
    // Backend-aware routing per docs/technical/design/distributed-backend-design.md §4.2: the
    // registered backends matching SKAVA's visivo-backend descriptors, in
    // SKAVA's ranking order (the node the user asked for first), each with
    // the address of the dataset's copy on THAT node. A backend that refuses
    // is followed by the next; the download is the last resort.
    const SkavaRouting routing = routeSkavaCandidates(this->settings, datalink, preferredNode);
    openSkavaOnCandidate(obsId, datalink, routing.candidates, 0, routing.skipped);
}

void MainWindow::openSkavaOnCandidate(const QString &obsId,
                                      const SkavaDatalinkResponse &datalink,
                                      const QList<SkavaRoute> &candidates, int index,
                                      const QStringList &reasons)
{
    if (index >= candidates.size()) {
        openSkavaWithoutRoute(obsId, datalink, reasons);
        return;
    }
    const SkavaRoute route = candidates[index];
    this->setActiveBackendBadge(route.node, route.rankReason);
    const QString url = route.node.url;
    const QString token = route.node.token;
    const QString accessUrl = route.accessUrl;
    const QString skavaToken = this->settings->getSkavaToken();
    const QString fsPath = pathFromFileUrl(accessUrl);
    const QString nodeLabel = route.node.name.isEmpty() ? route.node.id : route.node.name;
    if (index > 0)
        this->statusBar()->showMessage(
                u"%1 could not open %2; trying %3…"_s.arg(reasons.last().section(u": "_s, 0, 0), obsId, nodeLabel),
                8000);

    runWithProgress<BackendOpenDatasetResult>(
            this, u"Open from SKAVA"_s,
            u"Opening %1 on %2…"_s.arg(obsId, nodeLabel),
            [url, token, obsId, accessUrl, fsPath, skavaToken]() {
                BackendClient client(url, token);
                // A file:// replica is opened in place; an http one is fetched
                // by the node's own backend, which sits next to it.
                return fsPath.isEmpty()
                        ? client.openDatasetFromUrl(accessUrl, obsId, skavaToken)
                        : client.openSkavaDataset(obsId, accessUrl);
            },
            [this, url, token, obsId, datalink, candidates, index, reasons, route, fsPath, nodeLabel](
                    const BackendOpenDatasetResult &opened) {
                if (!opened.valid) {
                    qWarning().noquote() << u"[skava] backend %1 refused open: %2"_s.arg(
                            route.node.id, opened.error);
                    this->setActiveBackendBadge(this->settings->getLocalBackend());
                    QStringList next = reasons;
                    next << u"%1: %2"_s.arg(nodeLabel, opened.error.isEmpty()
                                                           ? u"the backend refused the open"_s
                                                           : opened.error);
                    // The next node in SKAVA's ranking that holds a replica.
                    openSkavaOnCandidate(obsId, datalink, candidates, index + 1, next);
                    return;
                }
                if (index > 0)
                    this->statusBar()->showMessage(
                            u"%1 opened on %2 (fallback: %3)"_s.arg(obsId, nodeLabel, reasons.last()), 15000);
                const QString displayPath = !fsPath.isEmpty() ? fsPath : obsId;
                BackendClient client(url, token);
                // The viewer and the session context read the client's own session id,
                // which a fresh client lacks: hand it the one the open was made in.
                client.setSessionId(opened.sessionId);
                openViewerFromOpenedDataset(displayPath, opened, client);
                // Re-record as a SKAVA entry so the next reopen goes through
                // discovery instead of a path that may have moved: the
                // catalogue it came from, the replica and the node that served it.
                if (this->recentMgr) {
                    // Only this window's entry for the path: the same path on
                    // another backend is another dataset.
                    const Settings::SessionBackend *session = Settings::sessionBackend();
                    this->recentMgr->remove(displayPath, session ? session->name : QString());
                    RecentDataset entry;
                    entry.id = QStringLiteral("skava:") + obsId;
                    entry.displayName = !fsPath.isEmpty() ? QFileInfo(fsPath).fileName() : displayPath;
                    entry.type = opened.kind;
                    entry.source = u"skava"_s;
                    entry.obsId = obsId;
                    // The catalogue that answered (a reopen may have asked the
                    // one the entry remembered, not the settings' current one).
                    entry.skavaUrl = datalink.catalogueUrl.isEmpty() ? this->settings->getSkavaUrl()
                                                                     : datalink.catalogueUrl;
                    entry.skavaProtocol = datalink.protocol.isEmpty() ? this->settings->getSkavaProtocol()
                                                                      : datalink.protocol;
                    entry.skavaEndpointsRecorded = !datalink.catalogueUrl.isEmpty();
                    entry.skavaTapUrl = datalink.tapUrl;
                    entry.skavaDatalinkUrl = datalink.datalinkUrl;
                    entry.accessUrl = route.accessUrl;
                    entry.servedBy = route.nodeCode;
                    this->recentMgr->record(entry);
                }
            });
}

void MainWindow::openSkavaWithoutRoute(const QString &obsId,
                                         const SkavaDatalinkResponse &datalink,
                                         const QStringList &reasons)
{
    // An http(s) copy can be fetched by the local backend.
    if (datalink.primaryAccessUrl.startsWith(u"http"_s)) {
        doOpenDataFromUrl(datalink.primaryAccessUrl, obsId, this->settings->getSkavaToken());
        return;
    }
    // A file:// copy exists only on its node's disk: only the backend there
    // can open it, and the local backend could not even read the URL.
    const QString why = reasons.isEmpty() ? QString()
                                          : u"\n\n• "_s + reasons.join(u"\n• "_s);
    // Two things the user can fix from here, for the first descriptor that
    // could serve this dataset (its node lists a replica): a node with no
    // registered backend (register it — design §4.2 step 5), or a registered
    // backend the node wants a token for and has none (enter it).
    enum class Fix { None, Register, Token };
    Fix fix = Fix::None;
    BackendNode node;
    const SkavaVisivoBackendDescriptor *offer = nullptr;
    const auto registry = this->settings->getBackendNodes();
    const bool autoToken = !BackendClient::readTokenFile().isEmpty();
    for (const auto &desc : datalink.visivoBackends) {
        if (desc.endpoint.isEmpty() || datalink.accessUrlForNode(desc.nodeCode).isEmpty())
            continue;
        const int idx = findRegisteredBackend(registry, desc);
        if (idx < 0) {
            fix = Fix::Register;
            offer = &desc;
            node.id = u"src-"_s + desc.nodeCode.toLower();
            node.name = desc.nodeCode;
            node.url = desc.endpoint;
            node.srcCode = desc.nodeCode;
            break;
        }
        if (desc.requiresAuth && registry[idx].token.isEmpty()
            && !(autoToken && BackendClient::isLocalBackendUrl(registry[idx].url))) {
            fix = Fix::Token;
            offer = &desc;
            node = registry[idx];          // update this entry, never a duplicate
            break;
        }
    }
    QMessageBox box(this);
    box.setIcon(QMessageBox::Information);
    box.setWindowTitle(u"Open from SKAVA"_s);
    box.setText(u"“%1” is stored on an SRC node and can only be opened by the VisIVO "
                u"backend running there."_s.arg(obsId));
    QString detail = u"No registered backend can open it."_s;
    if (fix == Fix::Register)
        detail = u"SKAVA advertises a backend for node %1 at %2, which is not registered in "
                 u"Settings ▸ Backends."_s.arg(offer->nodeCode, offer->endpoint);
    else if (fix == Fix::Token)
        detail = u"The backend of node %1 (registered as “%2”) requires a token, and none is "
                 u"set."_s.arg(offer->nodeCode, node.name.isEmpty() ? node.id : node.name);
    box.setInformativeText(detail + why);
    QPushButton *fixBtn = nullptr;
    if (fix != Fix::None)
        fixBtn = box.addButton(fix == Fix::Register ? u"Register backend…"_s : u"Enter backend token…"_s,
                               QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Close);
    box.exec();
    if (fix == Fix::None || box.clickedButton() != fixBtn)
        return;
    if (offer->requiresAuth) {
        bool ok = false;
        const QString token = QInputDialog::getText(
                this, u"Backend token"_s,
                u"Token for the VisIVO backend of node %1:"_s.arg(offer->nodeCode),
                QLineEdit::Password, QString(), &ok);
        if (!ok || token.isEmpty())
            return;
        node.token = token;
    }
    this->settings->upsertBackendNode(node);
    doOpenSkavaDataset(obsId, datalink);   // routes through the new backend
}


void MainWindow::openBackendProductFits(const QString &backendUrl, const QString &backendToken,
                                          const QString &path, const QString &displayName)
{
    BackendClient client(backendUrl, backendToken);
    const auto opened = client.openDataset(path);
    if (!opened.valid) {
        QMessageBox::critical(
                this, u"Could not open product"_s,
                opened.error.isEmpty() ? u"Backend returned no error detail."_s : opened.error);
        return;
    }
    openViewerFromOpenedDataset(path, opened, client);
    // A field of a VBT volume was recorded there as "volume · field". A
    // product computed on a SKAVA node lives there, not on this window's
    // backend: recorded as such, so a reopen does not look for it here.
    if (this->recentMgr && opened.fieldName.isEmpty()) {
        const auto trimmed = [](QString u) {
            while (u.endsWith(u'/'))
                u.chop(1);
            return u;
        };
        const bool here = trimmed(backendUrl) == trimmed(this->settings->getBackendUrl());
        this->recentMgr->record(path, displayName, opened.kind, here ? u"remote"_s : u"node"_s);
    }
}

SourceFindDialog *MainWindow::openSourceFinder(const QString &backendUrl, const QString &backendToken,
                                               const QString &sessionId, const QString &datasetId)
{
    if (datasetId.isEmpty()) {
        QMessageBox::information(this, u"Source Finding"_s,
                u"Open a spectral cube first."_s);
        return nullptr;
    }
    // Shared ownership: the dialog's async SoFiA run captures a copy of this
    // shared_ptr, so the client survives an early dialog close (no use-after-free)
    // and is freed when the last holder — dialog or in-flight worker — releases it.
    auto client = std::make_shared<BackendClient>(backendUrl, backendToken);
    client->setSessionId(sessionId);   // resolve the dataset in the right session
    auto *dlg = new SourceFindDialog(client, datasetId, this);
    // Open the SoFiA-2 mask cube in the 3D viewer (mask → 3D inspection of the
    // detections) on the same node backend that ran the source finder.
    QObject::connect(dlg, &SourceFindDialog::openMaskCubeRequested, this,
                     [this, backendUrl, backendToken](const QString &maskPath) {
                         this->openBackendProductFits(backendUrl, backendToken, maskPath,
                                                      u"SoFiA mask cube"_s);
                     });
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->show();   // non-modal — consistent with the other tool dialogs
    dlg->raise();
    dlg->activateWindow();
    return dlg;
}


void MainWindow::doOpenDataFromUrl(const QString &url, const QString &obsId,
                                     const QString &remoteBearerToken)
{
    if (url.trimmed().isEmpty()) {
        QMessageBox::warning(this, u"SKAVA"_s,
                u"No access URL was returned by SKAVA for this dataset."_s);
        return;
    }
    this->setActiveBackendBadge(this->settings->getLocalBackend());
    const QString backendUrl = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();
    struct Outcome { bool reachable{ false }; QString healthError; BackendOpenDatasetResult opened; };
    runWithProgress<Outcome>(
            this, u"Open from SKAVA"_s,
            u"Downloading %1 through the local backend…"_s.arg(obsId.isEmpty() ? url : obsId),
            [backendUrl, backendToken, url, obsId, remoteBearerToken]() {
                Outcome o;
                BackendClient client(backendUrl, backendToken);
                const auto health = client.health();
                o.reachable = health.ok;
                o.healthError = health.error;
                if (o.reachable)
                    o.opened = client.openDatasetFromUrl(url, obsId, remoteBearerToken);
                return o;
            },
            [this, backendUrl, backendToken, url, obsId](const Outcome &o) {
                if (!o.reachable) {
                    QMessageBox::critical(this, u"Backend unavailable"_s,
                            u"Cannot download the SKAVA dataset: the VisIVO backend is "
                            u"not reachable.\n\nError: %1"_s.arg(
                                    o.healthError.isEmpty() ? u"No response"_s : o.healthError));
                    return;
                }
                if (!o.opened.valid) {
                    QMessageBox::critical(this, u"Open from SKAVA"_s,
                            u"Could not open the dataset:\n\n%1"_s.arg(
                                    o.opened.error.isEmpty() ? u"unknown error"_s : o.opened.error));
                    return;
                }
                // Display name: the obs_id, so titles and Recent Datasets read well.
                BackendClient client(backendUrl, backendToken);
                // The viewer and the session context read the client's own session id,
                // which a fresh client lacks: hand it the one the open was made in.
                client.setSessionId(o.opened.sessionId);
                openViewerFromOpenedDataset(obsId.isEmpty() ? url : obsId, o.opened, client);
            });
}


void MainWindow::openDatasetPath(const QString &path)
{
    // Entry point for the desktop (Finder / file manager / command line). The
    // backend opens the file by PATH. On the local backend it has to be a
    // readable local file; saying so here is better than the backend's
    // generic "could not open". On a remote backend (--backend,
    // --connect-cluster) the path is
    // the backend's: it opens there, and the backend says whether it exists.
    const bool remote = Settings::sessionBackend() != nullptr;
    const QFileInfo info(path);
    if (!remote && (!info.exists() || !info.isFile() || !info.isReadable())) {
        // A failed open like any other: listed in the Data Hub's "Last 5 jobs",
        // also when a later launch handed the path over (#150).
        this->recordOpenRefusedHere(path);
        QMessageBox::warning(this, u"Cannot open file"_s,
                             u"“%1” is not a readable file."_s.arg(path));
        return;
    }
    this->show();
    this->raise();
    this->activateWindow();
    // Through the CLASSIFIER, exactly like File ▸ Open…. This entry point used
    // to call doOpenDataPath() directly, which is the FITS/HDF5 route: a
    // double-clicked IPAC table, .speck, CSV, VOTable or VisIVO Binary Table was
    // answered with "Unsupported file type. Expected FITS (.fits, .fit) or HDF5"
    // although the application opens every one of them from its own Open dialog.
    // Whatever the desktop hands over goes through the same single decision.
    this->dispatchOpenForPath(remote ? path : info.absoluteFilePath());
}

QElapsedTimer MainWindow::openRequestedAt(const QString &path) const
{
    if (this->m_openRequestClock.isValid() && this->m_openRequestPath == path)
        return this->m_openRequestClock;
    QElapsedTimer now;
    now.start();
    return now;
}

void MainWindow::refreshDataHubAfterOpen()
{
    // "Last 5 jobs" is polled every 4 s, and not at all while a dialog is up
    // (DataHubWidget::refreshStatus). A failed open is answered by a message
    // box, so the polls during the open listed nothing yet and the ones while
    // the box was up were skipped: closing the box left the failure out of the
    // list until the next poll came round, which read as the job not having
    // been recorded at all (#133). Queued, so it runs once the open (and its
    // box) has returned.
    QPointer<DataHubWidget> hub = this->dataHub;
    if (hub)
        QTimer::singleShot(0, hub, &DataHubWidget::refreshStatus);
}

namespace {

/// A catalogue's open ends inside its window's constructor: the viewer is on
/// screen when it returns, or the first load failed and said so in a box,
/// whose reading time is not the open's.
void noteCatalogueOpenEnded(OpenRecord *record, const vtkWindowCatalogue3D *win)
{
    if (!record)
        return;
    const bool opened = win && win->catalogueOpened();
    noteOpenEnded(record, opened ? u"done"_s : u"failed"_s);
    if (win && win->openFailedAtMs() >= 0)
        record->endedMs = win->openFailedAtMs();
    // The byte-order question's time is the user's (issue #165).
    if (win)
        record->excludedMs += win->byteOrderPromptMs();
}

}   // namespace

OpenRecord MainWindow::startOpenRecord(const QString &path, const QElapsedTimer &requestedAt) const
{
    OpenRecord record;
    record.path = path;
    record.requestedMs = QDateTime::currentMSecsSinceEpoch()
            - (requestedAt.isValid() ? requestedAt.elapsed() : 0);
    record.backendUrl = this->settings->getBackendUrl();
    record.backendToken = this->settings->getBackendToken();
    return record;
}

void MainWindow::recordOpenRefusedHere(const QString &path, qint64 requestedMs)
{
    OpenRecord record = this->startOpenRecord(path, QElapsedTimer());
    if (requestedMs >= 0)
        record.requestedMs = std::min(requestedMs, record.requestedMs);
    noteOpenEnded(&record, u"failed"_s);
    this->endOpenRecord(record);
}

void MainWindow::endOpenRecord(const OpenRecord &record)
{
    if (record.record && this->dataHub) {
        visivo::ClientOpen open;
        open.path = record.path;
        open.status = record.status;
        open.finishedMs = record.endedMs >= 0 ? record.endedMs : QDateTime::currentMSecsSinceEpoch();
        // Less the time spent choosing a viewer, which is not the open's.
        open.requestedMs = std::min(open.finishedMs, record.requestedMs + record.excludedMs);
        open.reachedBackend = record.reachedBackend;
        open.backendUrl = record.backendUrl;
        open.backendToken = record.backendToken;
        this->dataHub->recordClientOpen(open);
    }
    this->refreshDataHubAfterOpen();
}

bool MainWindow::decompressBeforeOpen(const BackendClient &client, const QString &path,
                                      OpenRecord *record)
{
    // The Data Hub polls the backend every few seconds; looked at only then,
    // its job list read "Idle" through the start of a decompression.
    QPointer<DataHubWidget> hub = this->dataHub;
    const auto refreshHub = [hub]() {
        if (hub)
            QTimer::singleShot(0, hub, &DataHubWidget::refreshStatus);
    };
    // Its own progress strip (with Cancel) says what happens meanwhile: the busy indicator's
    // "Opening…" steps aside from the moment the backend has a decompress task.
    std::optional<visivo::BusyPause> ownProgress;
    if (BackendClient::isCompressedFitsName(path))
        noteOpenReachedBackend(record);
    if (!m_decompressRun) {
        m_decompressRun = new ToolRun(this);
        ToolRunStrip::inStatusBar(this, m_decompressRun);
    }
    // A new open starts from a clean strip: the reason an earlier decompression failed with
    // would otherwise stay on it (a plain open, or a cached copy, never begins a run here).
    // A run still in flight is left alone.
    m_decompressRun->reset();
    const auto taskStarted = [&]() {
        // A compressed file is decompressed by a backend task, which the backend lists as
        // "decompress": the open has reached it.
        noteOpenReachedBackend(record);
        ownProgress.emplace();
        refreshHub();
    };
    const visivo::DecompressBeforeOpenResult r = visivo::decompressBeforeOpen(
            m_decompressRun, client, path, this->openRequestedAt(path), taskStarted);
    ownProgress.reset();
    if (r.proceed)
        return true;
    if (r.cancelled)
        noteOpenEnded(record, u"cancelled"_s);
    if (r.busy) {
        noteOpenReachedBackend(record, false);   // refused here, before any task
        noteOpenEnded(record, u"failed"_s);
    }
    if (r.cancelled) {
        // Asked for: said in the status bar, not raised as an error.
        this->statusBar()->showMessage(
                u"Opening %1 cancelled while it was being decompressed."_s.arg(
                        QFileInfo(path).fileName()),
                8000);
        return false;
    }
    if (r.busy) {
        // Not a modal box: its event loop would run inside the first file's
        // wait, and that file could not open until the box was dismissed.
        // The first file's progress strip is in this status bar, with its Cancel.
        this->statusBar()->showMessage(r.error, 10000);
        return false;
    }
    noteOpenEnded(record, u"failed"_s);
    // A failure is said on the strip, not in a box: nothing here needs a choice. A run that
    // failed already carries its reason; one refused before it began gets it now.
    if (!r.ranOnStrip)
        m_decompressRun->finish(
                m_decompressRun->begin(u"Opening %1"_s.arg(QFileInfo(path).fileName())),
                ToolRun::End::Failed, r.error);
    return false;
}

void MainWindow::reportOpenFailureOnStrip(const QString &path, const QString &reason)
{
    // A decompression or open in flight keeps the strip; the failure is then said in the status bar.
    if (!m_openRun) {
        m_openRun = new ToolRun(this);
        ToolRunStrip::inStatusBar(this, m_openRun);
    }
    if (m_openRun->running()) {
        this->statusBar()->showMessage(reason, 15000);
        return;
    }
    m_openRun->finish(m_openRun->begin(u"Opening %1"_s.arg(QFileInfo(path).fileName())),
                      ToolRun::End::Failed, reason);
}

bool MainWindow::doOpenDataPath(const QString &path, OpenRecord *continued)
{
    // A variable of an output a cube window already lists (#798) is shown in a pane of that
    // window, not opened in another: one window per output.
    for (QWidget *w : QApplication::topLevelWidgets()) {
        auto *cube = qobject_cast<vtkWindowCube *>(w);
        if (!cube || !cube->hasVariable(path, this->settings->getBackendUrl()))
            continue;
        // On screen first: a pane is given to a window that is shown.
        if (cube->isMinimized())
            cube->showNormal();
        else
            cube->show();
        cube->raise();
        cube->activateWindow();
        if (cube->showVariable(path))
            return true;
    }
    // Succeeded or failed, the job list should say so at once. Continuing the
    // dispatcher's open, that open records (from its click); called on its
    // own, this one does, from now (not from another open's clock, which may
    // be on the same path).
    // Declared before the record it is attached to, so it outlives it.
    visivo::BusyStatus busy(this, visivo::openingTexts(visivo::datasetDisplayName(path)));
    OpenRecord own = this->startOpenRecord(path, QElapsedTimer());
    OpenRecord *const record = continued ? continued : &own;
    if (!record->busy)
        record->busy = &busy;
    // A caller's record must not keep pointing at this frame's indicator.
    const auto detachBusy = qScopeGuard([record, &busy]() {
        if (record->busy == &busy)
            record->busy = nullptr;
    });
    const auto refreshJobs = qScopeGuard([this, continued, &own]() {
        if (!continued)
            this->endOpenRecord(own);
    });
    this->setActiveBackendBadge(this->settings->getLocalBackend());
    BackendClient client(this->settings->getBackendUrl(), this->settings->getBackendToken());
    const auto health = client.health();
    if (!health.ok) {
        noteOpenEnded(record, u"failed"_s);
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open a dataset: the backend is not reachable.\n\n"
                u"Error: %1"_s.arg(health.error.isEmpty() ? u"No response"_s : health.error));
        return false;
    }

    if (!this->decompressBeforeOpen(client, path, record))
        return false;
    noteOpenReachedBackend(record);
    // An open the user starts: a VBT is read as the backend was last told,
    // and warned again when its header looks wrong (issue #165).
    client.setUseRememberedVbtByteOrder(false);
    // The open itself has its place on the strip: a large file takes a while to read. The
    // backend was just found alive, so the request may wait longer than the default.
    // Opens can overlap (the waits run event loops): the strip belongs to the first one in
    // flight, and a later one says its outcome in the status bar.
    if (!m_openRun) {
        m_openRun = new ToolRun(this);
        ToolRunStrip::inStatusBar(this, m_openRun);
    }
    ToolRun *const openRun = m_openRun->running() ? nullptr : m_openRun;
    const quint64 openRunId =
            openRun ? openRun->begin(u"Opening %1"_s.arg(QFileInfo(path).fileName())) : 0;
    const auto endOpenRun = [this, openRun, openRunId](ToolRun::End how, const QString &note) {
        if (openRun && openRun->finish(openRunId, how, note))
            return;
        if (how == ToolRun::End::Failed)   // no strip of its own: a failure is still said
            this->statusBar()->showMessage(note, 15000);
    };
    client.setPatientOpen(true);
    auto opened = client.openDataset(path, /*alreadyDecompressed=*/true);
    client.setUseRememberedVbtByteOrder(true);
    // A VBT volume whose values look like the other byte order than its header
    // says (issue #165): ask, and open it again in the order chosen (remembered:
    // the volume's other fields open the same way).
    if (opened.valid
        && visivo::askVbtByteOrder(this, client.baseUrl(), path, opened.byteOrderWarning,
                                   opened.byteOrder, &record->excludedMs)) {
        // The first answer's dataset is closed by the backend as the order
        // changes: no orphan is left behind.
        opened = client.openDataset(path, /*alreadyDecompressed=*/true);
    }
    client.setPatientOpen(false);   // the viewer's own requests keep their timeouts
    if (!opened.valid) {
        // The formats hint only where the format may be the problem: no reason
        // given, or the backend's own "Unsupported file type." (its start: the
        // rest of a message may hold a file name such as star_formation.fits).
        // After a specific reason ("The file … is truncated …") it pointed at
        // a conversion that would not help.
        const bool formatMayBeWrong = opened.error.isEmpty()
                || opened.error.startsWith(u"Unsupported file type"_s);
        QString text = u"The backend could not open this dataset.\n\n%1"_s.arg(
                opened.error.isEmpty() ? u"Backend returned no error detail."_s : opened.error);
        if (formatMayBeWrong)
            text += u"\n\nSupported formats: FITS (image, cube). For HDF5, Gadget, VOTable, "
                    u"or simulation data, convert with VisIVOServer first."_s;
        noteOpenEnded(record, u"failed"_s);
        // On the strip, not in a box: there is nothing to choose. Its tooltip has the whole text.
        endOpenRun(ToolRun::End::Failed,
                   u"Could not open %1: %2"_s.arg(QFileInfo(path).fileName(), text.simplified()));
        return false;
    }
    endOpenRun(ToolRun::End::Done, {});
    openViewerFromOpenedDataset(path, opened, client, record);
    return true;
}


void MainWindow::wireImageViewerProducts(vtkWindowImage *window,
                                         const QString &backendUrl,
                                         const QString &backendToken,
                                         const QString &sessionId,
                                         const QString &datasetId)
{
    // The single-map tools that used to live in the Data Hub's Science menu.
    // Each viewer's own context is captured here, so they act on THAT image
    // rather than on whichever dataset was opened last.
    //
    // Every path that constructs a vtkWindowImage must come through here.
    // Wiring it inline in the generic open path left the VLKB inventory's own
    // window (openVlkbImageLayer) with enabled actions whose signals nobody
    // answered, so the tools did nothing at all.
    if (!window)
        return;
    // Each result goes back to the window that asked for it, which records it in
    // its own Session Data. Without that the figure existed only in a message
    // box and the metrics only in a dialog, in a window whose tree stayed empty.
    QPointer<vtkWindowImage> owner(window);
    QObject::connect(window, &vtkWindowImage::publicationFigureRequested, this,
                     [this, owner, backendUrl, backendToken, sessionId, datasetId]() {
                         if (!owner)
                             return;
                         // Which image it draws is asked first (#892): the selected layer,
                         // the base image or the blend, not always the base image.
                         const auto source = owner->askFigureSource();
                         // The question is modal: the window may be gone when it ends.
                         if (!source || !owner)
                             return;
                         const visivo::figure::Context ctx = owner->publicationFigureContext(source);
                         if (ctx.cancelled)
                             return;
                         const QString drawn = ctx.sourceLabel, drawnId = ctx.sourceId;
                         this->runPublicationFigure(
                                 backendUrl, backendToken, sessionId, datasetId, ctx,
                                 [owner, drawn, drawnId](const QString &outputPath,
                                                         const QVariantMap &options) {
                                     if (owner)
                                         owner->recordPublicationFigure(outputPath, options, drawn,
                                                                        drawnId);
                                 });
                     });
    // "Open this file on its own", which is the one thing a viewer cannot do for
    // itself. What the file is decides which viewer receives it: a layer that
    // turned out to be somewhere else is an image, a catalogue query's result is
    // a table, and dispatchOpenForPath knows the difference.
    QObject::connect(window, &vtkWindowImage::openInOwnWindowRequested, this,
                     [this](const QString &path) { this->dispatchOpenForPath(path); });
    // Its base image was removed (#577): the window is rebuilt on the next layer.
    QObject::connect(window, &vtkWindowImage::rebuildOnLayerRequested, this,
                     [this, window = QPointer<vtkWindowImage>(window)](
                             const QString &path, const QStringList &layerPaths,
                             const QStringList &layerLabels,
                             const QList<visivo::removal::LayerDisplay> &layerDisplays,
                             const visivo::removal::LayerDisplay &baseDisplay) {
                         if (window)
                             this->rebuildImageWindowOn(window, path, layerPaths, layerLabels,
                                                        layerDisplays, baseDisplay);
                     });
    QObject::connect(window, &vtkWindowImage::openBackendFitsRequested, this,
                     [this, backendUrl, backendToken](const QString &path, const QString &label) {
                         this->openBackendProductFits(backendUrl, backendToken, path, label);
                     });
    QObject::connect(window, &vtkWindowImage::imageQualityRequested, this,
                     [this, owner, backendUrl, backendToken, sessionId, datasetId]() {
                         this->runImageQuality(
                                 backendUrl, backendToken, sessionId, datasetId,
                                 [owner](const QVariantMap &metrics) {
                                     if (owner)
                                         owner->recordImageQuality(metrics);
                                 });
                     });
}

void MainWindow::adoptSessionContext(const QString &backendUrl, const QString &backendToken,
                                     const QString &sessionId, const QString &datasetId,
                                     int depth, const QString &spectralAxisType,
                                     const QString &spectralAxisUnit)
{
    // The Data Hub keeps a SESSION, not a "current dataset": its Combine
    // entries pick their inputs from the session list. The per-dataset tools
    // that used to read these members live in the viewers now and receive the
    // context of the window that asks.
    m_sciBackendUrl        = backendUrl;
    m_sciSessionId         = sessionId;
    m_sciToken             = backendToken;
    m_sciDatasetId         = datasetId;
    m_sciDepth             = depth > 0 ? depth : 1;
    m_sciSpectralAxisType  = spectralAxisType;
    m_sciSpectralAxisUnit  = spectralAxisUnit;
    this->refreshCombineMenuState();
}

void MainWindow::openViewerFromOpenedDataset(const QString &openedPath,
                                              const BackendOpenDatasetResult &opened,
                                              const BackendClient &client,
                                              OpenRecord *record,
                                              vtkWindowCube *replacing)
{
    // A field of a VBT volume (issue #83): the viewer is given the field's
    // reference, the path every backend call reads that field by, and shows it
    // as "volume · field". Any other dataset keeps the path it was opened by.
    QString path = openedPath;
    // A file no viewer can show (axes in CASA order, #875): said here, with the
    // backend's reason, instead of a window that waits for tiles the backend
    // refuses and shows only "server replied: Unprocessable Entity".
    if (!opened.notDisplayableReason.isEmpty()) {
        QString closeError;
        client.closeDataset(opened.datasetId, closeError);
        QMessageBox::warning(this, QFileInfo(openedPath).fileName(), opened.notDisplayableReason);
        return;
    }
    if (!opened.fieldName.isEmpty()) {
        visivo::rememberFieldNames(opened.fields);
        for (const auto &field : opened.fields) {
            if (field.first == opened.fieldName) {
                path = field.second;
                break;
            }
        }
    }
    QWidget *win = nullptr;
    if (opened.kind == u"image"_s || opened.kind == u"dynspec"_s) {
        const bool isDynspec = opened.kind == u"dynspec"_s;
        qDebug().noquote()
                << QStringLiteral("[fits] active_axes=%1 -> opening as %2 | %3")
                           .arg(opened.activeAxes)
                           .arg(isDynspec ? QStringLiteral("dynamic spectrum")
                                          : QStringLiteral("2D image"))
                           .arg(opened.degenerateAxesSummary.isEmpty()
                                        ? QStringLiteral("no collapsed axes")
                                        : opened.degenerateAxesSummary);
        auto *imgWin = new vtkWindowImage(path, client.baseUrl(), opened.datasetId,
                                 opened.ctype, opened.cunit, opened.crval, opened.crpix,
                                 opened.cdelt,
                                 visivo::beam::intensityUnit(opened.bunit, opened.intensityUnit),
                                 opened.degenerateAxesSummary,
                                 opened.wcsStatus, opened.wcsWarningMessage,
                                 client.sessionId(), client.token(), this);
        if (!isDynspec) {
            // Opens in the file's own frame (issue #575).
            imgWin->setSkyFrame(opened.radesys, opened.equinox);
            imgWin->setBeamInfo(opened.beamMajorDeg, opened.beamMinorDeg,
                                opened.beamPaDeg);
            imgWin->setUnitAndBeamSource(opened.intensityUnitNote, opened.beamSource,
                                         opened.intensityUnitSource);
        }
        imgWin->setDynamicSpectrumMode(isDynspec);
        this->wireImageViewerProducts(imgWin, client.baseUrl(), client.token(),
                                      client.sessionId(), opened.datasetId);
        // The window a multi-file open puts the other images on (openSelection).
        m_lastImageWindow = isDynspec ? nullptr : imgWin;
        win = imgWin;
    } else if (opened.kind == u"cube"_s) {
        qDebug().noquote()
                << QStringLiteral("[fits] active_axes=%1 -> opening as cube | %2")
                           .arg(opened.activeAxes)
                           .arg(opened.degenerateAxesSummary.isEmpty()
                                        ? QStringLiteral("no collapsed axes")
                                        : opened.degenerateAxesSummary);
        // A simulation volume opens in physical units when the backend knows
        // them (issue #524): every cube data route answers in them from the
        // first request, so the scale is set before the window asks.
        BackendClient::setDisplayValueScale(
                opened.datasetId,
                visivo::units::columnScale(opened.physicalUnits, visivo::units::valueColumn(),
                                           true));
        auto *cubeWin = new vtkWindowCube(path, client.baseUrl(), opened.datasetId, opened.width,
                                          opened.height, opened.depth, opened.spacing,
                                          opened.origin, opened.ctype, opened.cunit, opened.crval,
                                          opened.crpix, opened.cdelt, opened.degenerateAxesSummary,
                                          opened.spectralAxisType, opened.spectralAxisUnit,
                                          opened.wcsStatus, opened.wcsWarningMessage,
                                          client.sessionId(), client.token(),
                                          // Pattern B: propagate the backend's
                                          // size-aware loading policy so the
                                          // viewer can skip the auto full-res
                                          // fetch for cubes above the threshold.
                                          opened.recommendedLoadMode,
                                          opened.fileSizeBytes,
                                          opened.fullResThresholdBytes,
                                          this);
        cubeWin->setDarkPlots(this->settings->getPlotTheme() == 0);
        cubeWin->setSkyFrame(opened.radesys, opened.equinox);   // the file's own frame (#575)
        cubeWin->setBeamInfo(opened.beamMajorDeg, opened.beamMinorDeg,
                             opened.beamPaDeg);
        cubeWin->setBeamPerChannel(opened.beamPerChannel);
        cubeWin->setBeamSource(opened.beamSource);
        cubeWin->setIntensityUnit(visivo::beam::intensityUnit(opened.bunit, opened.intensityUnit),
                                  opened.intensityUnitNote);
        cubeWin->setIntensityUnitSource(opened.intensityUnitSource);
        if (opened.simulationVolume)
            cubeWin->setPhysicalUnits(opened.physicalUnits);
        cubeWin->setRestFrequency(opened.restFreqHz);
        cubeWin->setExtraAxes(opened.extraAxes);   // the Stokes plane shown (#875)
        cubeWin->setServerSideRenderingAvailable(opened.serverSideRenderingAvailable);
        // The other fields of a VBT volume, each a cube of its own.
        cubeWin->setSiblingFields(opened.fields);
        cubeWin->applyAutoRenderModeOnOpen();
        // A step of a run's timeline (#586): this window takes the view of the one
        // it replaces, now that its units and fields are known.
        if (replacing) {
            // At the old window's size before the layout is taken over: the panes
            // and the splitters are laid out for the size they will have.
            if (!replacing->isMaximized())
                cubeWin->setGeometry(replacing->geometry());
            cubeWin->adoptSeriesFrom(replacing);
        }
        // Its timeline, when the user steps again: the same path, from this window.
        {
            const QString stUrl = client.baseUrl(), stToken = client.token(),
                          stSession = client.sessionId();
            const QPointer<vtkWindowCube> from(cubeWin);
            QObject::connect(cubeWin, &vtkWindowCube::seriesOutputReady, this,
                             [this, from, stUrl, stToken, stSession]() {
                                 if (from)
                                     this->openSeriesOutput(from, stUrl, stToken, stSession);
                             });
        }
        // A SoFiA-2 label mask is a dozen small integer blobs on zeros: in
        // Composite it reads as an empty black box, MIP shows every source.
        // MIP rather than an isosurface: it is the blend switch the viewer
        // already has (menu, sidebar, remote session), needs no threshold
        // chosen for labels, and the user can switch back.
        if (visivo::isSofiaMaskPath(path))
            cubeWin->setOpenBlendMode(1);
        // Live refresh: when this cube viewer pushes a new FITS into the
        // Workspace Exports, the Data Hub panel updates within frames of
        // the operation instead of on the next backend health tick.
        if (this->dataHub) {
            QObject::connect(cubeWin, &vtkWindowCube::workspaceExportsChanged,
                             this->dataHub, &DataHubWidget::refreshWorkspaceExports);
        }
        // Copilot "show sources" → open the SoFiA-2 dialog for THIS cube's
        // dataset/backend and overlay the mask in 3D (reuses the interactive
        // source-find path). Capture this cube's own url/token/datasetId so it
        // targets the right dataset even with several cubes open.
        {
            const QString sfUrl = client.baseUrl(), sfToken = client.token(),
                          sfSession = client.sessionId(), sfDataset = opened.datasetId;
            // Each run is recorded as a product of THIS cube; the window may
            // close while the dialog stays open, hence the QPointer.
            const QPointer<vtkWindowCube> sfWin(cubeWin);
            QObject::connect(cubeWin, &vtkWindowCube::sourceFinderRequested, this,
                             [this, sfUrl, sfToken, sfSession, sfDataset, sfWin]() {
                                 SourceFindDialog *dlg =
                                         this->openSourceFinder(sfUrl, sfToken, sfSession, sfDataset);
                                 if (!dlg)
                                     return;
                                 QObject::connect(dlg, &SourceFindDialog::runRecorded, this,
                                                  [sfWin](const QString &label, const QVariantMap &params,
                                                          const QList<ReplayStep> &replay) {
                                                      if (sfWin)
                                                          sfWin->recordSourceFindRun(label, params, replay);
                                                  });
                             });
        }
        // A product stored as a backend FITS (baseline-subtracted cube, mask,
        // sub-cube) reopened from its Session Data row.
        {
            const QString pUrl = client.baseUrl(), pToken = client.token();
            QObject::connect(cubeWin, &vtkWindowCube::openBackendFitsRequested, this,
                             [this, pUrl, pToken](const QString &path, const QString &label) {
                                 this->openBackendProductFits(pUrl, pToken, path, label);
                             });
        }
        // Cube → Image contour relay: when the cube viewer emits
        // contourDataReady, find the first open image viewer and forward.
        QObject::connect(cubeWin, &vtkWindowCube::contourDataReady,
                         this, [](const QString &label, vtkImageData *data) {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (auto *img = qobject_cast<vtkWindowImage *>(w)) {
                    img->overlayExternalContourData(label, data);
                    return;
                }
            }
        });
        win = cubeWin;
    } else {
        noteOpenEnded(record, u"failed"_s);
        QMessageBox::information(
                this, u"Unsupported dataset"_s,
                u"The backend reported an unsupported dataset kind: '%1'.\n\n"
                u"Only FITS images and spectral cubes are supported."_s.arg(opened.kind));
        return;
    }

    // A field of a VBT volume is no FITS file another tool could load.
    this->m_sampCurrentFitsPath = visivo::isFieldReference(path) ? QString() : path;
    this->m_sampCurrentFitsName =
            visivo::isFieldReference(path) ? QString() : QFileInfo(path).fileName();
    this->m_sampCurrentCataloguePath.clear();
    this->m_sampCurrentCatalogueName.clear();
    this->m_sampCurrentCatalogueFormat.clear();
    this->updateSampActions();

    // Record in recent datasets (uses the final kind returned by the backend).
    // Not a copy another application sent: the backend deletes it after a
    // while, and the sender holds the original.
    // A step of a run's timeline is the same run: no row of recents per output.
    if (this->recentMgr && !replacing && !visivo::isReceivedCopy(path)) {
        const QString name = visivo::datasetDisplayName(path);
        this->recentMgr->record(path, name, opened.kind);
    }

    this->adoptSessionContext(client.baseUrl(), client.token(), client.sessionId(),
                              opened.datasetId, opened.depth,
                              opened.spectralAxisType, opened.spectralAxisUnit);

    if (auto *stepped = qobject_cast<vtkWindowCube *>(win); stepped && replacing) {
        // The same window, as far as the user can tell: this one is put over the
        // old one, drawn unseen, and takes its place (frame, Space, zoomed state,
        // z-order, keyboard) when its first plane is drawn, the old one closing in
        // the same turn (WindowSwap.h). No raise or activation of its own: the old
        // window's active state is what it takes over.
        // The old output's dataset is not closed here: the old window holds it
        // and lets go when it is destroyed, which closes it unless another
        // window or dialog still uses it (DatasetHolds, #683).
        visivo::rememberViewerFrame(stepped);
        stepped->takeSeriesPlace(replacing);
    } else {
        visivo::showViewerOn(win, visivo::screenForNewWindow(this));
        win->raise();
        win->activateWindow();
    }
    noteOpenEnded(record, u"done"_s);   // the end of an open, for "Last 5 jobs"
}

void MainWindow::openSeriesOutput(vtkWindowCube *from, const QString &backendUrl,
                                  const QString &backendToken, const QString &sessionId)
{
    if (!from)
        return;
    // The output was opened on the backend by the window's timeline (and read
    // ahead); what is left is the window, made by the path every cube takes.
    const SeriesOpened &step = from->seriesStep();
    BackendClient client(backendUrl, backendToken);
    client.setSessionId(sessionId);
    this->openViewerFromOpenedDataset(step.path, step.opened, client, nullptr, from);
}


void MainWindow::openVlkbImageLayer(const QString &backendPath, const QString &displayName,
                                     QPointer<VLKBInventoryTree> tree)
{
    vtkWindowImage *win = this->openVlkbImageViewer(backendPath, displayName);
    // Associate this window with the inventory tree so subsequent 2D items from
    // the same session are stacked as additional layers.
    if (win && tree)
        tree->setLinkedImageWindow(win);
}

vtkWindowImage *MainWindow::openVlkbImageViewer(const QString &backendPath,
                                                const QString &displayName)
{
    BackendClient client(this->settings->getBackendUrl(), this->settings->getBackendToken());
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open VLKB dataset: the backend is not reachable.\n\nError: %1"_s.arg(
                        health.error.isEmpty() ? u"No response"_s : health.error));
        return nullptr;
    }

    if (!this->decompressBeforeOpen(client, backendPath))
        return nullptr;
    const auto opened = client.openDataset(backendPath, /*alreadyDecompressed=*/true);
    if (!opened.valid) {
        QMessageBox::critical(
                this, u"Could not open VLKB dataset"_s,
                (opened.error.isEmpty() ? u"Backend returned no error detail."_s : opened.error));
        return nullptr;
    }

    if (opened.kind != u"image"_s) {
        // Not a 2D image — fall back to the generic open so cubes land in the right viewer.
        doOpenDataPath(backendPath);
        return nullptr;
    }

    auto *win = new vtkWindowImage(backendPath, client.baseUrl(), opened.datasetId,
                                    opened.ctype, opened.cunit, opened.crval, opened.crpix,
                                    opened.cdelt,
                                    visivo::beam::intensityUnit(opened.bunit, opened.intensityUnit),
                                    opened.degenerateAxesSummary,
                                    opened.wcsStatus, opened.wcsWarningMessage,
                                    client.sessionId(), client.token(), this);
    win->setSkyFrame(opened.radesys, opened.equinox);   // the file's own frame (#575)
    win->setBeamInfo(opened.beamMajorDeg, opened.beamMinorDeg, opened.beamPaDeg);
    win->setUnitAndBeamSource(opened.intensityUnitNote, opened.beamSource,
                              opened.intensityUnitSource);
    this->wireImageViewerProducts(win, client.baseUrl(), client.token(),
                                  client.sessionId(), opened.datasetId);
    // …and adopt the session, so the Data Hub's Combine entries see the datasets
    // this path opened. Only the generic path did that, so a session made up of
    // VLKB images alone left Combine disabled with datasets sitting in it.
    this->adoptSessionContext(client.baseUrl(), client.token(), client.sessionId(),
                              opened.datasetId, opened.depth,
                              opened.spectralAxisType, opened.spectralAxisUnit);

    // Override the master layer name with the human-readable inventory label.
    win->setLayerDisplayName(0, displayName);


    this->m_sampCurrentFitsPath = backendPath;
    this->m_sampCurrentFitsName = displayName;
    this->m_sampCurrentCataloguePath.clear();
    this->m_sampCurrentCatalogueName.clear();
    this->m_sampCurrentCatalogueFormat.clear();
    this->updateSampActions();

    // Record in recent datasets using the display name, not the uuid path.
    if (this->recentMgr)
        this->recentMgr->record(backendPath, displayName, u"image"_s);

    visivo::showViewerOn(win, visivo::screenForNewWindow(this));
    win->raise();
    win->activateWindow();
    return win;
}


/// Offer to load every same-extension sibling in the folder as ONE combined
/// catalogue — the spatial subtables of a cosmological snapshot arrive that
/// way. Returns the group, or an empty list to open just the selected file.
static QStringList catalogueSiblingGroup(const BackendClient &client, const QString &filepath,
                                         QWidget *parent)
{
    // A snapshot's particle type (#31): the backend joins its files itself.
    if (visivo::isFieldReference(filepath))
        return {};
    const QFileInfo info(filepath);
    const QString suffix = info.suffix().toLower();
    // Pieces of one catalogue share a name and differ only in a trailing
    // partition index (snap_z0_1_1_1.tbl, snap_z0_1_1_2.tbl, part_001.csv, …).
    // Same extension alone was not enough: a folder of unrelated tables was
    // offered as one catalogue, which the backend then refused for mismatching
    // columns. Other digits stay significant, so NKATZ_2.3M and NKATZ_4.6M (two
    // sizes of one sample) are not offered as pieces of each other.
    static const QRegularExpression partition(u"^(.*?)((?:[_\\-.]\\d+)+)$"_s);
    const auto pieceKey = [](const QString &name) -> QString {
        const auto m = partition.match(QFileInfo(name).completeBaseName());
        if (!m.hasMatch() || m.captured(1).isEmpty())
            return {};
        return m.captured(1) + u'#' + QString::number(m.captured(2).count(QRegularExpression(u"\\d+"_s)));
    };
    const QString pattern = pieceKey(info.fileName());
    if (pattern.isEmpty())
        return {};
    QStringList group;
    const auto listing = client.listFiles(info.path());
    if (listing.valid) {
        for (const auto &entry : listing.entries) {
            if (entry.type == u"file"_s && !entry.path.isEmpty()
                && QFileInfo(entry.name).suffix().toLower() == suffix
                && pieceKey(entry.name) == pattern)
                group << entry.path;
        }
    }
    if (group.size() < 2)
        return {};
    std::sort(group.begin(), group.end());
    QStringList names;
    for (const QString &p : std::as_const(group).first(std::min<qsizetype>(group.size(), 6)))
        names << QFileInfo(p).fileName();
    if (group.size() > names.size())
        names << u"… and %1 more"_s.arg(group.size() - names.size());
    const auto answer = QMessageBox::question(
            parent, u"Multiple catalogue files"_s,
            u"Found %1 .%2 files in this folder that look like pieces of one "
            u"catalogue:\n\n%3\n\nLoad ALL of them as one combined catalogue? "
            u"(No = open just the selected file.)"_s
                    .arg(group.size())
                    .arg(suffix, names.join(u'\n')),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    return answer == QMessageBox::Yes ? group : QStringList();
}


void MainWindow::openCatalogue3D()
{
    BackendClient client(settings->getBackendUrl(), settings->getBackendToken());
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open a catalogue: the backend is not reachable.\n\n"
                u"Start a local backend or configure a remote backend URL in Settings, "
                u"then try again.\n\nError: %1"_s.arg(health.error.isEmpty()
                                                              ? u"No response"_s
                                                              : health.error));
        return;
    }

    RemoteFileBrowserDialog dialog(client.baseUrl(), client.token(), this);
    dialog.setPurpose(u"Open Catalogue"_s);
    dialog.setFileTypes({ visivo::FileType::Catalogue }, visivo::FileType::Catalogue,
                        u"catalogue"_s);
    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString filepath = dialog.selectedFilePath();
    if (filepath.isEmpty())
        return;

    doOpenCataloguePath(filepath, catalogueSiblingGroup(client, filepath, this));
}


vtkWindowCatalogue3D *MainWindow::doOpenCataloguePath(const QString &filepath,
                                                       const QStringList &paths,
                                                       const QString &displayName,
                                                       bool temporaryCopy)
{
    this->m_sampCurrentFitsPath.clear();
    this->m_sampCurrentFitsName.clear();
    this->m_sampCurrentCataloguePath = filepath;
    // A snapshot's particle type (#31) is shown as "snap_010.0 · gas".
    this->m_sampCurrentCatalogueName = visivo::datasetDisplayName(filepath);
    this->m_sampCurrentCatalogueFormat = catalogueFormatForPath(filepath);
    this->updateSampActions();
    // The window reads the table on the backend and builds its scene before it
    // is shown: with nothing on screen for that while, a large CSV looked like
    // a click that did nothing (#159).
    visivo::BusyStatus busy(this, visivo::openingTexts(
                                          displayName.isEmpty() ? visivo::datasetDisplayName(filepath)
                                                                : displayName));
    auto *win = new vtkWindowCatalogue3D(filepath, settings->getBackendUrl(),
                                         settings->getBackendToken(), paths,
                                         { displayName, temporaryCopy }, this);
    busy.finish(win->catalogueOpened() ? visivo::BusyOutcome::Done : visivo::BusyOutcome::Failed);
    win->setAttribute(Qt::WA_DeleteOnClose);
    // On session expiry the window emits reopenRequested with its current path
    // group (single or multi-file), so the reopened window rebuilds the same
    // combined catalogue.
    QObject::connect(win, &vtkWindowCatalogue3D::reopenRequested, this,
                     [this, displayName, temporaryCopy](const QString &p, const QStringList &ps) {
                         this->doOpenCataloguePath(p, ps, displayName, temporaryCopy);
                     });
    // A row the user picks is highlighted in the SAMP tools that hold the table.
    QObject::connect(win, &vtkWindowCatalogue3D::sampRowActivated,
                     this, &MainWindow::sendSampRowHighlight);
    visivo::showViewerOn(win, visivo::screenForNewWindow(this));
    win->raise();
    win->activateWindow();

    // A temporary copy (a table received over SAMP, staged on the backend) is
    // not a dataset to come back to: the backend deletes it after a while,
    // and the sender holds the original. A file read where it is stays, under
    // the name it was shown with.
    if (this->recentMgr && !temporaryCopy) {
        this->recentMgr->record(filepath,
                                displayName.isEmpty() ? visivo::datasetDisplayName(filepath)
                                                      : displayName,
                                u"catalogue"_s);
    }
    return win;
}


// ── One Open… ────────────────────────────────────────────────────────────────
//
// There used to be three: *Open Remote Dataset…*, *Open 3D Catalogue…*,
// *Open VBT…*. Two of them accepted `.fits`, so choosing one meant already
// knowing whether the FITS in hand held an image, a cube or a table — the
// backend's three open routes, put to the user as a question. Now the file is
// chosen first and the backend says what it is; the user is asked only when the
// content really is ambiguous.

void MainWindow::openAnything()
{
    BackendClient client(this->settings->getBackendUrl(), this->settings->getBackendToken());
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open a file: the backend is not reachable.\n\n"
                u"Start a local backend or configure a remote backend URL in Settings, "
                u"then try again.\n\nError: %1"_s.arg(health.error.isEmpty()
                                                              ? u"No response"_s
                                                              : health.error));
        return;
    }

    // Every kind of file at first: the whole point is that the user does not
    // have to decide what kind of file this is before picking it.
    RemoteFileBrowserDialog dialog(client.baseUrl(), client.token(), this);
    dialog.setMainOpenFileTypes();
    // Ctrl/Shift-click for several files (#577).
    dialog.setAllowMultiple(true);
    if (dialog.exec() != QDialog::Accepted)
        return;

    const QStringList paths = dialog.selectedFilePaths();
    if (paths.isEmpty())
        return;
    if (paths.size() == 1) {
        dispatchOpenForPath(paths.first());
        return;
    }
    openSelection(paths);
}

void MainWindow::openSelection(const QStringList &paths)
{
    BackendClient client(this->settings->getBackendUrl(), this->settings->getBackendToken());
    // Said once here: each open below would otherwise say it for itself.
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open the files: the backend is not reachable.\n\n"
                u"Error: %1"_s.arg(health.error.isEmpty() ? u"No response"_s : health.error));
        return;
    }
    // What each file is, as the backend answers for a file picked alone: only a
    // 2-D image that opens as a dataset joins the layers; a file the classifier
    // cannot place is opened alone, where it is reported or asked about.
    visivo::openselection::Split split;
    {
        visivo::BusyStatus busy(this, visivo::openingTexts(u"%1 files"_s.arg(paths.size())));
        split = visivo::openselection::splitSelection(paths, [&client](const QString &path) {
            const BackendClassifyResult verdict = client.classifyFile(path);
            return verdict.valid && verdict.kind == u"image"_s && verdict.opener == u"dataset"_s;
        });
    }

    // The first image that opens is the window; the images after it are its
    // layers, loaded one after the other once its own image is up. One that does
    // not open (reported by the open itself) leaves the next to take its place.
    QStringList images = split.images;
    while (!images.isEmpty()) {
        m_lastImageWindow.clear();
        dispatchOpenForPath(images.takeFirst());
        if (m_lastImageWindow) {
            m_lastImageWindow->addLayerPaths(images);
            break;
        }
    }
    for (const QString &path : std::as_const(split.others))
        dispatchOpenForPath(path);
}

void MainWindow::rebuildImageWindowOn(vtkWindowImage *old, const QString &path,
                                      const QStringList &layerPaths, const QStringList &layerLabels,
                                      const QList<visivo::removal::LayerDisplay> &layerDisplays,
                                      const visivo::removal::LayerDisplay &baseDisplay)
{
    const QPointer<vtkWindowImage> oldWindow(old);
    m_lastImageWindow.clear();
    dispatchOpenForPath(path);
    vtkWindowImage *next = m_lastImageWindow;
    if (!next) {
        // The open said why. Nothing was taken out of the old window.
        if (oldWindow)
            oldWindow->statusBar()->showMessage(
                    u"The layer could not be opened as the window's image: nothing was removed."_s,
                    8000);
        return;
    }
    // What the layer that became the base showed, put on it when its pixels arrive.
    next->setBaseDisplayAfterLoad(baseDisplay);
    if (!oldWindow) {
        next->addLayerPaths(layerPaths, layerLabels, /*ignoreOverlap=*/true, layerDisplays);
        return;
    }
    // The old window is the only holder of what has not reached the new one: its
    // regions (the backend reads its dataset for them) and, until they have
    // loaded, the layers (the user may have accepted some that do not overlap
    // the new image). It closes when both are there, and stays, with the reason
    // said, when either failed.
    const bool haveLayers = !layerPaths.isEmpty();
    auto hand = std::make_shared<visivo::removal::Handover>(/*regions=*/true, haveLayers);
    auto settled = std::make_shared<bool>(false);
    oldWindow->setHandoverActive(true);
    // Two windows on one field look alike for a while: each says which it is.
    const QPointer<vtkWindowImage> newWindow(next);
    const QString newName = visivo::datasetDisplayName(path);
    const QString oldName = oldWindow->baseName();
    oldWindow->setWindowNote(u"being replaced by the window on %1"_s.arg(newName));
    next->setWindowNote(u"replacing the window on %1"_s.arg(oldName));
    const auto settle = [oldWindow, newWindow, hand, settled, newName]() {
        using State = visivo::removal::Handover::State;
        // A failure waits for the region transfer too: the backend is still reading
        // this window's dataset until it answers, so the window is not released.
        if (*settled || !oldWindow || hand->state() == State::Waiting
            || (hand->state() == State::Failed && hand->regionsPending()))
            return;
        *settled = true;
        oldWindow->setHandoverActive(false);
        if (hand->state() == State::Failed) {
            oldWindow->setWindowNote(u"NOT replaced, nothing removed from it"_s);
            if (newWindow)
                newWindow->setWindowNote(u"incomplete: not every layer or region of the old "
                                         u"window reached it"_s);
            const QString why = u"Some of this window's layers or regions could not be moved to "
                                u"the new window. This window stays open with everything it "
                                u"had: nothing was removed from it."_s;
            oldWindow->statusBar()->showMessage(why, 15000);
            auto *box = new QMessageBox(QMessageBox::Warning, u"Remove Layer"_s, why,
                                        QMessageBox::Ok, oldWindow.data());
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
            return;
        }
        if (newWindow)
            newWindow->setWindowNote({});
        // Out of sight at once, as for the next output of a timeline; shown again
        // if the window refuses to close (a load started in it meanwhile).
        oldWindow->setWindowOpacity(0.0);
        oldWindow->hide();
        QTimer::singleShot(0, oldWindow.data(), [oldWindow]() {
            if (!oldWindow->close()) {
                oldWindow->setWindowOpacity(1.0);
                oldWindow->show();
            }
        });
    };
    // The replacement closed: its transfer went with it, and this window stays.
    QObject::connect(next, &QObject::destroyed, oldWindow.data(), [hand, settle]() {
        hand->regionsDone(false);
        hand->layersDone(false);
        settle();
    });
    // The replacement never finished loading its layers (its own image failed, so
    // its queue never ran): this window stays. Only the layers give up here; the
    // region transfer ends by itself.
    QTimer::singleShot(5 * 60 * 1000, oldWindow.data(), [hand, settle]() {
        hand->layersDone(false);
        settle();
    });
    if (haveLayers) {
        QObject::connect(
                next, &vtkWindowImage::layerQueueIdle, oldWindow.data(),
                [hand, settle](int failures) {
                    hand->layersDone(failures == 0);
                    settle();
                },
                Qt::SingleShotConnection);
        next->addLayerPaths(layerPaths, layerLabels, /*ignoreOverlap=*/true, layerDisplays);
    }
    oldWindow->handOverTo(next, [hand, settle](bool ok) {
        hand->regionsDone(ok);
        settle();
    });
}


void MainWindow::dispatchOpenForPath(const QString &path)
{
    // The click, for the decompression's clock: the health check and the
    // classification below come before it, and take a second on a busy node.
    // Kept only while this open runs (one asked for meanwhile replaces it).
    this->m_openRequestClock.start();
    this->m_openRequestPath = path;
    const auto forgetRequest = qScopeGuard([this]() { this->m_openRequestClock.invalidate(); });
    // Every kind of open is a job the Data Hub lists, timed from this click to
    // its result (OpenJobMerge.h), and the list is refreshed when it returns.
    // Declared after forgetRequest, so it ends first, while the clock is valid.
    // The main window's busy indicator, from the click to the viewer or the
    // error (#159): the health check and the classifier wait on the backend.
    visivo::BusyStatus busy(this, visivo::openingTexts(visivo::datasetDisplayName(path)));
    OpenRecord own = this->startOpenRecord(path, this->m_openRequestClock);
    OpenRecord *const record = &own;
    record->busy = &busy;
    const auto refreshJobs = qScopeGuard([this, &own]() { this->endOpenRecord(own); });
    BackendClient client(this->settings->getBackendUrl(), this->settings->getBackendToken());
    // Asked here rather than only in openAnything(): the desktop reaches this
    // without going through the browser, and a backend that is down would
    // otherwise surface as "the backend could not identify this file", followed
    // by a dialog asking the user to choose a viewer that cannot open anything.
    const auto health = client.health();
    if (!health.ok) {
        noteOpenEnded(record, u"failed"_s);
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open a file: the backend is not reachable.\n\n"
                u"Error: %1"_s.arg(health.error.isEmpty() ? u"No response"_s : health.error));
        return;
    }
    BackendClassifyResult verdict = client.classifyFile(path);
    // A PLUTO output whose dbl.out, grid.out or definitions.h the backend did not
    // find (#585): ask where they are. The backend keeps the choice for the run
    // folder, so its next outputs reach the viewer without this question.
    if (verdict.valid && verdict.plutoCompanions.present() && !verdict.plutoCompanions.complete) {
        const auto chosen = PlutoCompanionsDialog::askAndClassify(client, path, verdict, this);
        if (!chosen) {
            noteOpenEnded(record, u"cancelled"_s);
            return;
        }
        verdict = *chosen;
    }
    if (visivo::classifierSaysNotFound(verdict.valid, verdict.error)) {
        // Missing, or outside the backend's data roots (it answers alike): no
        // viewer can open it, so the choice of one is not offered.
        const Settings::SessionBackend *remote = Settings::sessionBackend();
        noteOpenEnded(record, u"failed"_s);
        QMessageBox box(QMessageBox::Warning, u"Cannot open file"_s,
                        u"“%1” was not found on %2, or lies outside the folders it "
                        u"may read."_s.arg(path, remote ? remote->name : u"the backend"_s),
                        QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        box.exec();
        return;
    }

    // A snapshot the run is still writing (#601): said as that, not offered
    // viewers that would fail the same way.
    if (!verdict.valid && visivo::snapshot::isBeingWrittenMessage(verdict.error)) {
        noteOpenEnded(record, u"failed"_s);
        QMessageBox box(QMessageBox::Information, u"Snapshot still being written"_s,
                        verdict.error, QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        box.exec();
        return;
    }

    // A VBT picked by its `.bin` opens through the `.head` beside it: the VBT
    // route parses the header, and handing it the binary would fail on a file
    // the user chose correctly.
    QString target = verdict.valid && !verdict.openPath.isEmpty() ? verdict.openPath : path;
    // A particle snapshot (#31) holds several components, its particle types:
    // the user picks one, unless the path already names one (Recent, Session
    // Data). Each opens as a table of points of its own.
    visivo::rememberFieldNames(verdict.components);
    QString hdf5Opener;
    if (verdict.valid && verdict.components.size() > 1 && !visivo::isFieldReference(path)) {
        QStringList labels;
        int current = 0;
        for (const auto &component : verdict.components) {
            if (component.second == target)
                current = static_cast<int>(labels.size());
            labels << component.first;
        }
        bool chosen = false;
        QElapsedTimer choosing;
        choosing.start();
        QString picked;
        {
            const visivo::BusyPause asking;   // the question is what to read now
            // QInputDialog::getItem sizes its label to one line: a snapshot's
            // description (particle counts, blocks left out) made the dialog
            // wider than the screen. The label wraps at a readable width.
            QInputDialog dialog(this);
            dialog.setWindowTitle(u"Open simulation snapshot"_s);
            dialog.setLabelText(u"%1\n\nComponent to open:"_s.arg(verdict.detail));
            dialog.setComboBoxItems(labels);
            dialog.setComboBoxEditable(false);
            dialog.setTextValue(labels.value(current));
            if (auto *label = dialog.findChild<QLabel *>()) {
                label->setWordWrap(true);
                label->setMinimumWidth(dialog.fontMetrics().averageCharWidth() * 60);
                label->setMaximumWidth(dialog.fontMetrics().averageCharWidth() * 90);
            }
            chosen = dialog.exec() == QDialog::Accepted;
            if (chosen)
                picked = dialog.textValue();
        }
        this->m_openRequestClock.start();
        record->excludedMs += choosing.elapsed();
        if (!chosen) {
            record->record = false;   // dismissed: nothing was asked
            return;
        }
        target = verdict.components.at(static_cast<int>(labels.indexOf(picked))).second;
        // A generic HDF5 file offers its tables and its volumes together (#552):
        // what the chosen one opens as is its own answer, and the user may cut
        // it to a hyperslab (offset:count for each axis, as the importer's
        // --hyperslab).
        if (verdict.kind == u"hdf5"_s) {
            bool entered = false;
            QString slab;
            {
                const visivo::BusyPause asking;
                slab = QInputDialog::getText(
                               this, u"Open HDF5 dataset"_s,
                               u"%1\n\nHyperslab (optional): offset:count for each axis of the "
                               u"dataset, e.g. 0:64,:,:. Leave empty to open it all."_s.arg(picked),
                               QLineEdit::Normal, QString(), &entered)
                               .trimmed();
            }
            this->m_openRequestClock.start();
            if (!entered) {
                record->record = false;   // dismissed: nothing was asked
                return;
            }
            if (!slab.isEmpty())
                target += u"["_s + slab + u"]"_s;
            const BackendClassifyResult chosenDataset = client.classifyFile(target);
            if (!chosenDataset.valid) {
                // A hyperslab the file cannot give, or a dataset it no longer has:
                // say so, rather than offer a viewer for it.
                noteOpenEnded(record, u"failed"_s);
                QMessageBox box(QMessageBox::Warning, u"Cannot open this dataset"_s,
                                chosenDataset.error, QMessageBox::Ok, this);
                box.setTextFormat(Qt::PlainText);
                box.exec();
                return;
            }
            hdf5Opener = chosenDataset.opener;
            if (!chosenDataset.openPath.isEmpty())
                target = chosenDataset.openPath;
        }
    }
    this->m_openRequestPath = target;
    record->path = target;

    const QString opener = !hdf5Opener.isEmpty()
            ? hdf5Opener
            : (verdict.valid ? verdict.opener : QString());
    if (opener == u"dataset"_s) {
        doOpenDataPath(target, record);
        return;
    }
    if (opener == u"catalogue"_s) {
        noteOpenReachedBackend(record);
        const vtkWindowCatalogue3D *win =
                doOpenCataloguePath(target, catalogueSiblingGroup(client, target, this));
        noteCatalogueOpenEnded(record, win);
        return;
    }
    if (opener == u"vbt"_s) {
        // It ends later, on a pool thread's answer: the backend's own time
        // for /v1/vbt/open is what the list shows.
        record->record = false;
        doOpenVbtPath(target);
        return;
    }
    if (opener == u"bh_history"_s) {
        // The black-hole logs of a Gadget run (#708): not a table to draw, a history to plot.
        // The folder of the task files when the backend found one, else the file.
        record->record = false;
        BlackHoleHistoryDialog::Source logs;
        logs.backendUrl = this->settings->getBackendUrl();
        logs.backendToken = this->settings->getBackendToken();
        logs.logs = target;
        // One file of the folder was picked: the window says that the folder is read.
        if (target != path)
            logs.openedFrom = path;
        auto *dialog = new BlackHoleHistoryDialog(logs, {}, this);
        dialog->show();
        return;
    }
    if (opener == u"run_log"_s) {
        // A text log of a Gadget run (sfr.txt, blackholes.txt, #595): columns to plot against
        // each other, not a table to draw. Several logs go into the one window.
        record->record = false;
        RunLogPlotDialog::showFor(this,
                                  RunLogPlotDialog::Source{ this->settings->getBackendUrl(),
                                                            this->settings->getBackendToken(),
                                                            QString() },
                                  target);
        return;
    }
    if (opener == u"velocity"_s) {
        noteOpenReachedBackend(record);
        // A 3-component vector field: the 2-D image viewer would show one plane
        // of one component, which reads as an empty picture.
        openVelocityFieldPath(target, record);
        return;
    }
    if (opener == u"unsupported"_s) {
        // We know what it is and nothing here opens it. Offering the three viewers would only
        // move the failure one dialog later, and there is nothing to choose: the strip says it
        // (full reason on hover), as for every other failed open (#1015).
        noteOpenEnded(record, u"failed"_s);
        reportOpenFailureOnStrip(path, visivo::unsupportedOpenText(
                                               QFileInfo(path).fileName(), verdict.detail));
        return;
    }

    // Ambiguous, unrecognised, or a backend too old to have the classifier:
    // ask, rather than guess and open the wrong viewer.
    const bool isTable = verdict.valid && verdict.kind == u"fits-table"_s;
    const QString detail = verdict.valid
            ? verdict.detail
            : u"The backend could not identify this file (%1)."_s.arg(
                      verdict.error.isEmpty() ? u"no detail"_s : verdict.error);

    QMessageBox box(this);
    box.setWindowTitle(u"How should this open?"_s);
    box.setIcon(QMessageBox::Question);
    box.setTextFormat(Qt::PlainText);
    box.setText(u"%1\n\n%2"_s.arg(QFileInfo(path).fileName(), detail));
    auto *asCatalogue = box.addButton(u"3-D Catalogue"_s, QMessageBox::AcceptRole);
    auto *asDataset = box.addButton(u"Image or Cube"_s, QMessageBox::AcceptRole);
    QPushButton *asVbt = isTable ? nullptr
                                 : box.addButton(u"VisIVO Binary Table"_s,
                                                 QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(isTable ? asCatalogue : asDataset);
    QElapsedTimer choosing;
    choosing.start();
    {
        const visivo::BusyPause asking;   // the question is what to read now
        box.exec();
    }
    // The time spent choosing is not the open's.
    this->m_openRequestClock.start();
    this->m_openRequestPath = target;
    record->excludedMs += choosing.elapsed();

    if (box.clickedButton() == asCatalogue || (asVbt && box.clickedButton() == asVbt)) {
        noteOpenReachedBackend(record);
        const vtkWindowCatalogue3D *win = box.clickedButton() == asCatalogue
                ? doOpenCataloguePath(target, catalogueSiblingGroup(client, target, this))
                : doOpenCataloguePath(target);   // a table of points (issue #83)
        noteCatalogueOpenEnded(record, win);
    } else if (box.clickedButton() == asDataset) {
        doOpenDataPath(target, record);
    } else {
        record->record = false;   // dismissed: nothing was asked
    }
}


void MainWindow::openVbt()
{
    const QString backendUrl   = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();

    BackendClient client(backendUrl, backendToken);
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open a VBT dataset: the backend is not reachable.\n\n"
                u"Start a local backend or configure a remote backend URL in Settings, "
                u"then try again.\n\nError: %1"_s.arg(health.error.isEmpty()
                                                              ? u"No response"_s
                                                              : health.error));
        return;
    }

    RemoteFileBrowserDialog dialog(client.baseUrl(), client.token(), this);
    // Either half of the pair: the classifier resolves a picked `.bin` to the
    // `.head` beside it, and a user who sees both in the folder should not have
    // to know which one the application wants.
    dialog.setPurpose(u"Open VisIVO Binary Table"_s);
    dialog.setFileTypes({ visivo::FileType::Vbt }, visivo::FileType::Vbt, u"vbt"_s);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString picked = dialog.selectedFilePath();
    if (picked.isEmpty()) {
        return;
    }

    // Through the classifier, not straight to doOpenVbtPath(): `/v1/vbt/open`
    // wants the HEADER, and a user who picks the `.bin` — now that the browser
    // lets them — would otherwise hand the binary to a parser expecting four
    // lines of text. The classifier answers with the `.head` beside it.
    dispatchOpenForPath(picked);
}


void MainWindow::openHips2Fits()
{
    auto *dialog = new Hips2FitsDialog(this->settings->getBackendUrl(),
                                       this->settings->getBackendToken(), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(dialog, &Hips2FitsDialog::cutoutReady, this,
                     [this](const QString &path) {
                         // It is a FITS in the workspace like any other: the
                         // unified open decides whether it is an image or a cube.
                         this->dispatchOpenForPath(path);
                     });
    dialog->open();
}


void MainWindow::openConeSearch()
{
    auto *window = new ConeSearchWindow(this->settings->getBackendUrl(),
                                        this->settings->getBackendToken(), this);
    QObject::connect(window, &ConeSearchWindow::catalogueReady, this,
                     [this](const QString &path) {
                         // The search saved every row as CSV, so what the legacy
                         // could only show in a table is a catalogue here.
                         this->doOpenCataloguePath(path);
                     });
    window->show();
    window->raise();
    window->activateWindow();
}


void MainWindow::openAlmaArchive()
{
    // One window: a second request brings the first back instead of starting a
    // second search beside it.
    static QPointer<AlmaArchiveWindow> open;
    const QString url = this->settings->getBackendUrl();
    const QString token = this->settings->getBackendToken();
    if (open && !visivo::alma::sameBackend(open->backendUrl(), open->backendToken(), url, token)) {
        // The backend was switched while the window was open: it still fetches
        // on the old one. A new window, on the active backend, replaces it.
        open->close();
        open.clear();
    }
    if (open) {
        open->show();
        open->raise();
        open->activateWindow();
        return;
    }
    auto *window = new AlmaArchiveWindow(url, token, this);
    open = window;
    QObject::connect(window, &AlmaArchiveWindow::productReady, this,
                     [this, window](const QString &path, const QString &name) {
                         // The product is on the BACKEND the window was opened
                         // on, and a path means something only there. The open
                         // below goes to the ACTIVE backend, so if that is no
                         // longer the same one it is refused, not opened on a
                         // backend that may hold another file at that path.
                         if (!visivo::alma::sameBackend(window->backendUrl(), window->backendToken(),
                                                        this->settings->getBackendUrl(),
                                                        this->settings->getBackendToken())) {
                             QMessageBox box(QMessageBox::Warning, u"ALMA Science Archive"_s,
                                             visivo::alma::backendChangedText(
                                                     name, window->backendUrl()),
                                             QMessageBox::Ok, window);
                             box.setTextFormat(Qt::PlainText);
                             box.exec();
                             return;
                         }
                         // The unified open decides whether it is an image or a
                         // cube and opens it like any dataset.
                         this->dispatchOpenForPath(path);
                     });
    window->show();
    window->raise();
    window->activateWindow();
}


void MainWindow::openArepoSnapshot()
{
    const QString backendUrl   = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();

    BackendClient client(backendUrl, backendToken);
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open an AREPO snapshot: the backend is not reachable.\n\nError: %1"_s
                        .arg(health.error.isEmpty() ? u"No response"_s : health.error));
        return;
    }

    // Browsed on the BACKEND's filesystem: a simulation snapshot is tens of
    // gigabytes and lives where the compute is. The extraction reads it there
    // and writes the cube there too.
    RemoteFileBrowserDialog browser(client.baseUrl(), client.token(), this);
    browser.setPurpose(u"Open AREPO Snapshot"_s);
    browser.setFileTypes({ visivo::FileType::Hdf5 }, visivo::FileType::Hdf5, u"arepo"_s);
    if (browser.exec() != QDialog::Accepted) {
        return;
    }
    const QString path = browser.selectedFilePath();
    if (path.isEmpty()) {
        return;
    }

    auto *dialog = new ArepoExtractDialog(path, backendUrl, backendToken, this);
    QObject::connect(dialog, &ArepoExtractDialog::cubeReady, this,
                     [this](const QString &backendPath) { this->doOpenDataPath(backendPath); });
    dialog->show();
}

void MainWindow::openPlutoCartesianView()
{
    const QString backendUrl   = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();

    BackendClient client(backendUrl, backendToken);
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot make the Cartesian view: the backend is not reachable.\n\nError: %1"_s
                        .arg(health.error.isEmpty() ? u"No response"_s : health.error));
        return;
    }

    // The output is on the BACKEND's filesystem, next to its grid.out; any of
    // its data files or its dbl.out / flt.out will do.
    RemoteFileBrowserDialog browser(client.baseUrl(), client.token(), this);
    browser.setPurpose(u"Cartesian View of a PLUTO Output"_s);
    browser.setFileTypes({ visivo::FileType::Pluto }, visivo::FileType::Pluto, u"pluto"_s);
    if (browser.exec() != QDialog::Accepted)
        return;
    const QString path = browser.selectedFilePath();
    if (path.isEmpty())
        return;

    // Its grid.out may be elsewhere (#585): the same question as the open flow.
    const BackendClassifyResult verdict = client.classifyFile(path);
    if (verdict.valid && verdict.plutoCompanions.present() && !verdict.plutoCompanions.complete
        && !PlutoCompanionsDialog::askAndClassify(client, path, verdict, this))
        return;

    auto *dialog = new PlutoCartesianDialog(path, backendUrl, backendToken, this);
    QObject::connect(dialog, &PlutoCartesianDialog::cubeReady, this,
                     [this](const QString &backendPath) { this->doOpenDataPath(backendPath); });
    dialog->show();
}

void MainWindow::openAmrUniformView()
{
    const QString backendUrl   = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();

    BackendClient client(backendUrl, backendToken);
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot make the uniform cube: the backend is not reachable.\n\nError: %1"_s
                        .arg(health.error.isEmpty() ? u"No response"_s : health.error));
        return;
    }

    // The output is on the BACKEND's filesystem; any file of its output_NNNNN
    // folder names it (RAMSES), as does the file of a mesh read through yt
    // (FLASH or GAMER HDF5, Enzo's parameter file, an AMReX plot's Header),
    // which has no suffix of its own: all files are shown first.
    RemoteFileBrowserDialog browser(client.baseUrl(), client.token(), this);
    browser.setPurpose(u"Uniform Cube of an AMR Output"_s);
    browser.setFileTypes({ visivo::FileType::Ramses, visivo::FileType::Hdf5 },
                         visivo::FileType::AllFiles, u"amr"_s);
    if (browser.exec() != QDialog::Accepted)
        return;
    const QString path = browser.selectedFilePath();
    if (path.isEmpty())
        return;

    auto *dialog = new AmrUniformDialog(path, backendUrl, backendToken, this);
    QObject::connect(dialog, &AmrUniformDialog::cubeReady, this,
                     [this](const QString &backendPath) { this->doOpenDataPath(backendPath); });
    dialog->show();
}

void MainWindow::openLocalCopy(const QString &localPath)
{
    // A saved Backend URL may be edited to name another host, so "no remote
    // backend of this run" is not "this computer": the address itself must be
    // this machine's (and no tunnel to a cluster registered on it).
    const QString backendUrl = this->settings->getBackendUrl();
    if (LaunchOptions::backendReadsThisComputersFiles(
                Settings::sessionBackend() != nullptr, BackendUrl::localityOf(backendUrl))
        && visivo::backendIsLocal(backendUrl)) {
        this->openDatasetPath(localPath);
        return;
    }
    // This window's backend cannot read a file here: a window of this
    // computer's own backend opens it (the running one, when there is one, takes
    // it over; else a new one starts). --local-backend and a clean environment
    // keep the new window from inheriting this window's remote backend or the
    // remote address saved in Settings.
    QProcess process;
    process.setProgram(QCoreApplication::applicationFilePath());
    process.setArguments(LaunchOptions::localBackendArguments(localPath));
    process.setProcessEnvironment(
            LaunchOptions::localBackendEnvironment(QProcessEnvironment::systemEnvironment()));
    if (!process.startDetached()) {
        QMessageBox::warning(this, u"Open the copy"_s,
                             u"The copy is at %1, but a window of the local backend could not "
                             u"be started to open it."_s.arg(QDir::toNativeSeparators(localPath)));
        return;
    }
    this->statusBar()->showMessage(
            u"Opening the copy in a window of this computer's backend: %1"_s.arg(
                    QDir::toNativeSeparators(localPath)),
            10000);
}

void MainWindow::openBackendVelocityProduct(const QString &backendUrl,
                                            const QString &backendToken,
                                            const QString &backendPath, double boxMpc)
{
    this->openVelocityFieldPath(backendPath, nullptr, backendUrl, backendToken, boxMpc);
}

void MainWindow::openBackendProduct(const QString &backendUrl, const QString &backendToken,
                                    const QString &backendPath)
{
    // A file a backend task wrote (a smoothed slice or cube, issue #599): open
    // it on the backend that wrote it, as any product of a task is, even when
    // Settings points elsewhere by now.
    this->openBackendProductFits(backendUrl, backendToken, backendPath,
                                 visivo::datasetDisplayName(backendPath));
}

void MainWindow::openVelocityField()
{
    const QString backendUrl   = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();

    BackendClient client(backendUrl, backendToken);
    const auto health = client.health();
    if (!health.ok) {
        QMessageBox::critical(
                this, u"Backend unavailable"_s,
                u"Cannot open a velocity field: the backend is not reachable.\n\nError: %1"_s
                        .arg(health.error.isEmpty() ? u"No response"_s : health.error));
        return;
    }

    RemoteFileBrowserDialog dialog(client.baseUrl(), client.token(), this);
    // A velocity field is a FITS; the classifier tells it by its axes.
    dialog.setPurpose(u"Open Velocity Field"_s);
    dialog.setFileTypes({ visivo::FileType::Fits }, visivo::FileType::Fits, u"velocity"_s);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QString path = dialog.selectedFilePath();
    if (path.isEmpty()) {
        return;
    }
    this->openVelocityFieldPath(path);
}

void MainWindow::openVelocityFieldPath(const QString &path, OpenRecord *record,
                                       const QString &backendUrl, const QString &backendToken,
                                       double boxMpc)
{
    BackendClient client(backendUrl.isEmpty() ? this->settings->getBackendUrl() : backendUrl,
                         backendUrl.isEmpty() ? this->settings->getBackendToken() : backendToken);
    if (!this->decompressBeforeOpen(client, path, record))
        return;

    // The 64³×3 grid is small, but the two calls wait on the backend: the
    // window's busy indicator (it stops at the outcome, before any box).
    visivo::BusyStatus busy(this, visivo::openingTexts(QFileInfo(path).fileName()));
    OpenRecord own;
    if (!record) {
        own.record = false;   // only for the indicator: the caller keeps no job
        record = &own;
    }
    if (!record->busy)
        record->busy = &busy;
    const auto detachBusy = qScopeGuard([record, &busy]() {
        if (record->busy == &busy)
            record->busy = nullptr;
    });
    const BackendVelocityOpenResult opened = client.openVelocityField(path);
    if (!opened.valid) {
        noteOpenEnded(record, u"failed"_s);
        QMessageBox::warning(this, u"Velocity Field"_s,
                             u"Open failed: %1"_s.arg(opened.error.isEmpty() ? u"unknown error"_s
                                                                             : opened.error));
        return;
    }
    client.setSessionId(opened.sessionId);
    const BackendVelocityGridResult grid = client.fetchVelocityGrid(opened.datasetId);
    if (!grid.valid) {
        noteOpenEnded(record, u"failed"_s);
        QMessageBox::warning(this, u"Velocity Field"_s,
                             u"Grid fetch failed: %1"_s.arg(grid.error.isEmpty()
                                                                    ? u"unknown error"_s
                                                                    : grid.error));
        return;
    }

    auto *win = new vtkWindowVectorField(path, grid, opened.datasetId, client.baseUrl(),
                                         client.token(), client.sessionId(), nullptr);
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->resize(1100, 760);
    if (boxMpc > 0.0)
        win->setBoxSize(boxMpc);
    win->show();
    noteOpenEnded(record, u"done"_s);
    // Recorded as "velocity" so the Recent list reopens it here; recording it
    // also replaces a stale "image" entry for the same path (same id). A file on
    // another backend than Settings names is not reopened from here.
    const auto trimmed = [](QString u) {
        while (u.endsWith(u'/'))
            u.chop(1);
        return u;
    };
    if (this->recentMgr
        && (backendUrl.isEmpty()
            || trimmed(backendUrl) == trimmed(this->settings->getBackendUrl())))
        this->recentMgr->record(path, QFileInfo(path).fileName(), u"velocity"_s);
    this->statusBar()->showMessage(
            u"Velocity field opened: %1×%2×%3"_s.arg(grid.nx).arg(grid.ny).arg(grid.nz), 5000);
}


void MainWindow::doOpenVbtPath(const QString &headerPath, bool userStarted)
{
    this->m_sampCurrentFitsPath.clear();
    this->m_sampCurrentFitsName.clear();
    this->m_sampCurrentCataloguePath.clear();
    this->m_sampCurrentCatalogueName.clear();
    this->m_sampCurrentCatalogueFormat.clear();
    this->updateSampActions();
    const QString backendUrl   = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();
    // Read here, on the UI thread: the task below runs on a worker and must not
    // touch Settings. A point table larger than this is truncated, and the task
    // says so rather than letting a partial cloud pass for the whole dataset.
    const int maxPointRows = std::max(1, this->settings->getMaxGlyphs());

    // Disable the action while loading to prevent double-submit
    if (ui->actionOpenVbt) {
        ui->actionOpenVbt->setEnabled(false);
    }
    // Busy until the worker answers: held by the callback, which says the
    // outcome before any box.
    QString vbtName = QFileInfo(headerPath).fileName();
    if (vbtName.endsWith(u".bin.head"_s))
        vbtName.chop(9);
    auto busy = std::make_shared<visivo::BusyStatus>(this, visivo::openingTexts(vbtName),
                                                     visivo::BusyStatus::Scope::Detached);

    auto *watcher = new QFutureWatcher<VbtOpenTaskResult>(this);
    QObject::connect(
            watcher, &QFutureWatcher<VbtOpenTaskResult>::finished, this,
            [this, watcher, headerPath, busy]() {
                watcher->deleteLater();

                if (ui->actionOpenVbt) {
                    ui->actionOpenVbt->setEnabled(true);
                }

                const auto result = watcher->result();
                if (!result.valid) {
                    busy->finish(visivo::BusyOutcome::Failed);
                    QMessageBox::critical(this, u"Could not open VBT"_s, result.error);
                    return;
                }
                // Values that look like the other byte order than the header
                // says (issue #165): ask; a changed answer opens it again (the
                // answer is remembered, so that open is not asked again).
                if (visivo::askVbtByteOrder(this, result.backendUrl, headerPath,
                                            result.openResult.byteOrderWarning,
                                            result.openResult.byteOrder)) {
                    busy->finish(visivo::BusyOutcome::Cancelled);
                    this->doOpenVbtPath(headerPath, /*userStarted=*/false);
                    return;
                }

                QWidget *win = nullptr;
                const QString vbtType = result.openResult.kind == u"volume"_s
                        ? u"vbt-volume"_s : u"vbt"_s;
                if (result.openResult.kind == u"volume"_s) {
                    win = new vtkWindowVbtVolume(
                            result.openResult, result.subsetResult,
                            result.backendUrl, result.backendToken,
                            result.sessionId, headerPath, this);
                } else {
                    auto *vbtWin = new vtkWindowVbt(
                            result.openResult, result.subsetResult,
                            result.backendUrl, result.backendToken,
                            result.sessionId, headerPath, this);
                    // On session expiry the window emits reopenRequested; reuse normal open flow.
                    QObject::connect(vbtWin, &vtkWindowVbt::reopenRequested,
                                     this, [this](const QString &path) {
                                         this->doOpenVbtPath(path, /*userStarted=*/false);
                                     });
                    win = vbtWin;
                }
                visivo::showViewerOn(win, visivo::screenForNewWindow(this));
                win->raise();
                win->activateWindow();
                busy->finish(visivo::BusyOutcome::Done);

                // Record after successful open (inside the watcher callback
                // because kind is only known after the async open completes).
                if (this->recentMgr) {
                    // Strip .bin.head suffix for the display name.
                    QString name = QFileInfo(headerPath).fileName();
                    if (name.endsWith(u".bin.head"_s)) {
                        name.chop(9);
                    }
                    this->recentMgr->record(headerPath, name, vbtType);
                }
            });

    watcher->setFuture(
            QtConcurrent::run(&runVbtOpenTask, headerPath, backendUrl, backendToken,
                              maxPointRows, userStarted));
}
