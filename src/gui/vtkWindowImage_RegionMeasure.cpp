#include "vtkWindowImage.h"
#include "ui_vtkWindowImage.h"

#include "app/BackendClient.h"
#include "PathProfileTool.h"
#include "ProductOrigin.h"
#include "RegionMeasure.h"
#include "RegionModel.h"
#include "ToolResultDialog.h"

#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QMessageBox>
#include <QPointer>
#include <QScopeGuard>
#include <QStatusBar>
#include <QtConcurrentRun>

#include <cmath>
#include <set>

using namespace Qt::StringLiterals;

// ── Line profile, image noise and sky positions (issue #503) ─────────────────
// What a line region and the noise of a continuum image need beyond the area
// statistics of vtkWindowImage_Region.cpp. The numbers come from the backend,
// read from the file at full resolution (POST /v1/regions/profile and
// /v1/regions/noise); the rows and the CSV are plain functions in
// RegionMeasure.h.

QString vtkWindowImage::worldLabelAtPixel(double x, double y) const
{
    if (!this->remoteHasCelestialAxes())
        return {};
    double nativeX = 0.0, nativeY = 0.0, frameX = 0.0, frameY = 0.0;
    if (!this->remoteNativeSkyAt(x, y, nativeX, nativeY)
        || !this->convertRemoteCelestialCoordinates(nativeX, nativeY, frameX, frameY))
        return {};
    // The same text as the probe readout, in the frame and format chosen.
    return u"%1=%2  %3=%4"_s.arg(this->selectedFrameAxisTitle(0),
                                 this->formatRemoteOverlayCoordinate(0, frameX),
                                 this->selectedFrameAxisTitle(1),
                                 this->formatRemoteOverlayCoordinate(1, frameY));
}

void vtkWindowImage::setupPathProfile()
{
    m_pathProfile = new PathProfileTool(/*cube=*/false, this);
    // A deleted path takes the rows kept from it: the same removal the Session Data menu runs.
    m_pathProfile->setRowRemover([this](const QStringList &ids) { this->removeSessionProducts(ids); });
    // The profile opens as a tab of the row under the image (#862).
    m_pathProfile->setPlotHost([this](QWidget *plot, const QString &title, const QString &key) {
        this->addResultPlot(plot, title, key);
    });
    // ONE Profile tool (issue #860) for what were three: a line, a polyline, and the profile along
    // the selected path. Switching it on arms the drawing (a line, or a polyline: its Draw
    // setting) and shows its settings, the sampling width and the PV button, in the Inspector;
    // a path drawn is read at once, and the width re-reads it. Drawing modes exclude each
    // other, so starting a region, the ruler or the probe switches Profile off.
    m_actPathProfile = ui->menuTools->addAction(u"Profile"_s);
    m_actPathProfile->setCheckable(true);
    m_actPathProfile->setToolTip(
            u"Draw a line (or a path) on the image to plot the values along it. Drag a line, or "
            u"click the vertices of a polyline and double-click to finish; the values are "
            u"averaged across a sampling width, with a position-velocity cut in a linked cube. "
            u"Settings in Inspector ▸ Parameters. Switching it on ends the region, ruler or "
            u"probe you had armed; Esc cancels."_s);
    QObject::connect(m_actPathProfile, &QAction::toggled, this, [this](bool on) {
        if (on) {
            this->refreshPathProfile();
            this->claimToolSettings(u"Profile"_s, m_pathProfile->settings());
            this->armProfileDrawing();
        } else {
            // Off by the user: the drawing it armed ends. Off because another drawing
            // mode started: that mode is already armed, and stays.
            if (!m_profileEndedByMode)
                this->disarmProfileDrawing();
            this->releaseToolSettings(u"Profile"_s);
            this->refreshToolSettingsPanel(/*reveal=*/false);
        }
    });
    QObject::connect(m_pathProfile->settings(), &PathProfileSettings::drawShapeChanged, this,
                     [this](bool) {
                         if (m_actPathProfile && m_actPathProfile->isChecked())
                             this->armProfileDrawing();
                     });
    QObject::connect(m_pathProfile->settings(), &PathProfileSettings::measureRequested, this, [this]() {
        if (const auto *r = this->m_regions.selected(); r && visivo::measure::isProfilePath(*r))
            this->analyzeLineRegion(*r);
    });
    QObject::connect(m_pathProfile->settings(), &PathProfileSettings::pvRequested, this,
                     [this]() { this->extractPvInCubes(); });
    this->refreshPathProfile();
}

