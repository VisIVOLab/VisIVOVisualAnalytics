#include "MainWindow.h"
#include "ui_MainWindow.h"

#include "AboutDialog.h"
#include "AuthWrapper.h"
#include "app/BackendClient.h"
#include "app/BackendClientFactory.h"
#include "app/SampClient.h"
#include "app/SampMessageHandler.h"
#include "app/RecentDatasetsManager.h"
#include "app/ThemeManager.h"
#include "CommandPalette.h"
#include "DataHubWidget.h"
#include "DiagnosticsWindow.h"
#include "RemoteFileBrowserDialog.h"
#include "Settings.h"
#include "SettingsDialog.h"
#include "theme/VisivoTheme.h"
#include "SourceFindDialog.h"
#include "WebViewProcess.h"

#include <QWebEngineView>
#include "vtkWindowCatalogue3D.h"
#include "vtkWindowCube.h"
#include "vtkWindowImage.h"

#include <QLabel>
#include <QStatusBar>
#include "HiPSWindow.h"
#include "vtkWindowVbt.h"
#include "vtkWindowVbtVolume.h"
#include "McutoutJobDialog.h"
#include "SourceTableDialog.h"
#include "VLKBInventoryTree.h"
#include "ToolRunStrip.h"
#include "VlkbPosString.h"
#include "SkavaSearchPanel.h"
#include "../skava/SkavaClient.h"
#include "../Settings.h"
#include "vlkb/VlkbQueryService.h"

#include <QButtonGroup>
#include <QCloseEvent>
#include <QDebug>
#include <QDir>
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

#include <cmath>

#include "app/DiagnosticsManager.h"

#include <vtkImageData.h>

using namespace Qt::StringLiterals;

// ── MainWindow: Sky (extracted from MainWindow.cpp) ──

void MainWindow::startPanoramicView()
{
    if (this->m_panoramicStarted)
        return;
    this->m_panoramicStarted = true;
    auto webobj = new WebViewProcess(ui->view);
    auto webChannel = new QWebChannel(ui->view);
    webChannel->registerObject(u"webobj"_s, webobj);
    ui->view->page()->setWebChannel(webChannel);
    QObject::connect(webobj, &WebViewProcess::processJavascript, this,
                     &MainWindow::skyRegionSelected);
    this->loadPanoramicView();
}

void MainWindow::revealVLKBTab()
{
    if (!this->m_tabs || !this->m_vlkbPanel) return;
    this->startPanoramicView();   // the web page is loaded on first use

    // Already in the tab strip → just focus it.
    const int existing = this->m_tabs->indexOf(this->m_vlkbPanel);
    if (existing >= 0) {
        this->m_tabs->setCurrentIndex(existing);
        // Re-frame on every reveal, not only the first: the pane's size is only
        // real once it is on screen, and it changes with the window.
        this->frameGalacticPlane();
        return;
    }

    // User had closed it earlier; re-add right after the Data Hub.
    this->m_vlkbPanel->setParent(this->m_tabs);
    this->m_vlkbPanel->show();
    const int idx = this->m_tabs->insertTab(1, this->m_vlkbPanel, u"VLKB"_s);
    this->m_tabs->setCurrentIndex(idx);
    this->frameGalacticPlane();
}

void MainWindow::revealSkavaTab()
{
    if (!this->m_tabs) return;

    if (!this->m_skavaPanel) {
        // The panel handles its own state (filters, results, provenance) and
        // hands back two requests: open a dataset (routed next to the data by
        // doOpenSkavaDataset) and run an operation on the node that holds it.
        auto *skava = new SkavaSearchPanel(this->settings, this->m_tabs);
        QObject::connect(skava, &SkavaSearchPanel::openSkavaDatasetRequested,
                         this, &MainWindow::doOpenSkavaDataset);
        QObject::connect(skava, &SkavaSearchPanel::nodeOperationRequested,
                         this, &MainWindow::doSkavaNodeOperation);
        this->m_skavaPanel = skava;
    }

    const int existing = this->m_tabs->indexOf(this->m_skavaPanel);
    if (existing >= 0) {
        this->m_tabs->setCurrentIndex(existing);
        return;
    }
    this->m_skavaPanel->show();
    const int idx = this->m_tabs->addTab(this->m_skavaPanel, u"SKAVA"_s);
    this->m_tabs->setCurrentIndex(idx);
}

