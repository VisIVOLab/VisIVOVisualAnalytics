// vtkWindowCube_ImageFit.cpp
// The cube viewer's side of the 2-D Gaussian component fit (issue #493).
//
// The same tool as the image viewer's (ImageFitController: one Inspector block,
// one request, one table, one set of ellipse regions), on the map of the pane
// the user is working in:
//
//   * the 2-D slice (or the Channels pane): the channel on screen of the cube's
//     own dataset, read on the backend at full resolution;
//   * a moment map: the file the moment is written to for the map tools, opened
//     as a dataset and reused until the moment is recomputed (withMomentDataset,
//     as the angular power spectrum and the skeleton do). The recipe of that
//     moment heads the replay record, since it is part of what was measured.
//
// The model and residual maps are image products that mount in a pane, as every
// generator's map does.

#include "ToolRowText.h"
#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "ResultPlotRowModel.h"
#include "ImageFitController.h"
#include "ImageFitMaps.h"
#include "WorkspaceChrome.h"
#include "app/BackendClient.h"
#include "app/CosmologyReplay.h"

#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMenu>
#include <QStatusBar>
#include <QtConcurrent/QtConcurrent>

#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkRenderWindow.h>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
namespace imf = visivo::imagefit;
namespace cosmo = visivo::cosmology;

namespace {
constexpr auto kToolName = "Gaussian components";
}