void vtkWindowImage::armProfileDrawing()
{
    QAction *shape = m_pathProfile && m_pathProfile->settings()->drawsPolyline()
            ? this->actionPolylineRegion.data()
            : this->actionLineRegion.data();
    if (!shape || shape->isChecked())
        return;
    // The region tool that draws it. Arming it unchecks the others (and with them any
    // intermediate state would end Profile): the guard says this is Profile's own doing.
    const QScopeGuard done([this]() { m_profileArming = false; });
    m_profileArming = true;
    shape->setChecked(true);
}

void vtkWindowImage::disarmProfileDrawing()
{
    for (QAction *a : { this->actionLineRegion.data(), this->actionPolylineRegion.data() })
        if (a && a->isChecked())
            a->setChecked(false);
}

void vtkWindowImage::syncProfileTool()
{
    // Called after every change of drawing mode (syncModeStrip). Profile is on while the
    // line or polyline tool is the armed one; any other mode ends it.
    if (m_profileArming || !m_actPathProfile || !m_actPathProfile->isChecked())
        return;
    if (this->regionMode == RegionMode::Line || this->regionMode == RegionMode::Polyline) {
        // The line and the polyline are Profile's own drawing tools: reaching the other one
        // from the mode strip changes what Profile draws, it does not end it.
        m_pathProfile->settings()->setDrawsPolyline(this->regionMode == RegionMode::Polyline);
        return;
    }
    const QScopeGuard done([this]() { m_profileEndedByMode = false; });
    m_profileEndedByMode = true;
    m_actPathProfile->setChecked(false);
}

void vtkWindowImage::refreshPathProfile()
{
    if (!m_pathProfile)
        return;
    PathProfileSettings *page = m_pathProfile->settings();
    const auto *r = this->m_regions.selected();
    const bool path = r && visivo::measure::isProfilePath(*r);
    page->setPathText(path ? visivo::measure::pathSummary(*r)
                           : u"Drag a line (or click the vertices of a polyline) on the image, or "
                             u"select one in the region list."_s);
    page->setAvailable(path && !this->remoteDatasetId.isEmpty(),
                       path ? u"This image is not open on a backend: the profile is read from "
                              u"the file there."_s
                            : u"Select a line or polyline region first."_s);
    this->refreshPathProfilePv();
    // A path that is gone takes its plot with it.
    std::set<int> live;
    for (const visivo::regions::Region &region : this->m_regions.regions())
        live.insert(region.id);
    m_pathProfile->closePlotsExcept(live);
    // A path edited while its plot is open is read again, once the drag ends.
    if (!m_regionDrag.active)
        m_pathProfile->remeasureMoved(
                [this](int id) { return this->m_regions.find(id); });
}

void vtkWindowImage::refreshPathProfilePv()
{
    if (!m_pathProfile)
        return;
    const CommandGate::Gate gate = this->pvInLinkedCubeGate();
    m_pathProfile->settings()->setPvAvailable(gate.enabled, gate.reason);
}

void vtkWindowImage::analyzeLineRegion(const visivo::regions::Region &line)
{
    if (!m_pathProfile)
        return;
    PathProfileTool::Request request;
    request.backend = { this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
                        this->remoteDatasetId };
    request.path = line;
    request.worldLabel = [this](double x, double y) { return this->worldLabelAtPixel(x, y); };
    request.stillCurrent = [this](const visivo::regions::Region &r) {
        const visivo::regions::Region *now = this->m_regions.find(r.id);
        return now && visivo::regions::sameGeometry(*now, r);
    };
    request.keep = [this, id = line.id](const QString &label, const QVariantMap &params,
                                        const QVariantMap &record, const QVariantMap &origin) {
        // Kept in Session Data with the path it was measured on.
        return this->registerAnalysisProduct(u"region"_s, label, params,
                                      this->scopedProductId(u"region-%1"_s.arg(id)), record,
                                      /*layerIndex=*/-1, origin, /*replay=*/{}, id);
    };
    this->statusBar()->showMessage(u"%1: reading the profile along the path…"_s.arg(line.name), 4000);
    m_pathProfile->measure(request);
}