void MainWindow::openHiPS()
{
    const QString backendUrl   = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();
    auto *hipsWidget = new HiPSWindow(backendUrl, backendToken, m_tabs);
    this->m_lastHiPSWindow = hipsWidget;
    QObject::connect(hipsWidget, &QObject::destroyed, this, [this]() {
        this->m_lastHiPSWindow.clear();
    });
    const int idx = m_tabs->addTab(hipsWidget, u"HiPS Viewer"_s);
    m_tabs->setCurrentIndex(idx);

    if (this->recentMgr) {
        this->recentMgr->record(u"hips"_s, u"HiPS Viewer"_s, u"hips"_s);
    }
}


namespace {
/// How long to wait for the VLKB inventory service before giving up.
constexpr int kVlkbQueryTimeoutMs = 120000;
}   // namespace

void MainWindow::loadPanoramicView()
{
    const QUrl url = QUrl::fromUserInput(this->settings->getPanoramicView());
    this->m_panoramicUrl = url;

    // A failed load leaves a QWebEngineView showing nothing at all — the same
    // black rectangle as a working page that has not painted yet, with no hint
    // of which of the two it is. The panoramic view is a REMOTE page served by
    // an INAF host, so the ordinary reasons to see nothing are being off the
    // VPN, the service being down, or a wrong URL in the settings — all of them
    // things the user can act on, and none of them visible today.
    //
    // ONE persistent connection, not a fresh single-shot per call: loadFinished
    // belongs to the view, not to a particular load(), so changing the URL in
    // Settings while a load is still out would leave two handlers racing for
    // the same signal — the one that fired would report whichever URL its own
    // lambda had captured, which need not be the one that failed.
    if (!this->m_panoramicHandlerConnected) {
        this->m_panoramicHandlerConnected = true;
        QObject::connect(ui->view, &QWebEngineView::loadFinished, this, [this](bool ok) {
            // setHtml() below is itself a load, and reports back here. Let it
            // through without reacting, or a failure would redraw itself.
            if (ok) {
                this->m_panoramicShowingError = false;
                this->frameGalacticPlane();
                return;
            }
            if (this->m_panoramicShowingError) {
                this->m_panoramicShowingError = false;
                return;
            }
            this->m_panoramicShowingError = true;
            const QString html =
                    u"<html><body style='background:#12161c;color:#c9d3df;"
                    u"font-family:-apple-system,Segoe UI,sans-serif;padding:32px'>"
                    u"<h2 style='color:#e8a33d;margin:0 0 12px'>"
                    u"Panoramic view unavailable</h2>"
                    u"<p>Could not load <code>%1</code>.</p>"
                    u"<p>The panoramic view is served by a remote host: check that you "
                    u"are on a network that can reach it (some INAF services need the "
                    u"VPN), that the service is up, and that the URL under "
                    u"<b>Settings &rarr; Panoramic view</b> is the one you mean. The "
                    u"VLKB query on the right still works without it if you type the "
                    u"coordinates yourself.</p></body></html>"_s
                            .arg(this->m_panoramicUrl.toString().toHtmlEscaped());
            ui->view->setHtml(html, this->m_panoramicUrl);
            qWarning().noquote()
                    << u"[sky] panoramic view failed to load: %1"_s.arg(
                               this->m_panoramicUrl.toString());
        });
    }
    this->m_panoramicShowingError = false;
    ui->view->load(url);
}


