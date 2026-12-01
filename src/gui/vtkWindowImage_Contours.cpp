#include "vtkWindowImage.h"
#include <QtConcurrent>
#include <QFutureWatcher>
#include <vtkTransform.h>
#include "ui_vtkWindowImage.h"
#include "CubeViewportGeometry.h"

#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "CatalogueTableModel.h"
#include "ContourExport.h"
#include "ContourSettingsPanel.h"
#include "ColorMaps.h"
#include "CatalogueOverlayUtils.h"
#include "DiagnosticsWindow.h"
#include "ImageLayerController.h"
#include "InspectorPanel.h"
#include "WorkspaceChrome.h"
#include "ImageLayerImportService.h"
#include "ImageLayerLoadTask.h"
#include "LUTCustomizerDialog.h"
#include "LayerListModel.h"
#include "ProfileWidget.h"
#include "RemoteFileBrowserDialog.h"
#include "qcustomplot.h"
#include "SidebarPanel.h"
#include "theme/SegmentedToggle.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "ToolResultDialog.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <vtkCamera.h>
#include <vtkAxisActor2D.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageSlice.h>
#include <vtkImageStack.h>
#include <vtkInteractorStyleImage.h>
#include <vtkInteractorStyleUser.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkCellArray.h>
#include <vtkPolyData.h>
#include <vtkDataArray.h>
#include <vtkPointData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkRendererCollection.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDebug>
#include <QKeySequence>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QPushButton>
#include <QTableWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMetaObject>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QPlainTextEdit>
#include <QDialog>
#include <QSlider>
#include <QStringList>
#include <QToolBar>
#include <QToolButton>
#include <QTableView>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)


// ── Contours ──
// The image's own contours and those of other files are ContourLayers
// (ContourLayer.h) drawn with the settings of ContourSettingsPanel: levels by
// count, sigma, logarithm or list, an optional smoothing, colours, width and
// dashed negative levels (issue #519).

namespace vc = visivo::contours;

namespace {

/// Two bounds that are the same number as far as typing is concerned: the panel
/// shows nine digits, so an untouched bound comes back slightly rounded.
bool sameBound(double a, double b)
{
    return std::abs(a - b) <= 1e-6 * std::max({ std::abs(a), std::abs(b), 1e-30 });
}

vtkRenderer *rendererOf(vtkRenderWindow *win)
{
    return win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
}

}   // namespace

ContourLayer *vtkWindowImage::ownContourLayer()
{
    if (!m_contourLayer) {
        m_contourLayer = std::make_unique<ContourLayer>();
        m_contourLayer->attach(rendererOf(ui->vtk->renderWindow()));
        m_contourLayer->setPixelScale(1.0, contourArcsecPerPixel());
    }
    return m_contourLayer.get();
}

const vc::Target *vtkWindowImage::editedContourTarget() const
{
    const int at = m_contourTarget ? m_contourTarget->currentIndex() : -1;
    return at >= 0 && at < m_contourTargets.size() ? &m_contourTargets.at(at) : nullptr;
}

ContourLayer *vtkWindowImage::editedContourLayer()
{
    const vc::Target *t = editedContourTarget();
    if (!t || t->master)
        return ownContourLayer();
    // A layer that has no set yet has nothing to edit.
    if (t->setIndex < 0 || t->setIndex >= m_externalContourLayers.size())
        return nullptr;
    return m_externalContourLayers.at(t->setIndex).layer.get();
}

vtkImageData *vtkWindowImage::contourDataOf(const ContourLayer *layer) const
{
    if (layer == m_contourLayer.get()) {
        return this->layers ? this->layers->getImageData(this->layers->getMasterIndex())
                            : nullptr;
    }
    for (const auto &ext : m_externalContourLayers)
        if (ext.layer.get() == layer)
            return ext.data;
    return nullptr;
}

double vtkWindowImage::contourArcsecPerPixel() const
{
    // The sky size of a pixel along the latitude axis, which is never stretched
    // by the projection.
    const double deg = std::abs(this->remoteDatasetCdelt[1]);
    return std::isfinite(deg) ? deg * 3600.0 : 0.0;
}

