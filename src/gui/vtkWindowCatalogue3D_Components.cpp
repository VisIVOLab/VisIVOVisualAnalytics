// vtkWindowCatalogue3D_Components.cpp
// Several particle components of a snapshot in one picture (issue #394): gas,
// dark matter, stars and black holes, each a layer with its own colour map,
// composed on the backend (/v1/particle_layers/preview, docs/technical/
// backend-api/particle-layers.md) and shown by a RaytraceViewport that has no
// GPU view. The layers and their rules are app/ParticleLayers.h, their editor
// ParticleLayersPanel; this file puts them in the window as the ray-traced
// light is: a check under the Shape, a card in the sidebar, a page of the render
// stack, the window's camera handed over when the view is turned on and back
// when it is turned off, and one Session Data row per layer.

#include "vtkWindowCatalogue3D.h"

#include "ParticleLayersPanel.h"
#include "RaytraceOutput.h"
#include "RaytraceViewport.h"
#include "VolumeColorbar.h"
#include "theme/DockWidgets.h"
#include "WorkspaceChrome.h"
#include "app/DatasetName.h"
#include "app/ParticleLayers.h"

#include <vtkRenderer.h>

#include <QCheckBox>
#include <QFrame>
#include <QLabel>
#include <QStackedWidget>
#include <QStatusBar>
#include <QVBoxLayout>

using namespace Qt::Literals::StringLiterals;

bool vtkWindowCatalogue3D::componentsAvailable() const
{
    // The backend draws it: the table is open there. A SubFind catalogue lists
    // objects, not particles; only a snapshot's own particle types are layers.
    if (this->remoteDatasetId.isEmpty() || !this->m_renderStack || !this->m_pointTable
        || this->m_componentMetadata.value(u"catalogue_kind"_s).toString() == u"subfind"_s)
        return false;
    QStringList references;
    for (const auto &component : this->m_snapshotComponents)
        references << component.second;
    return visivo::particlelayers::offersComponents(references);
}

QString vtkWindowCatalogue3D::layerProductId(const QString &reference) const
{
    return u"layer@%1#%2"_s.arg(this->m_copilotRouteKey, reference);
}

QString vtkWindowCatalogue3D::layerReferenceOfProduct(const QString &productId) const
{
    const QString prefix = u"layer@%1#"_s.arg(this->m_copilotRouteKey);
    return productId.startsWith(prefix) ? productId.mid(prefix.size()) : QString();
}

RaytraceViewport *vtkWindowCatalogue3D::shownRayView() const
{
    if (!this->m_renderStack)
        return nullptr;
    QWidget *shown = this->m_renderStack->currentWidget();
    if (this->m_rtView && shown == this->m_rtView)
        return this->m_rtView;
    if (this->m_layersView && shown == this->m_layersView)
        return this->m_layersView;
    return nullptr;
}

std::array<double, 6> vtkWindowCatalogue3D::rayFrameBox() const
{
    std::array<double, 6> bounds{ 1.0, -1.0, 1.0, -1.0, 1.0, -1.0 };
    this->renderer->ComputeVisiblePropBounds(bounds.data());
    return bounds;
}

QJsonObject vtkWindowCatalogue3D::rayCamera() const
{
    // The view on screen leads: a hidden one may hold an older pose.
    if (RaytraceViewport *shown = this->shownRayView(); shown && !shown->camera().isEmpty())
        return shown->camera();
    if (this->m_rtView && !this->m_rtView->camera().isEmpty())
        return this->m_rtView->camera();
    if (this->m_layersView && !this->m_layersView->camera().isEmpty())
        return this->m_layersView->camera();
    return {};
}

void vtkWindowCatalogue3D::leaveComponents(const QString &why)
{
    // Unchecked as the user would: updateGeometryMode puts the shape back.
    if (this->m_componentsCheck && this->m_componentsCheck->isChecked())
        this->m_componentsCheck->setChecked(false);
    this->statusBar()->showMessage(why, 10000);
}