void MainWindow::frameGalacticPlane()
{
    // The remote page opens on empty space: its own init() ends with
    //
    //   var mapBoundsInitialZoom = new OpenLayers.Bounds(135.337, 16000.0, 135.337, 20000.0);
    //   map.zoomToExtent(mapBoundsInitialZoom);
    //
    // and that rectangle is degenerate in x and lies entirely OUTSIDE the map,
    // which spans y -4398..0 — so the view lands nowhere and the user has to
    // hunt for the Galactic plane with the pan arrows before doing anything.
    // We cannot change the page, but we can tell it where to look once it has
    // loaded, through the same channel the selection controls already use.
    //
    // By default we FIT THE HEIGHT of the survey rather than pick a zoom level:
    // the strip is about 61 times wider than it is tall, so any fixed level is
    // right for exactly one window size — level 7 frames it thinly on a small
    // window and leaves half the pane empty on a large one. Fitting the height
    // centres the plane and fills the pane on both. A non-zero PanoramicView/zoom
    // in the settings overrides this with that level, for anyone who wants to
    // open somewhere specific.
    //
    // Written defensively: this runs inside a page we do not own, so it checks
    // that OpenLayers and the map are there and reports rather than throwing if
    // the page ever changes shape.
    const int zoom = this->settings ? this->settings->getPanoramicZoom() : 0;
    const QString js = uR"JS(
        (function () {
            try {
                if (typeof map === 'undefined' || !map || typeof OpenLayers === 'undefined')
                    return 'no-map';
                // The page is loaded at startup while the VLKB tab is still
                // hidden, so the map div has no usable size until it is shown:
                // OpenLayers caches that size and must be told to re-read it,
                // or every computation below is done against a zero-sized
                // viewport and the view lands nowhere.
                map.updateSize();
                var e = map.getMaxExtent();
                var size = map.getSize();
                if (!e || !size || !size.h || size.h < 50) return 'not-visible';
                var cx = (e.left + e.right) / 2, cy = (e.top + e.bottom) / 2;
                var fixed = %1;
                if (fixed > 0) {
                    map.setCenter(new OpenLayers.LonLat(cx, cy), fixed);
                    return 'ok';
                }
                var h = e.getHeight();
                var w = h * (size.w / size.h);      // same aspect as the pane
                map.zoomToExtent(new OpenLayers.Bounds(cx - w / 2, cy - h / 2,
                                                       cx + w / 2, cy + h / 2));
                return 'ok';
            } catch (err) { return 'error: ' + err; }
        })();
    )JS"_s.arg(zoom);
    // Deferred: called straight after show()/insertTab() the widget has not been
    // laid out yet, so the map would measure the size it is about to stop having.
    QTimer::singleShot(0, this, [this, js]() {
        if (!ui || !ui->view)
            return;
        ui->view->page()->runJavaScript(js, [](const QVariant &r) {
            const QString out = r.toString();
            if (out == u"not-visible"_s)
                return;   // hidden tab at startup; the reveal will do it
            if (out != u"ok"_s)
                qWarning().noquote()
                        << u"[sky] could not frame the Galactic plane: %1"_s.arg(out);
        });
    });
}

void MainWindow::changeViewSelectionMode()
{
    if (ui->radioSelNone->isChecked()) {
        ui->view->page()->runJavaScript(u"activatePointSelection(false)"_s);
        ui->view->page()->runJavaScript(u"activateRectangularSelection(false)"_s);
        return;
    }

    if (ui->radioSelPoint->isChecked()) {
        ui->view->page()->runJavaScript(u"activatePointSelection(true)"_s);
        return;
    }

    // ui->radioSelRect->isChecked
    ui->view->page()->runJavaScript(u"activateRectangularSelection(true)"_s);
}


void MainWindow::skyRegionSelected(const QString &point, const QString &area)
{
    ui->radioSelNone->setChecked(true);

    // Get coords
    const QStringList coordsStr = point.split(',');
    const double coords[2] = { coordsStr[0].simplified().toDouble(),
                               coordsStr[1].simplified().toDouble() };
    ui->lineLon->setText(QString::number(coords[0]));
    ui->lineLat->setText(QString::number(coords[1]));

    // Get Area
    if (area.isEmpty()) {
        // Point
        if (ui->lineRadius->text().isEmpty()) {
            ui->lineRadius->setText(QString::number(0.1));
        }
        ui->lineDLon->clear();
        ui->lineDLat->clear();
    } else {
        // Rect
        const QStringList areaStr = area.split(',');
        const double rect[2] = { areaStr[0].simplified().toDouble(),
                                 areaStr[1].simplified().toDouble() };
        ui->lineRadius->clear();
        ui->lineDLon->setText(QString::number(rect[0]));
        ui->lineDLat->setText(QString::number(rect[1]));
    }
}