void vtkWindowImage::setupContourPipeline()
{
    auto *imageData = this->layers
            ? this->layers->getImageData(this->layers->getMasterIndex())
            : nullptr;
    if (!imageData) return;

    ContourLayer *layer = ownContourLayer();
    vc::Settings s = layer->settings();

    // The bounds follow the data until the user overrides them: setContoursVisible()
    // rebuilds this pipeline after every preview -> full swap, and re-reading the
    // range then would silently discard the numbers typed in the panel.
    double range[2];
    imageData->GetScalarRange(range);
    if (!m_contourBoundsUserSet && std::isfinite(range[0]) && std::isfinite(range[1])
        && range[0] < range[1]) {
        s.lower = range[0];
        s.upper = range[1];
    }
    // Levels in sigma need a noise: start from the pixels' own.
    if (!(s.sigma > 0.0))
        s.sigma = ContourLayer::noiseOf(imageData);

    layer->setInputData(imageData);
    layer->setPixelScale(1.0, contourArcsecPerPixel());
    const QString problem = layer->setSettings(s);
    layer->setVisible(m_contoursVisible);
    // The panel shows the values the layer is actually using, not the stale
    // defaults from construction time.
    if (m_contourPanel && editedContourLayer() == layer) {
        m_contourPanel->setSettings(s);
        m_contourPanel->setProblem(problem);
    }
    m_contourPipelineDirty = false;
}