void vtkWindowCatalogue3D::buildComponentsView()
{
    QPointer<vtkWindowCatalogue3D> self(this);

    // The reference of the component this window opened: the snapshot's own
    // path, or by its particle type when the window was opened another way.
    QString opened = this->filepath;
    QList<ParticleLayersPanel::Component> components;
    for (const auto &component : std::as_const(this->m_snapshotComponents)) {
        components.append({ component.first, component.second,
                           this->m_componentRows.value(component.second, -1) });
    }
    bool found = false;
    for (const auto &component : components)
        found = found || component.reference == opened;
    if (!found) {
        const int type = this->m_componentMetadata.value(u"type"_s).toInt(-1);
        for (const auto &component : components)
            if (type >= 0
                && visivo::particlelayers::sourceOfReference(component.reference).gadgetType == type) {
                opened = component.reference;
                break;
            }
    }

    this->m_layersPanel = new ParticleLayersPanel;
    this->m_layersPanel->setBackend(this->backendUrl, this->backendToken, this->remoteSessionId);
    this->m_layersPanel->setDatasetId(this->remoteDatasetId);
    this->m_layersPanel->setSessionKey(visivo::datasetFilePath(this->filepath));
    this->m_layersPanel->setComponents(components, opened, this->numericColumns());

    // The card the Ray-traced one is: dressed as the sidebar's others, below the shape.
    auto *layersSection = new visivo::dock::CollapsibleSection(u"COMPONENTS"_s, true, false);
    layersSection->setObjectName(u"componentsCard"_s);
    this->m_layersCard = layersSection;
    auto *cardLayout = layersSection->contentLayout();
    cardLayout->addWidget(this->m_layersPanel);
    auto *outHeader = new QLabel(u"Output"_s, this->m_layersCard);
    outHeader->setStyleSheet(u"font-weight: 600; color: #64748b;"_s);
    cardLayout->addWidget(outHeader);
    if (this->m_vizPageLayout && this->m_reprCard)
        this->m_vizPageLayout->insertWidget(
                this->m_vizPageLayout->indexOf(this->m_reprCard) + 1, this->m_layersCard);

    // The view: the backend's frames, no GPU. Moving asks for a sample of each
    // component, stopping for the whole picture.
    RaytraceViewport::Source source;
    source.backendUrl = this->backendUrl;
    source.token = this->backendToken;
    source.sessionId = this->remoteSessionId;
    source.gpu = false;
    source.previewPath = u"/v1/particle_layers/preview"_s;
    source.request = [self]() {
        return self && self->m_layersPanel ? self->m_layersPanel->stillRequest() : QJsonObject();
    };
    source.previewEmpty = [self]() {
        return self && self->m_layersPanel && self->m_layersPanel->layerCount() == 0;
    };
    source.previewRequest = [self](bool settled) {
        return self && self->m_layersPanel ? self->m_layersPanel->previewRequest(settled)
                                           : QJsonObject();
    };
    source.frameBox = [self = QPointer<vtkWindowCatalogue3D>(this)]() {
        return self ? self->rayFrameBox()
                    : std::array<double, 6>{ 1.0, -1.0, 1.0, -1.0, 1.0, -1.0 };
    };
    this->m_layersView = new RaytraceViewport(source, this->m_renderStack);
    this->m_renderStack->addWidget(this->m_layersView);
    QObject::connect(this->m_layersView, &RaytraceViewport::cameraChanged, this,
                     &vtkWindowCatalogue3D::broadcastComparisonRaytraceCamera);
    QObject::connect(this->m_layersView, &RaytraceViewport::message, this,
                     [this](const QString &text) { this->statusBar()->showMessage(text, 8000); });
    // A backend without the route draws nothing: the view goes off, and says why.
    QObject::connect(this->m_layersView, &RaytraceViewport::unavailable, this,
                     [this](const QString &text) { this->leaveComponents(text); });
    QObject::connect(this->m_layersView, &RaytraceViewport::previewFrame, this->m_layersPanel,
                     &ParticleLayersPanel::takePreviewFrame);
    QObject::connect(this->m_layersPanel, &ParticleLayersPanel::changed, this->m_layersView,
                     &RaytraceViewport::refresh);
    QObject::connect(this->m_layersPanel, &ParticleLayersPanel::refineRequested, this->m_layersView,
                     &RaytraceViewport::refresh);
    QObject::connect(this->m_layersPanel, &ParticleLayersPanel::message, this,
                     [this](const QString &text) { this->statusBar()->showMessage(text, 8000); });
    QObject::connect(this->m_layersPanel, &ParticleLayersPanel::listChanged, this,
                     [this]() { this->refreshPaneProducts(); });
    // The headset's layers follow the window's (issue #662): the next link,
    // code, Show or Open on Headset carries them.
    QObject::connect(this->m_layersPanel, &ParticleLayersPanel::listChanged, this,
                     [this]() { this->pushSessionToVrDialog(); });
    QObject::connect(this->m_layersPanel, &ParticleLayersPanel::changed, this,
                     [this]() { this->pushSessionToVrDialog(); });

    // Stills and movies of the picture, rendered by the backend (a task of the
    // layers, with the windows of the view so it is as bright).
    RaytraceOutput::Source out;
    out.backendUrl = this->backendUrl;
    out.token = this->backendToken;
    out.sessionId = this->remoteSessionId;
    out.taskPath = u"/v1/tasks/particle_layers"_s;
    out.label = u"Components"_s;
    out.stillInViewShape = true;   // a pane keeps its picture area after Render Still (#738)
    out.request = source.request;
    out.camera = [self]() {
        return self && self->m_layersView ? self->m_layersView->camera() : QJsonObject();
    };
    out.viewSize = [self]() {
        return self && self->m_renderStack ? self->m_renderStack->size() : QSize(16, 9);
    };
    this->m_layersOutput = new RaytraceOutput(std::move(out), this->m_layersCard);
    cardLayout->addWidget(this->m_layersOutput);
    // The card joins a page already in the fixed sidebar column: its controls
    // shrink to it, and its buttons take a snugger padding so two fit a row
    // (the Save buttons were cut short at the theme's 16 px).
    WorkspaceChrome::fitControlsToColumn(this->m_layersCard);
    // On the content, not the section: the header is a button too.
    layersSection->content()->setStyleSheet(u"QPushButton { padding: 6px 8px; }"_s);
    // "Save still…" in the card, and File > Save View As, take the picture the
    // output renders (the one on show, or a new one).
    QObject::connect(this->m_layersPanel, &ParticleLayersPanel::saveStillRequested,
                     this->m_layersOutput, &RaytraceOutput::saveStill);
    QObject::connect(this->m_layersOutput, &RaytraceOutput::showStill, this->m_layersView,
                     &RaytraceViewport::showStill);
    QObject::connect(this->m_layersOutput, &RaytraceOutput::message, this,
                     [this](const QString &text) { this->statusBar()->showMessage(text, 10000); });
    QObject::connect(this->m_layersView, &RaytraceViewport::stillDismissed, this->m_layersOutput,
                     &RaytraceOutput::stillDismissed);
}