namespace {

/// What the VLKB panel's fields add up to: which shape, and whether it is one
/// the service can be asked about at all.
struct VlkbRegionRequest
{
    bool valid{ false };
    bool circle{ false };
    double lon{ 0.0 };
    double lat{ 0.0 };
    double radius{ 0.0 };
    double halfLon{ 0.0 };
    double halfLat{ 0.0 };
    QString problem;      ///< why it is not usable, when it is not
};

VlkbRegionRequest readRegion(const QString &lonText, const QString &latText,
                             const QString &radiusText, const QString &dLonText,
                             const QString &dLatText)
{
    VlkbRegionRequest request;
    if (lonText.trimmed().isEmpty() || latText.trimmed().isEmpty()) {
        request.problem = QStringLiteral(
                "Enter a galactic longitude and latitude, then a radius (for a cone) "
                "or dl / db (for a box).");
        return request;
    }
    bool lonOk = false;
    bool latOk = false;
    request.lon = lonText.trimmed().toDouble(&lonOk);
    request.lat = latText.trimmed().toDouble(&latOk);
    if (!lonOk || !latOk || !std::isfinite(request.lon) || !std::isfinite(request.lat)) {
        // A QDoubleValidator accepts intermediate text — "-", "1e" — and
        // toDouble() turns those into 0, which is a different, valid-looking
        // region on the sky.
        request.problem = QStringLiteral("The longitude and latitude must be numbers.");
        return request;
    }

    // The shape follows the fields, which is the existing behaviour — but it
    // was invisible, and an empty radius with empty dl/db silently produced a
    // RANGE of zero size that the service answers with nothing at all.
    const auto positiveNumber = [](const QString &text) {
        bool ok = false;
        const double value = text.trimmed().toDouble(&ok);
        return ok && std::isfinite(value) && value > 0.0;
    };
    const bool hasRadius = positiveNumber(radiusText);
    const bool hasBox = positiveNumber(dLonText) || positiveNumber(dLatText);
    if (!hasRadius && !hasBox) {
        request.problem = QStringLiteral(
                "Give the region a size: a radius for a cone search, or dl and db for a box.");
        return request;
    }

    request.circle = hasRadius;
    request.radius = radiusText.toDouble();
    request.halfLon = dLonText.toDouble() * 0.5;
    request.halfLat = dLatText.toDouble() * 0.5;
    if (!request.circle && !(positiveNumber(dLonText) && positiveNumber(dLatText))) {
        request.problem = QStringLiteral("A box needs both dl and db.");
        return request;
    }
    request.valid = true;
    return request;
}

}   // namespace

void MainWindow::refreshVlkbQueryPreview()
{
    if (!m_vlkbQueryPreview)
        return;
    const VlkbRegionRequest request =
            readRegion(ui->lineLon->text(), ui->lineLat->text(), ui->lineRadius->text(),
                       ui->lineDLon->text(), ui->lineDLat->text());
    if (!request.valid) {
        m_vlkbQueryPreview->setText(u"<i>%1</i>"_s.arg(request.problem.toHtmlEscaped()));
        ui->btnQuery->setEnabled(false);
        return;
    }

    const QString pos = request.circle
            ? visivo::circlePosString(request.lon, request.lat, request.radius)
            : visivo::rangePosString(request.lon, request.lat, request.halfLon, request.halfLat);
    QString text = u"Will query <b>%1</b>"_s.arg(request.circle ? u"a cone"_s : u"a box"_s)
            + u"<br><tt>%1</tt>"_s.arg(pos.toHtmlEscaped());
    if (!request.circle && visivo::rangeWrapsThroughZero(request.lon, request.halfLon))
        text += u"<br><i>crosses l = 0°, so the longitude range is sent wrapped</i>"_s;
    m_vlkbQueryPreview->setText(text);
    // …but not while one is already in flight.
    ui->btnQuery->setEnabled(!(m_vlkbQueryWatchdog && m_vlkbQueryWatchdog->isActive()));
}

void MainWindow::startMcutoutJob(const QVector<BackendMcutoutItem> &items,
                                 const QStringList &labels)
{
    auto *job = new McutoutJobDialog(items, labels, this->settings->getVLKBUrl(),
                                     this->auth->bearerToken(AuthService::VLKB),
                                     this->settings->getBackendUrl(),
                                     this->settings->getBackendToken(), this);
    QObject::connect(job, &McutoutJobDialog::openRequested, this,
                     &MainWindow::openMcutoutResults);
    job->show();
}

void MainWindow::openMcutoutResults(const QVector<McutoutResultFile> &files)
{
    // Images of the same source cover the same patch of sky: one viewer each,
    // the rest as its layers. A cube cannot be a layer and opens on its own;
    // so does a file whose type is unknown, rather than be forced into a layer.
    QStringList groups;
    QHash<QString, QVector<McutoutResultFile>> images;
    for (const McutoutResultFile &f : files) {
        if (f.type != u"image"_s) {
            this->doOpenDataPath(f.path);
            continue;
        }
        if (!images.contains(f.group))
            groups << f.group;
        images[f.group] << f;
    }
    for (const QString &group : groups) {
        QPointer<vtkWindowImage> viewer;
        for (const McutoutResultFile &f : images.value(group)) {
            if (viewer)
                viewer->addLayerFromBackendPath(f.path, f.label);
            else
                viewer = this->openVlkbImageViewer(f.path, f.label);
        }
    }
}

void MainWindow::openSourceTableCutouts()
{
    auto *dialog = new SourceTableDialog(this->settings->getVLKBUrl(), this->auth, this);
    QObject::connect(dialog, &SourceTableDialog::cutoutsRequested, this,
                     [this](const QVector<BackendMcutoutItem> &items, const QStringList &labels) {
                         this->startMcutoutJob(items, labels);
                     });
    dialog->show();
}

