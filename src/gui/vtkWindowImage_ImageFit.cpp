// vtkWindowImage_ImageFit.cpp
// The image viewer's side of the 2-D Gaussian component fit (issue #493).
//
// Tools > Statistics > Gaussian Components fits elliptical Gaussians to the
// selected region of this image on the backend (POST
// /v1/photometry/image_fit), so it works with Remote and on very large images:
// only the region is read. The parameters live in Inspector > Parameters, the
// components come back as a table and as ellipse regions in this window's
// region list, and the model and residual maps join the layers as derived maps
// with their Session Data rows. All of that is ImageFitController; this file
// only says which map is fitted, how the request is sent, and where the maps go.

#include "ToolRowText.h"
#include "vtkWindowImage.h"
#include "ui_vtkWindowImage.h"

#include "ResultPlotRowModel.h"
#include "ImageFitController.h"
#include "ImageFitMaps.h"
#include "ToolResultDialog.h"
#include "WorkspaceChrome.h"
#include "app/BackendClient.h"
#include "app/DatasetName.h"

#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMenu>
#include <QStatusBar>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
namespace imf = visivo::imagefit;

namespace {
constexpr auto kToolName = "Gaussian components";
}

void vtkWindowImage::setupImageFit()
{
    const bool haveDataset = !this->remoteDatasetId.isEmpty();
    m_actImageFit = ui->menuTools->addAction(u"Gaussian Components"_s);
    m_actImageFit->setCheckable(true);
    ToolRowText::markPanelTool(m_actImageFit);
    m_actImageFit->setToolTip(
            haveDataset ? u"Fit elliptical Gaussian components to the selected region: position, "
                          u"size, position angle and flux with errors, and the sizes with the "
                          u"beam taken out. Settings in Inspector ▸ Parameters."_s
                        : u"Needs the image open on a backend: the fit runs there, on the "
                          u"region."_s);
    m_actImageFit->setEnabled(haveDataset);

    m_imageFit = new ImageFitController(this);
    QPointer<vtkWindowImage> self(this);
    ImageFitController::Host host;
    host.target = [self](ImageFitController::Target *t, QString *why) {
        if (!self || self->remoteDatasetId.isEmpty()) {
            *why = u"Needs the image open on a backend."_s;
            return false;
        }
        t->sourceLabel = u"this image (%1)"_s.arg(QFileInfo(self->filepath).fileName());
        t->mapName = QFileInfo(self->filepath).fileName();
        return true;
    };
    // The user reads and types brightnesses in the unit the window shows; the fit is made in
    // the file's (#856): the request leaves in it and the answer comes back into the unit
    // shown, maps included, so the table, the maps and the colour bars agree.
    host.fileRequest = [self](const imf::Request &request) {
        return self ? imf::toFileUnits(request,
                                       BackendClient::displayValueScale(self->remoteDatasetId))
                    : request;
    };
    host.run = [self](const ImageFitController::Target &, const imf::Request &shownRequest,
                      ImageFitController::Done done) {
        if (!self)
            return;
        const double scale = BackendClient::displayValueScale(self->remoteDatasetId);
        const imf::Request request = imf::toFileUnits(shownRequest, scale);
        const QString url = self->remoteBackendUrl;
        const QString token = self->remoteBackendToken;
        const QString session = self->remoteSessionId;
        const QString datasetId = self->remoteDatasetId;
        auto *watcher = new QFutureWatcher<imf::Result>(self);
        QObject::connect(watcher, &QFutureWatcher<imf::Result>::finished, self,
                         [watcher, done, self, scale, datasetId]() {
            imf::Result r = watcher->result();
            watcher->deleteLater();
            // The answer is in the file's unit: it comes back in the unit shown now, which may
            // not be the one it was asked in if Show as changed while it ran, so it lands in
            // the table (rescaled by that change) in the same unit (#920).
            const double nowScale = self ? BackendClient::displayValueScale(datasetId) : scale;
            const QString nowUnit = self ? self->shownBunit() : QString();
            if (r.valid)
                imf::toDisplayUnits(r, nowScale, nowUnit);
            done(r, {}, r.valid ? QString() : r.error);
        });
        watcher->setFuture(QtConcurrent::run([url, token, session, datasetId, request]() {
            BackendClient client(url, token);
            client.setSessionId(session);
            return client.requestImageFit(datasetId, request);
        }));
    };
    host.regions = &this->m_regions;
    host.regionsChanged = [self]() {
        if (self)
            self->onRegionListChanged();
    };
    host.scopedId = [self](const QString &stem) { return self ? self->scopedProductId(stem) : stem; };
    host.showMap = [self](const QString &label, const QByteArray &data, int x0, int y0, int w,
                          int h, bool residual, const QString &, const QVariantMap &) {
        if (!self)
            return;
        // The maps arrive in the unit shown (host.run converts the whole answer).
        auto img = imf::mapImage(data, x0, y0, w, h);
        double lo = 0.0, hi = 1.0;
        if (!img || !imf::mapRange(data, &lo, &hi))
            return;
        if (residual) {
            const double a = std::max(std::abs(lo), std::abs(hi));
            lo = -(a > 0.0 ? a : 1.0);
            hi = -lo;
        } else if (!(hi > lo)) {
            hi = lo + 1.0;
        }
        self->addDerivedLayer(img, label, StokesRole::None,
                              residual ? u"CoolWarm"_s : u"Inferno"_s, lo, hi);
    };
    host.registerRun = [self](const QString &productId, const QString &label,
                              const QVariantMap &params, const QVariantMap &record,
                              const QList<ReplayStep> &replay) {
        if (!self)
            return;
        // The table is a tab of the Results row; the row of Session Data shows, puts away
        // and reopens it (the controller keeps the run).
        self->m_resultTabs.bind(productId,
                                visivo::resultrow::productTabKey(u"imagefit"_s, productId),
                                [self, productId]() {
                                    if (self && self->m_imageFit)
                                        self->m_imageFit->openProduct(productId);
                                });
        self->registerAnalysisProduct(u"imagefit"_s, label, params, productId, record,
                                      /*layerIndex=*/-1, /*origin=*/{}, replay);
    };
    host.hostTable = [self](const QString &productId, QWidget *table, const QString &title) {
        if (self)
            self->addResultPlot(table, title,
                                visivo::resultrow::productTabKey(u"imagefit"_s, productId));
    };
    // The fit has run and its table, maps and row are up: the button is not lit for a block
    // that has nothing left to ask (#947). Last, so nothing the run opened can re-light it.
    host.finished = [self]() {
        if (self)
            ToolRowText::releasePanelTool(self->m_actImageFit);
    };
    host.parentWidget = [self]() -> QWidget * { return self.data(); };
    host.status = [self](const QString &message, int ms) {
        if (!self)
            return;
        if (message.isEmpty())
            self->statusBar()->clearMessage();
        else
            self->statusBar()->showMessage(message, ms);
    };
    m_imageFit->setHost(std::move(host));

    QObject::connect(m_actImageFit, &QAction::toggled, this, [this](bool on) {
        if (!on) {
            releaseToolSettings(QString::fromLatin1(kToolName));
            refreshToolSettingsPanel(/*reveal=*/false);
            return;
        }
        m_imageFit->refreshSource();
        if (this->m_workspaceChrome)
            claimToolSettings(QString::fromLatin1(kToolName), m_imageFit->settings());
        else
            statusBar()->showMessage(u"The component fit's settings need the workspace "
                                     u"Inspector."_s, 6000);
    });
}