void vtkWindowCube::setupImageFit()
{
    m_actImageFit = ui->menuTools->addAction(u"Gaussian Components"_s);
    m_actImageFit->setCheckable(true);
    ToolRowText::markPanelTool(m_actImageFit);
    m_actImageFit->setToolTip(
            u"Fit elliptical Gaussian components to the selected region of the 2D slice or of "
            u"a moment map: position, size, position angle and flux with errors, and the "
            u"sizes with the beam taken out. Settings in Inspector ▸ Parameters."_s);

    m_imageFit = new ImageFitController(this);
    QPointer<vtkWindowCube> self(this);
    ImageFitController::Host host;

    // The map of the pane the user is working in, the way the region tools pick it.
    host.target = [self](ImageFitController::Target *t, QString *why) {
        if (!self)
            return false;
        if (self->remoteDatasetId.isEmpty()) {
            *why = u"Needs the cube open on a backend: the fit runs there, on the region."_s;
            return false;
        }
        vtkRenderWindow *win = self->regionAnalysisWin();
        if (!win) {
            *why = u"Show the 2D Slice or a moment map in a pane to fit it."_s;
            return false;
        }
        const int slot = self->regionPaneSlot(win);
        QString product = slot >= 0 && self->m_slots[slot].view.kind == ViewId::Product
                ? self->m_slots[slot].view.productId
                : QString();
        // The slice can wear a map as its background: that map is what is on
        // screen, not the channel behind it.
        if (product.isEmpty() && win == static_cast<vtkRenderWindow *>(self->sliceWin.GetPointer())
            && !self->m_sliceBackdropProductId.isEmpty())
            product = self->m_sliceBackdropProductId;
        const QString cubeName = QFileInfo(self->filepath).fileName();
        if (product.isEmpty() || product == self->channelMirrorId()) {
            if (self->m_displayedSliceIndex < 0) {
                *why = u"Show the 2D Slice first."_s;
                return false;
            }
            t->useChannel = true;
            t->channel = self->m_displayedSliceIndex;
            t->sourceLabel = u"channel %1 of the cube"_s.arg(t->channel + 1);
            t->mapName = u"%1, channel %2"_s.arg(cubeName).arg(t->channel + 1);
            t->params.insert(u"Map"_s, u"2D slice, channel %1 (1-based)"_s.arg(t->channel + 1));
            t->productKey.clear();
            return true;
        }
        const auto it = self->m_products2d.constFind(product);
        if (!product.startsWith(u"moment"_s) || it == self->m_products2d.cend()) {
            *why = u"Only the 2D slice and moment maps can be fitted: this pane shows "
                   u"something else."_s;
            return false;
        }
        t->productKey = product;
        t->originX = it->hasRegionOrigin ? it->regionOrigin.x() : 0;
        t->originY = it->hasRegionOrigin ? it->regionOrigin.y() : 0;
        t->sourceLabel = u"%1, channels %2–%3"_s.arg(it->label).arg(it->channelStart + 1)
                                 .arg(it->channelEnd + 1);
        t->mapName = it->label;
        t->params.insert(u"Map"_s, u"%1, channels %2–%3%4"_s.arg(it->label)
                                           .arg(it->channelStart + 1)
                                           .arg(it->channelEnd + 1)
                                           .arg(it->maskEnabled ? u", masked"_s : QString()));
        return true;
    };

    host.run = [self](const ImageFitController::Target &target, const imf::Request &request,
                      ImageFitController::Done done) {
        if (!self)
            return;
        if (target.productKey.isEmpty()) {
            const QString url = self->remoteBackendUrl;
            const QString token = self->remoteBackendToken;
            const QString session = self->remoteSessionId;
            const QString datasetId = self->remoteDatasetId;
            auto *watcher = new QFutureWatcher<imf::Result>(self);
            QObject::connect(watcher, &QFutureWatcher<imf::Result>::finished, self,
                             [watcher, done]() {
                const imf::Result r = watcher->result();
                watcher->deleteLater();
                done(r, {}, r.valid ? QString() : r.error);
            });
            watcher->setFuture(QtConcurrent::run([url, token, session, datasetId, request]() {
                BackendClient client(url, token);
                client.setSessionId(session);
                return client.requestImageFit(datasetId, request);
            }));
            return;
        }
        if (self->m_momentMapToolBusy) {
            // One moment-map tool at a time (they share the write of the moment).
            self->statusBar()->showMessage(
                    u"Another moment-map tool is still running: fit when it has finished."_s, 6000);
            done({}, {}, QString());
            return;
        }
        self->withMomentDataset<imf::Result>(
                u"Gaussian components of %1"_s.arg(target.mapName), target.productKey,
                [request](BackendClient &client, const QString &datasetId) {
                    return client.requestImageFit(datasetId, request);
                },
                [done](const imf::Result &r, const MomentDataset &dataset, const QString &error) {
                    ImageFitController::Extras extras;
                    extras.params.insert(u"Moment FITS"_s, dataset.path);
                    extras.leadingSteps = cosmo::momentDatasetSteps(dataset.source);
                    done(r, extras, error);
                },
                // Cancelled, or the moment was removed meanwhile: nothing comes back.
                [done]() { done({}, {}, QString()); });
    };

    host.regions = &this->m_regions;
    host.regionsChanged = [self]() {
        if (self)
            self->onRegionListChanged();
    };
    host.scopedId = [self](const QString &stem) { return self ? self->scopedProductId(stem) : stem; };

    host.showMap = [self](const QString &label, const QByteArray &data, int x0, int y0, int w, int h,
                          bool residual, const QString &unit, const QVariantMap &params) {
        if (!self)
            return;
        // At pixel 0 of its own grid: where it sits in the cube is the product's
        // regionOrigin (below), as for every cropped map.
        auto img = imf::mapImage(data, 0, 0, w, h);
        if (!img)
            return;
        const QString key = label.toLower().replace(u' ', u'-');
        const QString productId = self->addImageProduct(
                u"imagefit"_s, key, label, img, unit, params,
                residual ? u"CoolWarm"_s : u"Inferno"_s, /*symmetricRange=*/residual);
        // Where the box sits in the cube: exports write the crop's astrometry, and
        // the region overlays place the fitted ellipses on it.
        if (auto it = self->m_products2d.find(productId); it != self->m_products2d.end()) {
            it->regionOrigin = QPoint(x0, y0);
            it->hasRegionOrigin = true;
            self->refreshPaneRegionOverlays();
        }
        // addImageProduct only fills a FREE pane: a map the user just asked for
        // is shown, as the skeleton mask is, by the path that opens its row.
        // The residual is the one that says whether the fit is right.
        if (!residual || productId.isEmpty())
            return;
        bool shown = false;
        for (int i = 0; i < 4; ++i)
            if (self->m_slots[i].frame && self->m_slots[i].frame->isVisible()
                && self->m_slots[i].view == PaneView{ ViewId::Product, productId })
                shown = true;
        if (!shown)
            self->activateSessionView(QString(), productId);
    };

    host.registerRun = [self](const QString &productId, const QString &label,
                              const QVariantMap &params, const QVariantMap &,
                              const QList<ReplayStep> &replay) {
        // The table is a tab of the Results row; Session Data shows, puts away and reopens it
        // (the controller keeps the run).
        if (!self)
            return;
        self->m_resultTabs.bind(productId,
                                visivo::resultrow::productTabKey(u"imagefit"_s, productId),
                                [self, productId]() {
                                    if (self && self->m_imageFit)
                                        self->m_imageFit->openProduct(productId);
                                });
        self->registerAnalysisProduct(u"imagefit"_s, label, params, nullptr, productId,
                                      QString(), {},
                                      /*selectInSession=*/true, replay);
    };
    host.hostTable = [self](const QString &productId, QWidget *table, const QString &title) {
        if (self)
            self->addResultPlot(table, title,
                                visivo::resultrow::productTabKey(u"imagefit"_s, productId));
    };
    // The fit has run and everything it shows is up: the button goes off (#947).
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
            this->releaseToolSettings(QString::fromLatin1(kToolName));
            this->refreshToolSettingsPanel(/*reveal=*/false);
            return;
        }
        m_imageFit->refreshSource();
        this->claimToolSettings(QString::fromLatin1(kToolName), m_imageFit->settings());
    });
}