void MainWindow::queryVlkb()
{
    if (m_vlkbQueryWatchdog && m_vlkbQueryWatchdog->isActive()) {
        // A second query would replace the run and the watchdog connection,
        // and the first one's completion would then end the second's run.
        QMessageBox::information(this, u"VLKB"_s,
                                 u"A VLKB query is already running."_s);
        return;
    }
    const VlkbRegionRequest request =
            readRegion(ui->lineLon->text(), ui->lineLat->text(), ui->lineRadius->text(),
                       ui->lineDLon->text(), ui->lineDLat->text());
    if (!request.valid) {
        QMessageBox::information(this, u"VLKB"_s, request.problem);
        return;
    }

    const double lon = request.lon;
    const double lat = request.lat;
    const bool useCircle = request.circle;
    const double radius = request.radius;
    const double dl = request.halfLon;
    const double db = request.halfLat;

    // Build the POS string that will later be forwarded to SODA. The wrap is
    // in visivo::normalisedGalacticLongitude (VlkbPosString.h, unit-tested):
    // this used to add 180 to a negative longitude instead of 360, so every
    // query near l = 0 — the Galactic centre — searched the far side of the
    // Galaxy instead.
    const QString posStr = useCircle ? visivo::circlePosString(lon, lat, radius)
                                     : visivo::rangePosString(lon, lat, dl, db);

    ui->btnQuery->setEnabled(false);
    // A query over a crowded region takes seconds, and a disabled button is not
    // feedback: the panel sat there looking broken. The run strip takes the button's place.
    auto *svc = new VlkbQueryService(this->settings->getVLKBUrl(), this->auth, this);
    // Cancel stops waiting: deleting the service drops its request with it, and nothing it
    // would have said is heard.
    QPointer<VlkbQueryService> svcGuard(svc);
    ToolRun::Options runOptions;
    runOptions.onCancel = [this, svcGuard]() {
        if (m_vlkbQueryWatchdog)
            m_vlkbQueryWatchdog->stop();
        ui->btnQuery->setEnabled(true);
        if (svcGuard) {
            svcGuard->disconnect(this);
            svcGuard->deleteLater();
        }
    };
    const quint64 runId = m_vlkbQueryRun->begin(u"Querying the VLKB archive"_s, runOptions);

    // Neither signal is guaranteed to arrive: a connection that stalls leaves
    // the service waiting for ever, and with it the disabled button and the
    // run strip. The watchdog ends that, and says so.
    if (!m_vlkbQueryWatchdog) {
        m_vlkbQueryWatchdog = new QTimer(this);
        m_vlkbQueryWatchdog->setSingleShot(true);
    }
    m_vlkbQueryWatchdog->disconnect();
    QObject::connect(m_vlkbQueryWatchdog, &QTimer::timeout, this, [this, svc, runId]() {
        m_vlkbQueryRun->finish(runId, ToolRun::End::Failed,
                               u"The VLKB archive did not answer."_s);
        ui->btnQuery->setEnabled(true);
        svc->disconnect(this);
        svc->deleteLater();
        QMessageBox::warning(this, u"VLKB query"_s,
                             u"The VLKB archive did not answer within %1 seconds."_s
                                     .arg(kVlkbQueryTimeoutMs / 1000));
    });
    m_vlkbQueryWatchdog->start(kVlkbQueryTimeoutMs);

    // On success — show the inventory tree; svc lives until it emits.
    QObject::connect(svc, &VlkbQueryService::searchFinished, this,
                     [this, svc, posStr, runId](const QByteArray &votable) {
                         m_vlkbQueryWatchdog->stop();
                         m_vlkbQueryRun->finish(runId, ToolRun::End::Done);
                         ui->btnQuery->setEnabled(true);
                         svc->deleteLater();

                         // Use nullptr parent so the tree appears as an independent window.
                         auto *tree = new VLKBInventoryTree(votable, posStr, nullptr);
                         tree->setAttribute(Qt::WA_DeleteOnClose);
                         tree->show();
                         tree->raise();

                         // When user double-clicks a dataset, ask the backend to download
                         // the FITS so it lands on the backend filesystem, not the client.
                         // QPointer: the inventory has WA_DeleteOnClose and the
                         // download watcher belongs to MainWindow, so closing
                         // the inventory while a cutout is in flight used to
                         // leave this callback dereferencing a freed window.
                         QPointer<VLKBInventoryTree> treeGuard(tree);

                         // The archive's batch API. One job for the whole
                         // selection, collected once — and it keeps running on
                         // the archive whether or not the window stays open.
                         QObject::connect(tree, &VLKBInventoryTree::batchRequested, this,
                                          [this](const QStringList &ids, const QString &pos,
                                                 const QStringList &names,
                                                 const QStringList &types) {
                             QVector<BackendMcutoutItem> items;
                             items.reserve(ids.size());

                             // Use the position as src-id for the mcutout request,
                             // replace spaces with underscore.
                             const QString srcId = QString(pos).replace(' ', '_');

                             // One inventory is one region: all its images are
                             // layers of one viewer.
                             for (int i = 0; i < ids.size(); ++i)
                                 items.append({ ids.at(i), pos, types.value(i), srcId });
                             this->startMcutoutJob(items, names);
                         });
                         // One handler, three intentions. The fetch, the error
                         // reporting and the "requesting…" bookkeeping are the same
                         // whatever the user chose to do with the result, so they
                         // live in one place and the choice is a parameter.
                         QObject::connect(tree, &VLKBInventoryTree::cutoutRequested, this,
                                          [this, treeGuard](const QString &ivoID, const QString &pos,
                                                            const QString &name, const QString &type) {
                                              this->fetchVlkbCutout(ivoID, pos, name, type, treeGuard,
                                                                    VlkbCutoutMode::Layer);
                                          });
                         QObject::connect(tree, &VLKBInventoryTree::openInNewWindowRequested, this,
                                          [this, treeGuard](const QString &ivoID, const QString &pos,
                                                            const QString &name, const QString &type) {
                                              this->fetchVlkbCutout(ivoID, pos, name, type, treeGuard,
                                                                    VlkbCutoutMode::NewWindow);
                                          });
                         QObject::connect(tree, &VLKBInventoryTree::saveFileRequested, this,
                                          [this, treeGuard](const QString &ivoID, const QString &pos,
                                                            const QString &name, const QString &type) {
                                              this->fetchVlkbCutout(ivoID, pos, name, type, treeGuard,
                                                                    VlkbCutoutMode::SaveOnly);
                                          });
                     });

    QObject::connect(svc, &VlkbQueryService::searchFailed, this,
                     [this, svc, runId](const QString &err) {
                         m_vlkbQueryWatchdog->stop();
                         m_vlkbQueryRun->finish(runId, ToolRun::End::Failed,
                                                u"The VLKB query failed."_s);
                         ui->btnQuery->setEnabled(true);
                         svc->deleteLater();
                         QMessageBox queryBox(QMessageBox::Critical, u"VLKB query failed"_s,
                                              err, QMessageBox::Ok, this);
                         queryBox.setTextFormat(Qt::PlainText);
                         queryBox.exec();
                     });

    // The very string the panel previewed, so preview, search and cutout are
    // one region rather than three constructions of it.
    svc->searchPos(posStr);
}