void vtkWindowImage::estimateImageNoise()
{
    if (this->remoteDatasetId.isEmpty() || this->isBusy()) {
        this->statusBar()->showMessage(
                u"The noise is read from the file by the backend: this image is not open on one."_s,
                6000);
        return;
    }
    // The regions marked as background in their properties are the source-free
    // pixels the user chose; with none, the whole image is clipped.
    QJsonArray background;
    for (const visivo::regions::Region &r : this->m_regions.regions()) {
        if (!visivo::regions::isBackground(r) || !visivo::regions::hasArea(r.shape))
            continue;
        QJsonObject c = visivo::regions::toCanonical(r, 0.0);
        c.remove(u"props"_s);
        c[u"name"_s] = r.name;
        background.append(c);
    }
    bool useRegions = !background.isEmpty();
    if (useRegions) {
        QMessageBox ask(QMessageBox::Question, u"Estimate Noise"_s,
                        u"%1 region%2 marked as background. Measure the noise on %3, or "
                        u"sigma-clip the whole image?"_s
                                .arg(background.size()).arg(background.size() == 1 ? u" is"_s : u"s are"_s)
                                .arg(background.size() == 1 ? u"it"_s : u"them"_s),
                        QMessageBox::NoButton, this);
        auto *regionsButton = ask.addButton(u"Background regions"_s, QMessageBox::AcceptRole);
        auto *autoButton = ask.addButton(u"Whole image (automatic)"_s, QMessageBox::ActionRole);
        ask.addButton(QMessageBox::Cancel);
        ask.exec();
        if (ask.clickedButton() == autoButton)
            useRegions = false;
        else if (ask.clickedButton() != regionsButton)
            return;
    }
    this->statusBar()->showMessage(u"Estimating the noise of the image…"_s, 0);
    const int generation = ++this->m_noiseGeneration;

    using Result = BackendImageNoiseResult;
    auto *watcher = new QFutureWatcher<Result>(this);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, this,
                     [this, watcher, generation, useRegions]() {
        watcher->deleteLater();
        const Result r = watcher->result();
        if (generation != this->m_noiseGeneration)
            return;
        this->statusBar()->clearMessage();
        if (!r.valid) {
            QMessageBox::warning(this, u"Estimate Noise"_s,
                                 r.error.isEmpty() ? u"The backend could not estimate the noise."_s
                                                   : r.error);
            return;
        }
        const QString subtitle = useRegions ? u"background regions"_s
                                            : u"whole image, sigma-clipped"_s;
        const QVariantMap record = ToolResultDialog::makeRecord(
                u"Image Noise"_s, subtitle, { { u"Noise"_s, visivo::measure::noiseRows(r) } });
        // A second estimate replaces the first one's window, as showRecordedResult does.
        const QString slot = u"recorded-result:"_s + this->scopedProductId(u"noise"_s);
        if (auto *previous = this->findChild<ToolResultDialog *>(slot)) {
            previous->setObjectName(QString());
            previous->close();
        }
        auto *dlg = new ToolResultDialog(this);
        // Named as the product's own window (showRecordedResult), so its row's box
        // and its Remove find it.
        dlg->setObjectName(slot);
        dlg->applyRecord(record);
        dlg->show();

        QVariantMap params;
        params.insert(u"From"_s, subtitle);
        params.insert(visivo::measure::rmsLabel(), visivo::measure::withUnit(r.rms, r.bunit));
        params.insert(visivo::measure::madLabel(), visivo::measure::withUnit(r.madSigma, r.bunit));
        if (r.beamAreaPix > 0.0)
            params.insert(u"RMS per pixel"_s,
                          u"%1 Jy/pixel"_s.arg(visivo::measure::num(r.rmsPerPixel, 6)));
        this->registerAnalysisProduct(u"noise"_s, u"Image noise"_s, params,
                                      this->scopedProductId(u"noise"_s), record);
    });
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
    watcher->setFuture(QtConcurrent::run([url, token, session, dataset, background]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.imageNoise(dataset, background);
    }));
}