void vtkWindowCatalogue3D::setComponentsView(bool on)
{
    if (!on) {
        if (this->m_layersCard)
            this->m_layersCard->hide();
        if (this->m_layersView && this->m_renderStack
            && this->m_renderStack->currentWidget() == this->m_layersView) {
            // Back to the view the camera was turned to: this window's.
            const QJsonObject camera = this->m_layersView->camera();
            if (!camera.isEmpty())
                this->takeRayCamera(camera);
            this->showRenderPage(this->m_renderPage);
            this->refreshColorbar();
        }
        // Taken by the view shown again, if it was on show: forgotten.
        if (this->m_layersView)
            this->m_layersView->clearCamera();
        if (this->m_layersPanel)
            this->refreshPaneProducts();   // the layers' rows go
        this->pushSessionToVrDialog();     // one table again on the headset (#662)
        return;
    }
    if (!this->componentsAvailable()) {
        this->leaveComponents(
                u"Several components are drawn by the backend, from a snapshot that has them "
                u"and is open there."_s);
        return;
    }
    this->updateSplatPass();   // nothing local is drawn meanwhile
    if (!this->m_layersPanel)
        this->buildComponentsView();
    this->m_layersCard->show();
    this->m_layersPanel->start();
    this->pushSessionToVrDialog();   // the headset gets the layers (#662)
    if (this->m_colorbar)
        this->m_colorbar->hide();   // the picture is composed, not a colour scale
    if (this->m_renderStack->currentWidget() == this->m_layersView) {
        this->m_layersView->refresh();
        return;
    }
    // The camera of the view on screen before it is replaced; the page changes
    // once it is in, so a view turned off meanwhile finds nothing to take an
    // older camera from.
    const quint64 request = ++this->m_layersCameraRequest;
    this->viewCamera([self = QPointer<vtkWindowCatalogue3D>(this), request](
                             const QJsonObject &camera, const QString &error) {
        if (!self || !self->m_layersView || request != self->m_layersCameraRequest
            || self->geometryMode != GeometryMode::Components)
            return;   // turned off, or asked again, while it was on its way
        if (camera.isEmpty()) {
            self->leaveComponents(error);
            return;
        }
        self->m_layersView->setCamera(
                self->linkedWithPeers() ? camera : self->m_layersView->entryCamera(camera));
        self->m_layersView->refresh();
        self->m_renderStack->setCurrentWidget(self->m_layersView);
        self->refreshPaneProducts();
    });
}