// ── One VLKB cutout, three things the user might want from it ────────────────
//
// The datasets in an inventory are co-spatial, so the default for a 2-D one is
// to become a LAYER of a single viewer rather than a window of its own. The
// context menu offers the two exceptions: a separate window (to compare two
// side by side) and saving the file without opening anything.
void MainWindow::fetchVlkbCutout(const QString &ivoID, const QString &pos,
                                 const QString &displayName, const QString &type,
                                 QPointer<VLKBInventoryTree> tree, VlkbCutoutMode mode)
{
    const QString sodaUrl = this->settings->getVLKBUrl()
            + u"/soda/sync?ID="_s + QUrl::toPercentEncoding(ivoID)
            + u"&POS="_s + QUrl::toPercentEncoding(pos)
            + u"&POSSYS=GALACTIC"_s;
    const QString bearer = this->auth->bearerToken(AuthService::VLKB);

    // A 2-D cutout bound for the inventory's shared viewer takes its place in
    // line NOW, in the order the rows were selected: the fetches finish in
    // whatever order the archive answers, and the layers must not.
    const bool sharedLayer = tree && mode == VlkbCutoutMode::Layer && type == u"image"_s;
    // The order state belongs to the requests too, so a cutout that waits behind an earlier one
    // is not lost with the inventory if the user closes it meanwhile.
    const std::shared_ptr<visivo::VlkbLayerOrder> order = sharedLayer ? tree->layerOrder() : nullptr;
    const int slot = order ? order->reserve() : -1;

    auto *watcher = new QFutureWatcher<BackendVlkbFetchResult>(this);
    QObject::connect(watcher, &QFutureWatcher<BackendVlkbFetchResult>::finished, this,
                     [this, tree, displayName, type, mode, watcher, slot, order]() {
                         watcher->deleteLater();
                         const auto res = watcher->result();
                         // Tell the inventory the wait is over whichever way it
                         // ended: it is the window the user is looking at, and it
                         // has been saying "requesting…" since the click.
                         if (tree)
                             tree->noteCutoutFinished(displayName, res.valid);
                         if (!res.valid) {
                             // This slot is settled BEFORE the box: the box is
                             // modal and spins its own event loop, and the
                             // cutouts behind this one would sit in the queue
                             // until the user dismissed it.
                             if (slot >= 0)
                                 this->addReleasedVlkbLayers(tree, order->fail(slot));
                             // The text is the remote service's own, shown as
                             // PLAIN text so markup in it is read, not rendered.
                             QMessageBox box(QMessageBox::Critical, u"VLKB cutout failed"_s,
                                             res.error, QMessageBox::Ok, this);
                             box.setTextFormat(Qt::PlainText);
                             box.exec();
                             return;
                         }

                         if (mode == VlkbCutoutMode::SaveOnly) {
                             this->saveVlkbCutoutAs(res.path, displayName);
                             return;
                         }

                         if (type != u"image"_s) {
                             // A cube cannot be a layer of a 2-D viewer, so it
                             // always opens in its own specialist window.
                             this->doOpenDataPath(res.path);
                             return;
                         }

                         if (mode == VlkbCutoutMode::NewWindow) {
                             // Deliberately NOT linked to the inventory: linking
                             // it would make the next layer land here instead of
                             // in the shared viewer.
                             this->openVlkbImageLayer(res.path, displayName, {});
                             return;
                         }

                         // With the inventory closed meanwhile, the released layers join the
                         // viewer the first such cutout opens (addReleasedVlkbLayers), rather
                         // than being dropped or opening a window apiece.
                         if (slot >= 0)
                             this->addReleasedVlkbLayers(tree,
                                                         order->complete(slot, res.path, displayName));
                         else
                             this->openVlkbImageLayer(res.path, displayName, {});
                     });

    const QString backendUrl = this->settings->getBackendUrl();
    const QString backendToken = this->settings->getBackendToken();
    watcher->setFuture(QtConcurrent::run([backendUrl, backendToken, sodaUrl, bearer, displayName]() {
        BackendClient bc(backendUrl, backendToken);
        return bc.vlkbFetchCutout(sodaUrl, bearer, displayName);
    }));
}