void vtkWindowImage::onContourPanelChanged()
{
    if (!m_contourPanel)
        return;
    // Typing before the pipeline exists is not an error: build it, then apply.
    const vc::Target *picked = editedContourTarget();
    if (m_contourPipelineDirty && m_contoursVisible && m_contourTarget
        && (!picked || picked->master))
        setupContourPipeline();
    ContourLayer *layer = editedContourLayer();
    if (!layer)
        return;
    vc::Settings s = m_contourPanel->settings();
    const vc::Settings before = layer->settings();
    const bool own = layer == m_contourLayer.get();
    // From here the bounds are the user's, and data updates leave them alone.
    if (own && (!sameBound(s.lower, before.lower) || !sameBound(s.upper, before.upper)))
        m_contourBoundsUserSet = true;
    if (s.levelMode == vc::LevelMode::Sigma && !(s.sigma > 0.0)) {
        if (vtkImageData *data = contourDataOf(layer)) {
            s.sigma = ContourLayer::noiseOf(data);
            m_contourPanel->setSettings(s);
        }
    }
    const QString problem = layer->setSettings(s);
    m_contourPanel->setProblem(problem);
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::estimateContourNoise()
{
    ContourLayer *layer = editedContourLayer();
    if (!layer || !m_contourPanel)
        return;
    const bool own = layer == m_contourLayer.get();
    vtkImageData *data = contourDataOf(layer);
    // The result may land after the layer is gone (Clear All Contours): look it
    // up again by address before touching it.
    const auto apply = [this, layer](double sigma, const QString &how) {
        const bool known = layer == m_contourLayer.get()
                || std::any_of(m_externalContourLayers.begin(), m_externalContourLayers.end(),
                               [layer](const ExternalContourLayer &e) { return e.layer.get() == layer; });
        if (!known)
            return;
        if (!(sigma > 0.0)) {
            statusBar()->showMessage(u"The noise could not be measured: type it."_s, 6000);
            return;
        }
        vc::Settings s = layer->settings();
        const bool shown = m_contourPanel && editedContourLayer() == layer;
        // The panel may hold edits not applied yet.
        if (shown)
            s = m_contourPanel->settings();
        s.sigma = sigma;
        if (shown)
            m_contourPanel->setSettings(s);
        const QString problem = layer->setSettings(s);
        if (shown)
            m_contourPanel->setProblem(problem);
        statusBar()->showMessage(u"Noise σ = %1 (%2)"_s.arg(sigma, 0, 'g', 6).arg(how), 8000);
        if (ui->vtk->renderWindow())
            ui->vtk->renderWindow()->Render();
    };

    // The image's own noise is the one Tools > Estimate Noise reports: the
    // backend's sigma-clipped RMS of the whole image, so that 3, 5, 10 sigma
    // match it. Without a backend dataset (or for another file's pixels) it is
    // 1.4826 x the median absolute deviation of what is on screen.
    if (own && !this->remoteDatasetId.isEmpty()) {
        statusBar()->showMessage(u"Estimating the noise of the image…"_s, 0);
        auto *watcher = new QFutureWatcher<BackendImageNoiseResult>(this);
        QObject::connect(watcher, &QFutureWatcherBase::finished, this,
                         [this, watcher, apply]() {
            watcher->deleteLater();
            const BackendImageNoiseResult r = watcher->result();
            statusBar()->clearMessage();
            if (r.valid && r.rms > 0.0) {
                apply(r.rms, u"sigma-clipped RMS of the whole image"_s);
            } else {
                vtkImageData *shown = this->layers
                        ? this->layers->getImageData(this->layers->getMasterIndex())
                        : nullptr;
                apply(shown ? ContourLayer::noiseOf(shown) : 0.0,
                      u"1.4826 × MAD of the pixels shown"_s);
            }
        });
        const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
        const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
        watcher->setFuture(QtConcurrent::run([url, token, session, dataset]() {
            BackendClient client(url, token);
            client.setSessionId(session);
            return client.imageNoise(dataset, QJsonArray());
        }));
        return;
    }
    apply(data ? ContourLayer::noiseOf(data) : 0.0, u"1.4826 × MAD of the pixels"_s);
}

void vtkWindowImage::exportContours()
{
    // A hidden layer may still hold the preview the full image replaced.
    if (m_contourPipelineDirty && m_contoursVisible)
        setupContourPipeline();
    // Every set that is shown goes into the file, each with its own levels,
    // colours and width. The world of this window is the image's pixels
    // (0-based), as the regions'.
    std::vector<vc::LineSource> sources;
    bool tooMany = false;
    std::size_t room = vc::kMaxExportSegments;
    const auto take = [&](ContourLayer *layer) {
        if (!layer || !layer->hasInput() || !layer->visible())
            return;
        bool big = false;
        vc::LineSource source = layer->lineSource(
                [](double x, double y) { return std::array<double, 2>{ x, y }; }, room, &big);
        if (big) {
            tooMany = true;
            return;
        }
        room -= std::min(room, source.segments.size() / 2);
        if (!source.segments.empty())
            sources.push_back(std::move(source));
    };
    if (m_contoursVisible)
        take(m_contourLayer.get());
    for (const auto &ext : std::as_const(m_externalContourLayers))
        take(ext.layer.get());
    if (tooMany) {
        QMessageBox::information(this, u"Export Contours"_s,
                                 u"These contours have more than %1 million segments, too many to "
                                 u"write: raise the lowest level, smooth the image or draw fewer "
                                 u"levels."_s.arg(vc::kMaxExportSegments / 1'000'000));
        return;
    }
    if (sources.empty()) {
        statusBar()->showMessage(u"Show the contours first: there is nothing to export."_s, 5000);
        return;
    }
    const QString frame = ui->actionGalactic->isChecked()
            ? u"galactic"_s
            : (ui->actionEcliptic->isChecked() ? u"ecliptic"_s : u"fk5"_s);
    vc::exportContours(this, std::move(sources),
                       { this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
                         this->remoteDatasetId, this->filepath },
                       frame);
}

void vtkWindowImage::setContoursVisible(bool vis)
{
    // Lazy pipeline rebuild: applyRemoteMasterLayer skips setupContourPipeline
    // on the preview→full swap when contours are invisible, so we have to
    // wire the filter to the current master image data the first time the
    // user actually turns contours on. setupContourPipeline clears the dirty
    // flag, so subsequent toggles are cheap (just SetVisibility + Render).
    if (vis && m_contourPipelineDirty) {
        setupContourPipeline();
    }
    m_contoursVisible = vis;
    if (m_contourLayer)
        m_contourLayer->setVisible(vis);
    // The tool's parameters appear with the tool and leave with it.
    // The panel follows the tools that are on: this one claims it while it is
    // shown (and the tab is revealed, or the settings would appear where nobody
    // is looking), and hands it back to whichever tool is still on when it goes.
    // Contours of other files keep it: their style is edited there too.
    if (vis && m_contourSettingsBlock) {
        // What was just turned on is the image's own: the box stands on it.
        refreshContourTargets(/*standOnImage=*/true);
        claimToolSettings(u"Contours"_s, m_contourSettingsBlock);
    } else {
        refreshContourTargets();
        releaseContourToolIfIdle();
    }
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::dropStaleContourSets()
{
    // A layer that was removed takes its set with it. The layers are told apart
    // by their actors, as rows move.
    QVector<const void *> live;
    if (this->layers)
        for (int row = 0; row < this->layers->rowCount(); ++row)
            live.append(this->layers->getLayerActor(row));
    for (const int at : vc::staleSets(contourSetInfos(), live))
        m_externalContourLayers.remove(at);
}

QVector<vc::SetInfo> vtkWindowImage::contourSetInfos() const
{
    QVector<vc::SetInfo> sets;
    for (const auto &ext : m_externalContourLayers) {
        vc::SetInfo info;
        info.fromLayer = ext.fromLayer;
        info.layerKey = ext.source.GetPointer();
        info.setKey = ext.layer.get();
        info.label = ext.label;
        info.visible = ext.layer && ext.layer->visible();
        sets.append(info);
    }
    return sets;
}

void vtkWindowImage::refreshContourTargets(bool standOnImage)
{
    dropStaleContourSets();
    if (!m_contourTarget)
        return;
    const bool hadTarget = editedContourTarget() != nullptr;
    const vc::Target before = hadTarget ? *editedContourTarget() : vc::Target{};

    QVector<vc::LayerInfo> infos;
    int selectedRow = -1;
    if (this->layers) {
        for (int row = 0; row < this->layers->rowCount(); ++row) {
            vc::LayerInfo info;
            info.key = this->layers->getLayerActor(row);
            info.name = this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
            info.master = row == this->layers->getMasterIndex();
            infos.append(info);
        }
        selectedRow = ui->listLayer ? ui->listLayer->currentIndex().row() : -1;
    }
    m_contourTargets = vc::contourTargets(
            infos, contourSetInfos(), m_contourLayer && m_contourLayer->hasInput(),
            m_contoursVisible);
    int show = vc::targetToShow(m_contourTargets,
                                hadTarget ? vc::targetOfKey(m_contourTargets, before.key) : -1,
                                selectedRow);
    if (standOnImage) {
        for (int i = 0; i < m_contourTargets.size(); ++i)
            if (m_contourTargets.at(i).master)
                show = i;
    }
    {
        const QSignalBlocker b(m_contourTarget);
        m_contourTarget->clear();
        for (const auto &t : std::as_const(m_contourTargets))
            m_contourTarget->addItem(t.label);
        m_contourTarget->setCurrentIndex(show);
    }
    // Nothing to choose from with one image and no other set.
    if (m_contourTargetRow)
        m_contourTargetRow->setVisible(m_contourTargets.size() > 1);
    // The panel is redone only when what it shows may have changed: a layer
    // renamed or toggled must not wipe what is being typed.
    const vc::Target *now = editedContourTarget();
    const bool same = hadTarget && now && now->key == before.key && now->hasSet == before.hasSet
            && now->setIndex == before.setIndex;
    if (!same)
        showEditedContourSet();
    else if (m_contourShowCheck) {
        const QSignalBlocker b(m_contourShowCheck);
        m_contourShowCheck->setChecked(now->visible);
    }
}

void vtkWindowImage::showEditedContourSet()
{
    const vc::Target *t = editedContourTarget();
    ContourLayer *layer = nullptr;
    if (t && !t->master) {
        if (t->setIndex >= 0 && t->setIndex < m_externalContourLayers.size())
            layer = m_externalContourLayers.at(t->setIndex).layer.get();
    } else {
        layer = m_contourLayer.get();   // not made here: the image may have no contours yet
    }
    const bool editable = !t || t->master || layer;
    if (m_contourPanel) {
        m_contourPanel->setEnabled(editable);
        if (layer) {
            m_contourPanel->setSettings(layer->settings());
            m_contourPanel->setProblem(noteOfContourLayer(layer));
        } else {
            // Nothing made yet (or deleted): the settings of the set that was
            // shown before must not be taken over by this one.
            m_contourPanel->setSettings(vc::Settings{});
            m_contourPanel->setProblem(editable ? QString()
                                                : u"No contours from this layer yet: tick Show "
                                                  u"contours to draw them."_s);
        }
    }
    if (m_contourShowCheck) {
        const QSignalBlocker b(m_contourShowCheck);
        m_contourShowCheck->setChecked(t ? t->visible : m_contoursVisible);
    }
    if (m_contourDeleteSet)
        m_contourDeleteSet->setEnabled(t && t->hasSet);
}

void vtkWindowImage::followLayerForContours()
{
    if (!m_contourTarget || !ui->listLayer)
        return;
    const int at = vc::targetOfLayerRow(m_contourTargets, ui->listLayer->currentIndex().row());
    if (at >= 0 && at != m_contourTarget->currentIndex())
        m_contourTarget->setCurrentIndex(at);   // the box's own signal shows its settings
}

void vtkWindowImage::setEditedContoursShown(bool on)
{
    const vc::Target *t = editedContourTarget();
    if (!t)
        return;
    if (t->master) {
        // The image's own contours are the Tools entry's state.
        if (m_actToggleContours)
            m_actToggleContours->setChecked(on);
        else
            setContoursVisible(on);
        return;
    }
    if (!t->hasSet) {
        if (on)
            addLayerContours(t->layerRow);
        else
            showEditedContourSet();
        return;
    }
    if (ContourLayer *layer = editedContourLayer())
        layer->setVisible(on);
    refreshContourTargets();
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::deleteEditedContourSet()
{
    const vc::Target *picked = editedContourTarget();
    if (!picked || !picked->hasSet)
        return;
    const vc::Target t = *picked;
    if (t.master) {
        // The image's own set goes back to what it was before it was first
        // shown: the next time it is turned on it is made again.
        m_contourLayer.reset();
        m_contourBoundsUserSet = false;
        m_contourPipelineDirty = true;
        if (m_actToggleContours)
            m_actToggleContours->setChecked(false);
        else
            setContoursVisible(false);
    } else if (t.setIndex >= 0 && t.setIndex < m_externalContourLayers.size()) {
        m_externalContourLayers.remove(t.setIndex);   // the layer takes its actors off with it
    }
    refreshContourTargets();
    releaseContourToolIfIdle();
    statusBar()->showMessage(u"Deleted the contours of %1."_s.arg(t.name), 4000);
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::releaseContourToolIfIdle()
{
    if (m_contoursVisible || !m_externalContourLayers.isEmpty())
        return;
    releaseToolSettings(u"Contours"_s);
    refreshToolSettingsPanel(/*reveal=*/false);
}

QString vtkWindowImage::noteOfContourLayer(const ContourLayer *layer) const
{
    // What the layer says about its own contours (no levels, a smoothing it
    // cannot convert, a thinned image) comes with every layer, the image's own
    // included: the panel is cleared and refilled each time the pick changes, and
    // used to lose it here.
    QString text = layer ? layer->problem() : QString();
    for (const auto &ext : m_externalContourLayers) {
        if (ext.layer.get() != layer || ext.note.isEmpty())
            continue;
        const QString why = ext.note.left(1).toUpper() + ext.note.mid(1);
        text = text.isEmpty() ? why : why + u"\n"_s + text;
    }
    return text;
}

void vtkWindowImage::addExternalContours()
{
    if (!ui->vtk->renderWindow() || !ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer())
        return;

    // The same picker and the same alignment as Add Image Layer: the file is a
    // backend path, and its contours are drawn where its WCS puts it on this
    // image. They used to be drawn from the raw pixel grid, at the master's
    // pixel (0, 0) and at the other file's pixel scale (issue #500).
    RemoteFileBrowserDialog dialog(this->remoteBackendUrl, this->remoteBackendToken, this);
    dialog.setPurpose(u"Load Contour from FITS"_s);
    dialog.setFileTypes({ visivo::FileType::Fits }, visivo::FileType::Fits, u"image-layer"_s);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QString path = dialog.selectedFilePath();
    if (path.isEmpty())
        return;

    this->showPersistentStatusMessage(
            u"Loading contours of %1..."_s.arg(QFileInfo(path).fileName()));
    auto *watcher = new QFutureWatcher<ImageLayerLoadResult>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, path]() {
        watcher->deleteLater();
        this->statusBar()->clearMessage();
        const ImageLayerLoadResult result = watcher->result();
        if (!result.valid || !result.imageData) {
            QMessageBox::warning(this, u"Contour"_s,
                                 u"No contours from %1:\n%2"_s.arg(
                                         QFileInfo(path).fileName(),
                                         QString::fromStdString(result.errorMessage)));
            return;
        }
        this->applyExternalContours(QFileInfo(path).fileName(), result);
    });
    watcher->setFuture(QtConcurrent::run(
            &vtkWindowImage::loadAlignedLayer, this->layerGoesThroughBackend(path),
            this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId, path,
            this->filepath, false));
}

std::shared_ptr<ContourLayer> vtkWindowImage::makePlacedContourLayer(
        vtkImageData *data, vtkTransform *transform, vc::Settings *settings, QString *note,
        QString *problem)
{
    auto *ren = rendererOf(ui->vtk->renderWindow());
    if (!ren || !data)
        return nullptr;
    auto layer = std::make_shared<ContourLayer>();
    layer->attach(ren);
    if (transform)
        layer->setUserTransform(transform);
    layer->setInputData(data);
    // The image is in master pixels, one of its own pixels being its spacing.
    const double spacing = data->GetSpacing()[0] > 0.0 ? data->GetSpacing()[0] : 1.0;
    layer->setPixelScale(spacing, contourArcsecPerPixel() * spacing);

    // Radio contours are multiples of the noise: start from 3, 5, 10 and 20
    // sigma of this file's pixels (and -3 sigma, dashed, for a radio image), in
    // one colour; the panel changes all of it. Where sigma says nothing about the
    // file (a map that is zero outside its mask, a simulated field) the levels
    // are logarithmic between percentiles of the positive values instead.
    const bool radio = vc::isRadioUnit(this->remoteDatasetBunit)
            || std::isfinite(m_beamMajorDeg);
    vc::Settings s = vc::defaultSettings(ContourLayer::statsOf(data), radio, note);
    *problem = layer->setSettings(s);
    if (!note->isEmpty())
        *problem = note->left(1).toUpper() + note->mid(1)
                + (problem->isEmpty() ? QString() : u"\n"_s + *problem);
    layer->setVisible(true);
    *settings = s;
    return layer;
}

void vtkWindowImage::applyExternalContours(const QString &label,
                                           const ImageLayerLoadResult &result)
{
    if (!result.imageData)
        return;
    // Placed as a layer is: the image in master pixels (its own decimation
    // and the WCS alignment in spacing and origin), turned about its origin.
    vtkImageData *data = result.imageData;
    data->SetSpacing(result.spacing[0], result.spacing[1], result.spacing[2]);
    data->SetOrigin(result.origin[0], result.origin[1], result.origin[2]);

    vtkNew<vtkTransform> transform;
    transform->Translate(result.origin[0], result.origin[1], 0.);
    transform->RotateWXYZ(result.rotationDegrees, 0., 0., 1.);
    transform->Translate(-result.origin[0], -result.origin[1], 0.);
    vc::Settings s;
    QString note, problem;
    auto layer = makePlacedContourLayer(data, transform, &s, &note, &problem);
    if (!layer)
        return;

    ExternalContourLayer set;
    set.label = label;
    set.layer = layer;
    set.data = data;
    set.note = note;
    m_externalContourLayers.append(set);
    // Show the new set's settings, and the panel itself: the file was loaded to
    // be styled.
    refreshContourTargets();
    if (m_contourTarget) {
        const int at = vc::targetOfKey(m_contourTargets, layer.get());
        if (at >= 0)
            m_contourTarget->setCurrentIndex(at);   // shows its settings
        if (m_contourPanel)
            m_contourPanel->setProblem(problem);
    }
    if (m_contourSettingsBlock)
        claimToolSettings(u"Contours"_s, m_contourSettingsBlock);
    if (!problem.isEmpty())
        statusBar()->showMessage(problem, 6000);
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::addLayerContours(int row)
{
    if (!this->layers || row < 0 || row >= this->layers->rowCount())
        return;
    if (row == this->layers->getMasterIndex()) {
        if (m_actToggleContours)
            m_actToggleContours->setChecked(true);
        return;
    }
    vtkImageSlice *actor = this->layers->getLayerActor(row);
    vtkImageData *data = this->layers->getImageData(row);
    if (!actor || !data || vc::setOfLayer(contourSetInfos(), actor) >= 0)
        return;

    // Where the layer is on screen: its image is already in master pixels (spacing
    // and origin, as for a file), and the actor turns it about its corner.
    vtkNew<vtkTransform> transform;
    if (auto *turn = actor->GetUserTransform())
        transform->SetMatrix(turn->GetMatrix());
    vc::Settings s;
    QString note, problem;
    auto layer = makePlacedContourLayer(data, transform, &s, &note, &problem);
    if (!layer)
        return;

    ExternalContourLayer set;
    set.label = this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
    set.source = actor;
    set.fromLayer = true;
    set.layer = layer;
    set.data = data;
    set.note = note;
    m_externalContourLayers.append(set);
    refreshContourTargets();
    // It was started from the box: stay on it, with the starting levels shown.
    if (m_contourTarget) {
        const int at = vc::targetOfKey(m_contourTargets, actor);
        if (at >= 0)
            m_contourTarget->setCurrentIndex(at);
        showEditedContourSet();
        if (m_contourPanel)
            m_contourPanel->setProblem(problem);
    }
    if (m_contourSettingsBlock)
        claimToolSettings(u"Contours"_s, m_contourSettingsBlock);
    if (!problem.isEmpty())
        statusBar()->showMessage(problem, 6000);
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::overlayExternalContourData(const QString &label, vtkImageData *data)
{
    if (!data || data->GetNumberOfPoints() == 0) return;
    auto *ren = rendererOf(ui->vtk->renderWindow());
    if (!ren) return;

    double range[2];
    data->GetScalarRange(range);
    if (range[1] <= range[0]) return;

    // Eight levels between a tenth and nine tenths of the range, in green: the
    // cube's current slice, which is on its own grid and so is not aligned.
    vc::Settings s;
    s.levelMode = vc::LevelMode::Count;
    s.count = 8;
    s.lower = range[0] + (range[1] - range[0]) * 0.1;
    s.upper = range[0] + (range[1] - range[0]) * 0.9;
    s.colourMode = vc::ColourMode::Single;
    s.colour = u"#33ff66"_s;
    auto layer = std::make_shared<ContourLayer>();
    layer->attach(ren);
    layer->setInputData(data);
    layer->setPixelScale(1.0, contourArcsecPerPixel());
    layer->setSettings(s);
    layer->setVisible(true);

    ExternalContourLayer set;
    set.label = label;
    set.layer = layer;
    set.data = data;
    m_externalContourLayers.append(set);
    refreshContourTargets();
    statusBar()->showMessage(
            QStringLiteral("Contour overlay from cube: %1").arg(label), 3000);
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::clearAllContours()
{
    m_externalContourLayers.clear();   // the layers take their actors off with them
    refreshContourTargets();
    // Through the action, so the Tools entry and the left dock's checkbox both
    // follow; calling setContoursVisible() directly left them showing "on".
    if (m_actToggleContours)
        m_actToggleContours->setChecked(false);
    else
        setContoursVisible(false);
    // With the own contours already off nothing was toggled, and the settings
    // of the files just cleared would stay in the Parameters tab.
    if (!m_contoursVisible) {
        releaseToolSettings(u"Contours"_s);
        refreshToolSettingsPanel(/*reveal=*/false);
    }
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}