// The shared viewer of an inventory. Layers arrive here already in selection
// order; the first one opens the window (a chain of BLOCKING backend calls
// that spins a nested event loop, which delivers further completions), and
// anything that arrives meanwhile is parked behind it. The nested call finds
// the window claimed and returns, so the outer one is the only drainer and the
// order is kept.
void MainWindow::drainVlkbLayers(QPointer<VLKBInventoryTree> tree)
{
    if (!tree || tree->imageWindowPending() || !tree->hasPendingLayers())
        return;

    vtkWindowImage *win = tree->linkedImageWindow();
    if (!win) {
        if (!tree->claimImageWindow())
            return;
        // The first layer that opens becomes the viewer; one that cannot be
        // opened (openVlkbImageViewer has said why) does not take the rest
        // with it: the next parked layer tries instead.
        QStringList notOpened;
        while (!win && tree->hasPendingLayers()) {
            const auto first = tree->takeFirstPendingLayer();
            this->openVlkbImageLayer(first.first, first.second, tree);
            // The inventory may have been closed while the window opened.
            if (!tree)
                return;
            win = tree->linkedImageWindow();
            if (!win)
                notOpened << first.second;
        }
        if (!win) {
            tree->takePendingLayers();   // nothing left; gives the claim back
            QMessageBox box(QMessageBox::Warning, u"VLKB cutouts not opened"_s,
                            u"No viewer could be opened, so these cutouts could not be added:\n\n%1"_s
                                    .arg(notOpened.join(u'\n')),
                            QMessageBox::Ok, this);
            box.setTextFormat(Qt::PlainText);
            box.exec();
            return;
        }
    }
    for (const auto &layer : tree->takePendingLayers())
        win->addLayerFromBackendPath(layer.first, layer.second);
}

void MainWindow::addReleasedVlkbLayers(QPointer<VLKBInventoryTree> tree,
                                       const QList<visivo::VlkbLayerOrder::Layer> &released)
{
    if (!tree) {
        for (const auto &layer : released)
            this->addOrphanVlkbLayer(layer.path, layer.name);
        return;
    }
    for (const auto &layer : released)
        tree->queuePendingLayer(layer.path, layer.name);
    this->drainVlkbLayers(tree);
}

void MainWindow::addOrphanVlkbLayer(const QString &backendPath, const QString &displayName)
{
    if (m_vlkbOrphanWindow) {
        m_vlkbOrphanWindow->addLayerFromBackendPath(backendPath, displayName);
        return;
    }
    if (m_vlkbOrphanOpening) {
        // Another orphan is opening the viewer (a nested event loop delivered
        // this one): it adds whatever is parked once it exists.
        m_vlkbOrphanParked.append({ backendPath, displayName });
        return;
    }
    m_vlkbOrphanOpening = true;
    vtkWindowImage *win = this->openVlkbImageViewer(backendPath, displayName);
    m_vlkbOrphanOpening = false;
    m_vlkbOrphanWindow = win;
    const auto parked = std::exchange(m_vlkbOrphanParked, {});
    if (!win)
        return;   // openVlkbImageViewer has said why
    for (const auto &layer : parked)
        win->addLayerFromBackendPath(layer.first, layer.second);
}

// ── "Save File…": the file, not the picture ─────────────────────────────────
//
// The cutout the archive produced sits on the BACKEND, which is not always this
// machine, so "save it" cannot be a file copy. It goes the way every other
// artefact does — into Workspace Exports — and from there down to the path the
// user chose. The workspace copy is left in place on purpose: it is where the
// Data Hub can find it again.
void MainWindow::saveVlkbCutoutAs(const QString &backendPath, const QString &displayName)
{
    QString base = displayName.simplified().toLower();
    base.replace(QRegularExpression(u"[^a-z0-9]+"_s), u"_"_s);
    while (base.endsWith(u'_'))
        base.chop(1);
    if (base.isEmpty())
        base = u"vlkb_cutout"_s;
    base += u".fits"_s;

    const QString localPath = QFileDialog::getSaveFileName(
            this, u"Save VLKB cutout"_s,
            QDir(QDir::homePath()).absoluteFilePath(base),
            u"FITS files (*.fits *.fit);;All files (*)"_s);
    if (localPath.isEmpty())
        return;   // cancelled — nothing fetched twice, the cutout is already there

    this->statusBar()->showMessage(u"Saving %1…"_s.arg(displayName), 0);

    const QString url = this->settings->getBackendUrl();
    const QString token = this->settings->getBackendToken();
    struct SaveOutcome { bool ok{ false }; QString error; QString workspaceName; };
    auto *watcher = new QFutureWatcher<SaveOutcome>(this);
    QPointer<MainWindow> self(this);
    QObject::connect(watcher, &QFutureWatcher<SaveOutcome>::finished, this,
                     [self, watcher, localPath, displayName]() {
                         const SaveOutcome r = watcher->result();
                         watcher->deleteLater();
                         if (!self)
                             return;
                         self->statusBar()->clearMessage();
                         if (!r.ok) {
                             QMessageBox::warning(self, u"Save VLKB cutout"_s,
                                     r.error.isEmpty() ? u"The cutout could not be saved."_s
                                                       : r.error);
                             return;
                         }
                         QMessageBox::information(self, u"Save VLKB cutout"_s,
                                 u"%1 saved.\n\nFile: %2\n\nA copy is also in Workspace Exports "
                                 u"as %3, reachable from the Data Hub."_s
                                         .arg(displayName, localPath, r.workspaceName));
                     });
    watcher->setFuture(QtConcurrent::run([url, token, backendPath, base, localPath]() {
        SaveOutcome out;
        BackendClient c(url, token);
        // Opened first because the workspace copy is addressed by dataset, not
        // by path — and opening also proves the archive returned something the
        // backend can read.
        const auto opened = c.openDataset(backendPath);
        if (!opened.valid || opened.datasetId.isEmpty()) {
            out.error = opened.error.isEmpty() ? u"The backend could not open the cutout."_s
                                               : opened.error;
            return out;
        }
        const auto copied = c.copyDatasetToWorkspace(opened.datasetId, base);
        if (!copied.valid) {
            out.error = copied.error.isEmpty() ? u"The cutout could not be copied into the "
                                                 u"workspace."_s
                                               : copied.error;
            return out;
        }
        // The struct is shared with the delete call, so the field is named for that
        // one; here it carries the name the copy was given.
        out.workspaceName = copied.deletedFilename;
        QString err;
        if (!c.downloadExport(copied.deletedFilename, localPath, err)) {
            out.error = err.isEmpty() ? u"The workspace copy could not be downloaded."_s : err;
            return out;
        }
        out.ok = true;
        return out;
    }));
}
