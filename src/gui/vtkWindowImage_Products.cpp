// vtkWindowImage_Products.cpp
// Session Data for the 2-D image viewer: registering what its tools produce,
// and putting it back on screen when the user opens the row.
//
// The cube viewer has had this since Design 1d (see vtkWindowCube's
// registerAnalysisProduct and the "What a tool must leave behind" section of
// docs/technical/architecture-note.md). This window had the same dock and the same owner
// scope, and registered nothing at all, so its tools behaved like the cube's
// tools did before that work: the result lived in a floating window, and closing
// it was the end of it.
//
// The three kinds of product here mirror the cube's, minus the pane-mounted one
// (this window has a single view, so a derived MAP is a layer rather than a
// pane):
//
//   a LAYER      — a derived map added to this window (polarisation, spectral
//                  index, Faraday RM). Activation selects that layer.
//   a FILE       — an artefact on disk (publication figure, workspace export).
//                  Activation opens it; the row menu copies its path.
//   a MEASUREMENT— numbers (region statistics, image quality, cross-match).
//                  Activation replays the result window from its record.

#include "vtkWindowImage.h"
#include "CatalogueOverlayPolicy.h"
#include "app/BackendClient.h"
#include "app/DatasetName.h"
#include "app/PhysicalUnits.h"
#include "ImageFitController.h"
#include "ui_vtkWindowImage.h"

#include "LayerListModel.h"   // src/, not src/gui/
#include <QDockWidget>
#include "ProductOrigin.h"
#include "RegionMeasure.h"
#include "ProductRegistry.h"
#include "ProductShownWatch.h"
#include "ResultPlotRow.h"
#include "ResultPlotRowModel.h"
#include "SessionDataTree.h"
#include "ToolResultDialog.h"
#include "ToolResultRecord.h"
#include "WorkspaceChrome.h"

#include <QAbstractItemModel>
#include <QListView>
#include <vtkRenderWindow.h>

#include <QClipboard>
#include <QDesktopServices>
#include <QFileInfo>
#include <QApplication>
#include <QInputDialog>
#include <QMessageBox>
#include <QtConcurrent/QtConcurrent>
#include "LayerSourceChoice.h"
#include <optional>
#include <QGuiApplication>
#include <QMenu>
#include <QTimer>
#include <QUrl>
#include <vtkImageData.h>
#include "ProfileWidget.h"
#include "PublicationFigureDialog.h"
#include "LteParamBlock.h"
#include "LteResultView.h"
#include "ToolRowText.h"
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include "ColorMaps.h"
#include "RegionModel.h"
#include "app/LteCoRequest.h"

using namespace Qt::StringLiterals;


namespace {
/// Select a layer row in the layer list, which is this window's way of saying
/// "look at this map". Bounds-checked: a product outlives the layer it made if
/// the user removes that layer.
void selectLayer(QListView *list, QAbstractItemModel *model, int index)
{
    if (!list || !model || index < 0 || index >= model->rowCount())
        return;
    list->setCurrentIndex(model->index(index, 0));
}
}   // namespace

QString vtkWindowImage::scopedProductId(const QString &stem) const
{
    return u"%1@%2#%3"_s.arg(stem, this->filepath, this->m_windowScope);
}

QString vtkWindowImage::registerAnalysisProduct(const QString &kind, const QString &label,
                                                const QVariantMap &params,
                                                const QString &stableId,
                                                const QVariantMap &resultView,
                                                int layerIndex,
                                                const QVariantMap &origin,
                                                const QList<ReplayStep> &replay,
                                                int regionId)
{
    AnalysisProduct p;
    p.productId = stableId;
    p.parentKey = this->filepath;
    p.parentLabel = visivo::datasetDisplayName(this->filepath);
    p.kind = kind;
    p.label = label;
    p.renderer = QString();   // single-view window: nothing mounts in a pane
    p.params = params;
    p.resultView = resultView;
    p.origin = origin;
    p.replay = replay;
    p.regionId = regionId;
    p.sourceDatasetId = this->remoteDatasetId;
    p.sessionId = this->remoteSessionId;
    p.ownerId = this->m_windowScope;
    const QString id = ProductRegistry::instance().registerProduct(std::move(p));
    if (layerIndex >= 0) {
        m_productLayer.insert(id, layerIndex);
        // The identity of the layer itself: two runs of one tool give two
        // layers with one name, so a name alone would find the older one.
        if (this->layers)
            if (vtkImageSlice *actor = this->layers->getLayerActor(layerIndex))
                m_productLayerActor.insert(id, actor);
        // The row number is not a layer identity: the list is drag-reorderable
        // (LayerListModel::dropMimeData), so remember the NAME as well and
        // resolve through it first when the product is opened.
        if (this->layers && layerIndex < this->layers->rowCount()) {
            const QString name =
                    this->layers->data(this->layers->index(layerIndex, 0), Qt::DisplayRole)
                            .toString();
            if (!name.isEmpty())
                m_productLayerName.insert(id, name);
        }
    }

    if (this->m_workspaceChrome) {
        this->m_workspaceChrome->selectSessionProduct(id);
        // Count only THIS window's products: the registry is session-wide and a
        // sibling window on the same file shares parentKey but not ownerId.
        int mine = 0;
        for (const AnalysisProduct &ap :
             ProductRegistry::instance().productsFor(this->filepath))
            if (ap.ownerId == this->m_windowScope && ap.regionId < 0)   // a region's measurement has no row
                ++mine;
        this->m_workspaceChrome->setSessionRailCount(mine);
    }
    // The region's row carries the summary of what was just measured on it.
    if (regionId >= 0) {
        this->refreshRegionSession();
        this->updateRegionReadout();   // a region cleared and measured again gets its box back
    }
    this->refreshProductChecks();
    return id;
}

std::optional<bool> vtkWindowImage::productShown(const AnalysisProduct &p) const
{
    const QString &id = p.productId;
    // A measurement is carried by its region's row; a layer by the layer list.
    if (p.regionId >= 0 || this->productLayerRow(id) >= 0)
        return std::nullopt;
    // A result that is a tab of the Results row (LTE, a fit table, ...): the box says whether it is open.
    if (m_resultTabs.owns(id))
        return m_resultTabs.shown(id);
    const auto plotOpen = [this](const QString &key) {
        return m_plotRow && m_plotRow->plotForKey(key) != nullptr;
    };
    if (m_powerSpectra.contains(id))
        return plotOpen(u"power-spectrum:"_s + id);
    if (m_extractedSpectra.contains(id))
        return plotOpen(u"spectrum:"_s + id);
    if (m_skeletonMasks.contains(id))
        return m_skeletonShownProduct == id && m_skeletonActor && m_skeletonActor->GetVisibility();
    if (p.window)
        return p.window->isVisible();
    // The numbers of a measurement, in the window they were shown in: a fit has
    // its own table, a file or a figure is opened by the desktop.
    if ((m_imageFit && m_imageFit->ownsProduct(id)) || p.resultView.isEmpty()
        || !p.params.value(u"Output path"_s).toString().isEmpty())
        return std::nullopt;
    return this->recordedResultTab(id) != nullptr;
}

void vtkWindowImage::setProductShown(const QString &productId, bool shown)
{
    const AnalysisProduct p = ProductRegistry::instance().product(productId);
    if (p.productId.isEmpty())
        return;
    if (shown) {
        if (m_resultTabs.owns(productId)) {
            m_resultTabs.show(productId);
        } else if (p.window) {
            p.window->show();
            p.window->raise();
        } else
            this->openProduct(productId);   // what a double-click does
    } else {
        m_resultTabs.hide(productId);
        // Put away, not deleted: the curves, the mask and the numbers stay with the
        // product, and Remove is what frees them.
        // A plot is parked, not closed: its zoom and fits come back with it.
        if (m_plotRow) {
            m_plotRow->parkKey(u"spectrum:"_s + productId);
            m_plotRow->parkKey(u"power-spectrum:"_s + productId);
        }
        if (m_skeletonShownProduct == productId)
            this->clearSkeletonOverlay();
        if (p.window)
            p.window->close();
        this->closeRecordedResult(productId);
    }
    this->refreshProductChecks();
}

void vtkWindowImage::refreshProductChecks()
{
    // One walk of the tree however many products registered or windows changed in
    // this turn of the event loop.
    if (m_productChecksQueued)
        return;
    m_productChecksQueued = true;
    const QPointer<vtkWindowImage> self(this);
    QTimer::singleShot(0, this, [self]() {
        if (!self)
            return;
        self->m_productChecksQueued = false;
        self->applyProductChecks();
    });
}

void vtkWindowImage::applyProductChecks()
{
    SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree() : nullptr;
    if (!tree)
        return;
    const QPointer<vtkWindowImage> self(this);
    tree->syncProductChecks([this, self](const AnalysisProduct &p) {
        // A window the user closes with its own X must clear the box too (a result is a tab of
        // the row: the row says when one closes).
        visivo::watchShown(p.window.data(), [self]() {
            if (self)
                self->refreshProductChecks();
        });
        return this->productShown(p);
    });
}

int vtkWindowImage::productLayerRow(const QString &productId) const
{
    const auto byIndex = m_productLayer.constFind(productId);
    if (byIndex == m_productLayer.cend())
        return -1;
    // The layer's own actor decides: it follows reorders and renames, and two
    // layers of one name stay apart. A freed actor means the layer is gone.
    const auto byActor = m_productLayerActor.constFind(productId);
    if (byActor != m_productLayerActor.cend()) {
        return this->layerRowOfActor(byActor.value().GetPointer());
    }
    // No actor was known: names, as a reorder moves the layer, not its name.
    // Fall back to the recorded row when the layer was never named or the name
    // is gone.
    const QString name = m_productLayerName.value(productId);
    if (!name.isEmpty() && this->layers) {
        for (int r = 0; r < this->layers->rowCount(); ++r) {
            if (this->layers->data(this->layers->index(r, 0), Qt::DisplayRole).toString() == name)
                return r;
        }
    }
    const int row = byIndex.value();
    return (this->layers && row < this->layers->rowCount()) ? row : -1;
}

void vtkWindowImage::showRecordedResult(const QString &productId, const QVariantMap &record)
{
    // One tab per product, found again by its key: removing the product closes it
    // (vtkWindowImage_SessionRemoval.cpp). Replace, don't raise: a second run of the same tool
    // overwrites the registry entry under the same id, so an open tab can be showing the
    // previous numbers - and applyRecord() APPENDS sections, so refreshing it in place would
    // stack the two results instead. The row replaces the tab of the same key.
    const QString label = ProductRegistry::instance().product(productId).label;
    auto *dlg = new ToolResultDialog(this);
    dlg->applyRecord(record);
    this->addResultPlot(dlg, visivo::resultTabTitle(record, label),
                        visivo::resultrow::resultKey(productId));
    this->refreshProductChecks();
}

QWidget *vtkWindowImage::recordedResultTab(const QString &productId) const
{
    return m_plotRow ? m_plotRow->plotForKey(visivo::resultrow::resultKey(productId)) : nullptr;
}

void vtkWindowImage::closeRecordedResult(const QString &productId)
{
    if (m_plotRow)
        m_plotRow->closeKey(visivo::resultrow::resultKey(productId));
}

void vtkWindowImage::openProduct(const QString &productId)
{
    const AnalysisProduct p = ProductRegistry::instance().product(productId);

    // A result that is a tab of the Results row: select it, bring it back, or build it again.
    if (m_resultTabs.owns(productId)) {
        m_resultTabs.show(productId);
        return;
    }
    // A plot put away with its box comes back as it was (#883).
    if (m_plotRow && (m_plotRow->restoreKey(u"spectrum:"_s + productId)
                      || m_plotRow->restoreKey(u"power-spectrum:"_s + productId)))
        return;

    // A LAYER: select it, which is what "open" means for a map in a window that
    // shows one view.
    const int layerRow = this->productLayerRow(productId);
    if (layerRow >= 0) {
        selectLayer(ui->listLayer, this->layers, layerRow);
        return;
    }
    // A publication figure: its dialog again, with the options it was made with.
    // The file itself is in the row's menu ("Open the File").
    if (p.kind == u"figure"_s && m_figureOptions.contains(productId)) {
        this->reopenPublicationFigure(productId);
        return;
    }
    // A FILE: hand it to the desktop.
    const QString path = p.params.value(u"Output path"_s).toString();
    if (!path.isEmpty() && QFileInfo::exists(path)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        return;
    }
    // A MEASUREMENT: put the geometry back on screen first — the numbers say
    // what was measured, the overlay says where, and a row that only reopens a
    // table leaves the second half unanswered (user report).
    if (this->restoreProductOrigin(p.origin)) {
        const QString where = visivo::describeOrigin(p.origin);
        if (!where.isEmpty())
            this->statusBar()->showMessage(u"Showing %1"_s.arg(where), 6000);
    }
    // A power spectrum or a skeleton: the plot, or the overlay, again.
    if (this->openMapTextureProduct(productId))
        return;
    // A component fit: its table, and its ellipses on the image again.
    if (m_imageFit && m_imageFit->openProduct(productId))
        return;
    // A SPECTRUM this window extracted: replot the curve. The record alone would
    // give the summary of a measurement whose point is its shape.
    if (const auto curve = m_extractedSpectra.constFind(productId);
        curve != m_extractedSpectra.cend()) {
        auto *plot = new ProfileWidget(this);
        plot->setAttribute(Qt::WA_DeleteOnClose);
        plot->setWindowTitle(u"Extracted Spectrum"_s);
        plot->setUsageMode(ProfileWidget::UsageMode::RegionStatic, p.label);
        plot->setupSpectrumPlot(this->remoteOverlayAxisTitle(1),
                                m_extractedSpectrumYLabels.value(productId, u"Mean value"_s));
        plot->updateSpectrumPlot(curve->first, curve->second, p.label, /*live=*/false);
        this->addResultPlot(plot, p.label.isEmpty() ? u"Extracted spectrum"_s : p.label,
                            u"spectrum:"_s + productId);
        return;
    }
    // A region's statistics: its tab of the row again (#883).
    if (!p.resultView.isEmpty() && p.regionId >= 0 && p.kind == u"region"_s
        && visivo::measure::isRegionAnalysisRecord(p.resultView)) {
        this->showRegionStatistics(p.regionId, p.label, p.resultView);
        return;
    }
    if (!p.resultView.isEmpty()) {
        this->showRecordedResult(productId, p.resultView);
        return;
    }
    this->statusBar()->showMessage(
            p.label.isEmpty() ? u"This product recorded nothing to reopen."_s
                              : u"“%1” recorded nothing to reopen."_s.arg(p.label),
            5000);
}

void vtkWindowImage::showSessionRowContextMenu(const QString &viewTag, const QString &productId,
                                               const QPoint &globalPos)
{
    Q_UNUSED(viewTag);
    if (productId.isEmpty())
        return;
    const AnalysisProduct p = ProductRegistry::instance().product(productId);
    QMenu menu(this);
    menu.setToolTipsVisible(true);

    const int layerRow = this->productLayerRow(productId);
    const QString path = p.params.value(u"Output path"_s).toString();
    if (layerRow >= 0) {
        QObject::connect(menu.addAction(u"Select This Layer"_s), &QAction::triggered, this,
                         [this, productId]() {
                             // Resolved again on click: the list may have been
                             // reordered since the menu was built.
                             const int row = this->productLayerRow(productId);
                             if (row >= 0)
                                 selectLayer(ui->listLayer, this->layers, row);
                         });
    } else if (!path.isEmpty()) {
        if (p.kind == u"figure"_s && m_figureOptions.contains(productId))
            QObject::connect(menu.addAction(u"Edit and Render Again…"_s), &QAction::triggered, this,
                             [this, productId]() { this->reopenPublicationFigure(productId); });
        QAction *open = menu.addAction(u"Open the File"_s);
        open->setEnabled(QFileInfo::exists(path));
        QObject::connect(open, &QAction::triggered, this, [path]() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        });
        QObject::connect(menu.addAction(u"Copy File Path"_s), &QAction::triggered, this,
                         [path]() { QGuiApplication::clipboard()->setText(path); });
    } else if (m_resultTabs.owns(productId)) {
        // A tab of the Results row (LTE, a fit table, a SED with its fits).
        QObject::connect(menu.addAction(u"Show"_s), &QAction::triggered, this,
                         [this, productId]() { m_resultTabs.show(productId); });
    } else if (p.window) {
        QObject::connect(menu.addAction(u"Show"_s), &QAction::triggered, this,
                         [w = p.window]() {
                             if (w) {
                                 w->show();
                                 w->raise();
                                 w->activateWindow();
                             }
                         });
    } else if (!p.resultView.isEmpty()) {
        QObject::connect(menu.addAction(u"Show the Numbers Again"_s), &QAction::triggered, this,
                         [this, productId]() { this->openProduct(productId); });
    }
    this->appendSessionRemoveAction(menu, productId);
    if (menu.isEmpty())
        return;
    menu.exec(globalPos);
}

void vtkWindowImage::recordPublicationFigure(const QString &outputPath, const QVariantMap &options,
                                             const QString &source, const QString &sourceId)
{
    // A FILE product: the row opens the PNG, and its menu copies the path. The
    // figure used to be announced in a message box and nowhere else.
    QVariantMap params;
    params.insert(u"Output path"_s, outputPath);
    params.insert(u"Format"_s, u"%1 (matplotlib, rendered on the backend)"_s.arg(
            QFileInfo(outputPath).suffix().toUpper()));
    params.insert(u"Storage"_s, u"Workspace Exports"_s);
    // Which image the figure is of (#892): the layer's name, or the blend.
    if (!source.isEmpty())
        params.insert(u"Drawn from"_s, source);
    const QString id = this->scopedProductId(u"pubfig"_s);
    if (!options.isEmpty() || !source.isEmpty()) {
        // Kept with the options so that the row opens the dialog on the same image.
        QVariantMap kept = options;
        if (!source.isEmpty())
            kept.insert(u"source layer"_s, source);
        if (!sourceId.isEmpty())
            kept.insert(u"source id"_s, sourceId);
        m_figureOptions.insert(id, kept);
    }
    this->registerAnalysisProduct(u"figure"_s,
                                  u"Publication figure: %1"_s.arg(QFileInfo(outputPath).fileName()),
                                  params, id);
}

void vtkWindowImage::reopenPublicationFigure(const QString &productId)
{
    const auto stored = m_figureOptions.constFind(productId);
    if (stored == m_figureOptions.cend())
        return;
    // The dialog is MainWindow's (it owns the backend calls and the file sheet): ask
    // for it as the menu does, with the options of the row for the one asked-for
    // context. publicationFigureContext() reads the member while the signal runs.
    m_figureReopen = stored.value();
    m_figureReopenFallback = false;
    emit this->publicationFigureRequested();
    m_figureReopen.clear();
    m_figureReopenFallback = false;
}

namespace {
/// The colours the window draws its map with, as @p n RGB rows in 0..1 (lowest value
/// first) for a figure to draw exactly. The map is read by its name from the registry,
/// freshly, not from the window's table: under a square-root, square or power stretch
/// the window resamples the table's entries through the stretch, and the figure applies
/// the stretch itself, which would be done twice. A table with no registry name is read
/// as it is when the window's scale does not bake a stretch into it (linear, log), and
/// not sent otherwise (the figure then offers what it can set by name).
QJsonArray windowColourTable(vtkLookupTable *lut, LutScale::Mode mode, std::size_t n = 256)
{
    vtkNew<vtkLookupTable> plain;
    const std::string name = lut->GetObjectName();
    if (!name.empty())
        ColorMaps::SetColorMap(plain, name);
    vtkLookupTable *source = nullptr;
    if (!plain->GetObjectName().empty())
        source = plain;
    else if (mode == LutScale::Mode::Linear || mode == LutScale::Mode::Log)
        source = lut;
    QJsonArray rows;
    const vtkIdType entries = source ? source->GetNumberOfTableValues() : 0;
    if (entries < 2)
        return rows;
    for (std::size_t i = 0; i < n; ++i) {
        const auto k = static_cast<vtkIdType>(std::llround(static_cast<double>(i)
                                                           * static_cast<double>(entries - 1)
                                                           / static_cast<double>(n - 1)));
        double rgba[4];
        source->GetTableValue(k, rgba);
        rows.append(QJsonArray{ rgba[0], rgba[1], rgba[2] });
    }
    return rows;
}
}   // namespace

std::optional<vtkWindowImage::FigureChoice> vtkWindowImage::askFigureSource()
{
    if (!this->layers)
        return std::nullopt;
    namespace ls = visivo::layersource;
    const int master = this->layers->getMasterIndex();
    QStringList names, ids;
    QList<bool> drawable;
    bool leftOutCube = false;
    for (int row = 0; row < this->layers->rowCount(); ++row) {
        names << this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
        ids << (row == master ? this->filepath : this->layers->layerFilepath(row));
        // A layer is drawn from its own file; one made in the window has none. A layer
        // read from a cube shows one plane of it, and the figure would draw the cube's
        // first plane of the backend, not that one.
        const bool cube = this->layerIsCube(row);
        leftOutCube = leftOutCube || cube;
        drawable << (row == master || (!this->layers->layerFilepath(row).isEmpty() && !cube));
    }
    const auto composite = this->rgbCompositeForFigure();
    const auto entries = ls::figureSources(
            names, ids, drawable, composite ? static_cast<int>(composite->channels.size()) : 0);
    const auto choice = [&](const ls::FigureSourceEntry &e) {
        return FigureChoice{ e.row, e.blend() ? composite : nullptr };
    };
    if (entries.isEmpty())
        return FigureChoice{ master, nullptr };

    const int preselected = ls::defaultFigureSource(entries, this->currentLayerIndex(),
                                                    composite != nullptr);
    // Opened again from a figure row: the image it was made of, found by its file. No
    // question: the row is the answer. When that image is no longer there (the layer was
    // removed, the blend is off) the usual default is drawn, and the colours the row
    // stored are not carried over to it (publicationFigureContext).
    if (!m_figureReopen.isEmpty()) {
        const int found = ls::findFigureSource(
                entries, m_figureReopen.value(u"source id"_s).toString());
        m_figureReopenFallback = found < 0;
        if (found < 0)
            this->statusBar()->showMessage(
                    u"The image this figure was drawn from is no longer in the window: "
                    u"showing the selected layer with its own colours."_s, 8000);
        return choice(entries.at(found < 0 ? preselected : found));
    }
    if (entries.size() == 1)
        return choice(entries.first());

    // Numbered, as Save FITS As does: two layers can share a name.
    QStringList items;
    for (qsizetype i = 0; i < entries.size(); ++i)
        items << u"%1: %2"_s.arg(i + 1).arg(entries.at(i).label);
    QString prompt = u"Draw this layer:"_s;
    if (leftOutCube)
        prompt += u"\n(A layer read from a cube shows one plane of it and is not offered.)"_s;
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, u"Publication Figure"_s, prompt, items,
                                                 preselected, /*editable=*/false, &ok);
    if (!ok)
        return std::nullopt;
    return choice(entries.at(std::max<qsizetype>(0, items.indexOf(chosen))));
}

visivo::figure::Context vtkWindowImage::publicationFigureContext(std::optional<FigureChoice> source)
{
    namespace vf = visivo::figure;
    vf::Context ctx;
    ctx.overlays = std::make_shared<vf::Overlays>();
    const int master = this->layers ? this->layers->getMasterIndex() : -1;
    // The layer the figure is of: the window's own image unless another was asked for.
    // A negative source is the blend, which is drawn over the window's own dataset.
    const bool blend = source && source->row < 0;
    const int row = (source && source->row >= 0) ? source->row : master;
    const bool other = this->layers && row != master && row >= 0 && row < this->layers->rowCount();
    ctx.fileStem = QFileInfo(other ? this->layers->layerFilepath(row) : this->filepath)
                           .completeBaseName() + u"_figure"_s;
    if (source) {
        ctx.sourceId = blend ? visivo::layersource::blendFigureId()
                             : (row == master ? this->filepath : this->layers->layerFilepath(row));
        if (blend) {
            ctx.sourceLabel = u"Blend of %1 layers"_s.arg(
                    source->blend ? static_cast<int>(source->blend->channels.size()) : 0);
        } else {
            ctx.sourceLabel = this->layers->data(this->layers->index(row, 0), Qt::DisplayRole)
                                      .toString();
        }
    }
    vf::Options &o = ctx.defaults;
    if (other) {
        // A layer that is not the base image is not a dataset of the backend session: it
        // is opened for the figure, and closed again when the figure is done with
        // (Context::keepAlive). Its values are in its own file's unit, not in the one
        // the window shows the base image in; the unit it is shown in is its own choice
        // (Show as on that layer), applied below with the colour range that is in it (#915).
        const QString layerPath = this->layers->layerFilepath(row);
        const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
        const QString session = this->remoteSessionId;
        BackendClient client(url, token);
        if (!session.isEmpty())
            client.setSessionId(session);
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const auto opened = client.openDataset(layerPath);
        QApplication::restoreOverrideCursor();
        if (!opened.valid || opened.datasetId.isEmpty()) {
            QMessageBox::warning(this, u"Publication Figure"_s,
                                 opened.error.isEmpty()
                                         ? u"The backend could not open %1."_s.arg(ctx.sourceLabel)
                                         : opened.error);
            ctx.cancelled = true;
            return ctx;
        }
        ctx.datasetId = opened.datasetId;
        const QString id = opened.datasetId;
        ctx.keepAlive = std::shared_ptr<void>(new int(0), [url, token, session, id](void *p) {
            delete static_cast<int *>(p);
            // The backend keeps nothing of it once the figure is made. Off the GUI thread:
            // the last copy can go with a window.
            (void)QtConcurrent::run([url, token, session, id]() {
                BackendClient c(url, token);
                if (!session.isEmpty())
                    c.setSessionId(session);
                QString ignored;
                c.closeDataset(id, ignored);
            });
        });
    }
    // The unit the window shows the layer in: the colour range read below is in it, so the
    // backend is told the factor and the name and draws and labels the figure in that unit
    // (#856). The base image follows the dataset's choice, another layer its own (#915).
    vf::drawInShownUnit(o,
                        vf::shownScaleOfFigureLayer(
                                !other, BackendClient::displayValueScale(this->remoteDatasetId),
                                other ? this->layers->valueUnit(row).scale : 1.0),
                        other ? this->layerShownUnit(row) : this->shownBunit());

    // The colours as the window shows them: the map's name, and its table, which the
    // dialog sends when the backend draws that map only approximately by name.
    // The layer the figure draws: its own colours, range and stretch are the ones to send.
    if (row >= 0 && this->layers && row < this->layers->rowCount()) {
        if (auto *lut = this->layers->getLookupTable(row)) {
            ctx.windowColourMap = QString::fromStdString(lut->GetObjectName());
            ctx.windowLut = windowColourTable(lut, this->layers->scaleMode(row));
            const double *r = lut->GetTableRange();
            if (r && std::isfinite(r[0]) && std::isfinite(r[1]) && r[0] < r[1]) {
                o.useRange = true;
                o.vmin = r[0];
                o.vmax = r[1];
            }
        }
        const LutScale::Mode mode = this->layers->scaleMode(row);
        o.stretch = QString::fromLatin1(LutScale::figureName(mode));
        if (mode == LutScale::Mode::Power)
            o.gamma = this->layers->scaleGamma(row);
    }
    o.frame = vf::frameForWindow(ui->actionGalactic->isChecked(), ui->actionEcliptic->isChecked());
    // Blended layers (the RGB composite): the figure draws that picture, with one bar
    // per channel beside it, not the master layer's single colour map. Only when the blend
    // is what was asked for (no choice made = as before: the blend when it is on).
    if (!source)
        ctx.rgb = this->rgbCompositeForFigure();
    else if (blend)
        ctx.rgb = source->blend;

    // Over the image. The lines of a contour layer are taken here, on the GUI
    // thread, as the export does; they are joined later, off it.
    constexpr std::size_t kMaxFigureSegments = 1'000'000;
    const auto identity = [](double x, double y) { return std::array<double, 2>{ x, y }; };
    bool tooMany = false;
    const auto take = [&](ContourLayer *layer) {
        if (!layer || !layer->hasInput() || !layer->visible())
            return;
        bool big = false;
        auto src = layer->lineSource(identity, kMaxFigureSegments, &big);
        if (big)
            tooMany = true;
        else if (!src.segments.empty())
            ctx.overlays->contourSources.push_back(std::move(src));
    };
    if (m_contoursVisible)
        take(m_contourLayer.get());
    for (const auto &ext : std::as_const(m_externalContourLayers))
        take(ext.layer.get());
    if (tooMany)
        statusBar()->showMessage(u"Some contours have too many segments for a figure and are "
                                 u"left out: raise the lowest level or smooth the image."_s, 8000);
    ctx.overlays->regions = vf::regionRegions(m_regions.regions());
    std::vector<vf::Note> notes;
    // What the image shows: the Annotations switch of the Overlays block and the row's tick.
    for (const auto &a : m_annotations)
        if (a.visible && m_annotationsVisible)
            notes.push_back({ a.type == Annotation::Arrow, a.text, a.worldX, a.worldY,
                              a.arrowEndX, a.arrowEndY, a.style });
    // The zoom the window shows them at, so the figure keeps their share of the picture.
    const double dpr = ui->vtk ? ui->vtk->devicePixelRatioF() : 1.0;
    ctx.overlays->annotations = vf::noteRegions(notes, this->worldPerDisplayPixelOr(0.0) * dpr, dpr);
    // Every catalogue overlay that is shown (#889), in its own colour. The backend draws a
    // limited number of vertices: past it the budget is shared out so that every overlay
    // still appears (a small one whole, the large ones thinned evenly).
    {
        constexpr std::size_t kMaxFigureVertices = 2'500'000;   // the backend refuses 3 million
        struct Drawn
        {
            const CatalogueOverlayLayer *layer;
            std::vector<std::size_t> polylines;   // the outlines of it that are on the image
        };
        std::vector<Drawn> drawn;
        std::vector<std::vector<std::size_t>> sizes;
        for (const auto &layer : m_catalogueLayers) {
            if (!layer->visible)
                continue;
            Drawn d{ layer.get(), {} };
            std::vector<std::size_t> vertexCounts;
            // A band toggled off, or a source the user hid (#950), is not drawn.
            const std::vector<char> shown = visivo::overlays::shownPolylines(
                    layer->sourceFirstPolyline, layer->sourcePolylineCount, layer->polylineBand,
                    layer->hiddenBands, layer->hiddenEntries, layer->polylines.size());
            for (std::size_t p = 0; p < layer->polylines.size(); ++p) {
                if (!shown[p])
                    continue;
                d.polylines.push_back(p);
                vertexCounts.push_back(layer->polylines[p].size());
            }
            drawn.push_back(std::move(d));
            sizes.push_back(std::move(vertexCounts));
        }
        const auto keep = vf::thinForBudget(sizes, kMaxFigureVertices);
        std::vector<vf::CataloguePolyline> outlines;
        QStringList thinned;
        for (std::size_t l = 0; l < drawn.size(); ++l) {
            const CatalogueOverlayLayer &layer = *drawn[l].layer;
            bool thinnedHere = false;
            for (std::size_t k = 0; k < drawn[l].polylines.size(); ++k) {
                if (!keep[l][k]) {
                    thinnedHere = true;
                    continue;
                }
                const std::size_t p = drawn[l].polylines[k];
                QString colour = layer.effectiveColour().name();
                if (layer.perBand() && p < layer.polylineColors.size()) {
                    const auto &c = layer.polylineColors[p];
                    colour = QColor(c[0], c[1], c[2]).name();
                }
                outlines.push_back({ layer.polylines[p], colour });
            }
            if (thinnedHere)
                thinned << layer.name;
        }
        ctx.overlays->catalogues = vf::catalogueRegions(outlines);
        if (!thinned.isEmpty()) {
            ctx.overlays->cataloguesNote =
                    u"Too many sources for one figure: %1 drawn with every n-th outline."_s.arg(
                            thinned.join(u", "_s));
            statusBar()->showMessage(ctx.overlays->cataloguesNote, 8000);
        }
    }
    // Contours, regions and annotations are in the pixels of the base image. Another layer
    // has a grid of its own, so they would land in the wrong place on it: they are left
    // out, and the dialog says so.
    if (other) {
        ctx.overlays = std::make_shared<vf::Overlays>();
        ctx.sourceNote = u"The window's contours, regions, annotations and catalogues are "
                         u"drawn on the base image only."_s;
    }
    o.catalogues = !ctx.overlays->catalogues.isEmpty();
    o.contours = ctx.overlays->hasContours();
    o.regions = !ctx.overlays->regions.isEmpty();
    o.annotations = !ctx.overlays->annotations.isEmpty();
    // Opened from a figure row: its options, on what the window has now (the window's
    // own colours and what it can draw over the image are read again above).
    if (!m_figureReopen.isEmpty()) {
        vf::Options back = vf::optionsFromMap(m_figureReopen, o);
        back.contours = back.contours && o.contours;
        back.regions = back.regions && o.regions;
        back.annotations = back.annotations && o.annotations;
        back.catalogues = back.catalogues && o.catalogues;
        if (m_figureReopenFallback) {
            // Another image than the row was made of: its range and colours do not fit it.
            back.cmap = o.cmap;
            back.stretch = o.stretch;
            back.gamma = o.gamma;
            back.useRange = o.useRange;
            back.vmin = o.vmin;
            back.vmax = o.vmax;
            back.percent = o.percent;
            back.valueScale = o.valueScale;
            back.valueUnit = o.valueUnit;
            back.colorbarLabel = o.colorbarLabel;
        }
        o = back;
    }
    return ctx;
}

void vtkWindowImage::recordImageQuality(const QVariantMap &metrics)
{
    // A MEASUREMENT: the numbers go to Provenance, and the row replays the
    // window they were shown in. The order is the one the tool reports them in,
    // not the map's alphabetical one.
    static const QStringList kOrder{
        u"total_pixels"_s, u"blanked_fraction"_s, u"zero_fraction"_s,
        u"negative_fraction"_s, u"min"_s, u"max"_s, u"mean"_s, u"median"_s,
        u"robust_std"_s, u"dynamic_range"_s, u"striping_metric"_s, u"negative_bowl"_s };
    QList<QPair<QString, QString>> rows;
    QVariantMap params;
    // The brightnesses arrive in the unit the window shows (BackendClient::imageQuality)
    // and are written with its name; the fractions and ratios have none.
    const QString unit = this->shownBunit();
    const QStringList &brightness = visivo::units::imageQualityBrightnessKeys();
    for (const QString &k : kOrder) {
        if (!metrics.contains(k))
            continue;
        const QString v = brightness.contains(k)
                ? visivo::measure::withUnit(metrics.value(k).toDouble(), unit, 8)
                : metrics.value(k).toString();
        rows.append({ k, v });
        params.insert(k, v);
    }
    const QStringList flags = metrics.value(u"flags"_s).toStringList();
    const QString flagText = flags.isEmpty() ? u"(none, looks clean)"_s : flags.join(u", "_s);
    rows.append({ u"flags"_s, flagText });
    params.insert(u"flags"_s, flagText);

    const QVariantMap record = ToolResultDialog::makeRecord(
            u"Image Quality / Artifacts"_s,
            visivo::datasetDisplayName(this->filepath),
            { { u"Metrics"_s, rows } });
    const QString productId = this->scopedProductId(u"imagequality"_s);
    this->registerAnalysisProduct(u"quality"_s, u"Image quality"_s, params, productId, record);
    // Shown as every other result window is: non-modal, and the row reopens it.
    this->showRecordedResult(productId, record);
}

bool vtkWindowImage::currentVoxelFrame(double scale[2], double pos[2]) const
{
    auto *imageData =
            this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
    if (!imageData)
        return false;
    double ro[3], rs[3];
    int rext[6];
    imageData->GetOrigin(ro);
    imageData->GetSpacing(rs);
    imageData->GetExtent(rext);
    // Same mapping refreshRegionOverlay() gives the overlay actors, kept in one
    // place so a recorded region and a live one cannot drift apart.
    scale[0] = rs[0];
    scale[1] = rs[1];
    pos[0]   = ro[0] - rext[0] * rs[0];
    pos[1]   = ro[1] - rext[2] * rs[1];   // ext[2], not ext[1]: that Y index has bitten before
    return scale[0] != 0.0 && scale[1] != 0.0;
}

bool vtkWindowImage::restoreProductOrigin(const QVariantMap &origin)
{
    if (visivo::originKind(origin) != u"region"_s)
        return false;
    // The measured region goes back into the region list (issue #341) and is
    // selected; a region of the list with the same geometry is selected rather
    // than duplicated, so opening a row twice does not stack two copies.
    std::optional<visivo::regions::Region> restored;
    const QVariantMap listRegion = visivo::originListRegion(origin);
    if (!listRegion.isEmpty()) {
        visivo::regions::Region r;
        if (!visivo::regions::fromCanonical(QJsonObject::fromVariantMap(listRegion), 0.0, &r))
            return false;
        restored = r;
    } else {
        // A product measured before the list: anchor/current (or vertices) in the
        // voxel grid displayed at the time. If the viewer has swapped LOD since
        // (preview -> full), that grid is not this one.
        const QString shape = visivo::originShape(origin);
        double scale[2] = { 1., 1. }, pos[2] = { 0., 0. };
        const bool haveFrame = this->currentVoxelFrame(scale, pos);
        const auto remap = [&](int v[2]) {
            if (haveFrame)
                visivo::remapOriginVoxel(origin, scale, pos, v);
        };
        std::array<int, 2> anchor{ 0, 0 }, current{ 0, 0 };
        std::vector<std::array<int, 2>> verts;
        double inner = 0.0;
        if (shape == u"polygon"_s) {
            verts = visivo::originPolygon(origin);
            if (verts.size() < 3)
                return false;
            for (auto &v : verts) {
                int p[2] = { v[0], v[1] };
                remap(p);
                v = { p[0], p[1] };
            }
        } else {
            int a[2] = { 0, 0 }, c[2] = { 0, 0 };
            if (!visivo::originPoint(origin, u"anchor"_s, a, 2)
                || !visivo::originPoint(origin, u"current"_s, c, 2))
                return false;   // half a geometry is worse than none
            double oldScale[2] = { 1., 1. }, oldPos[2] = { 0., 0. };
            const bool hadFrame = visivo::originFrame(origin, oldScale, oldPos);
            remap(a);
            remap(c);
            anchor = { a[0], a[1] };
            current = { c[0], c[1] };
            // The inner radius is a length in the same voxel grid, so it scales too.
            inner = visivo::originInnerRadius(origin);
            if (haveFrame && hadFrame && oldScale[0] != 0.0)
                inner *= oldScale[0] / scale[0];
        }
        restored = visivo::regionFromDisplayed(shape, this->displayGrid(), anchor, current, verts,
                                               inner);
        if (!restored)
            return false;
    }
    int id = -1;
    for (const auto &r : this->m_regions.regions()) {
        if (visivo::regions::sameGeometry(r, *restored)) {
            id = r.id;
            break;
        }
    }
    if (id < 0)
        id = this->m_regions.add(*restored);
    else if (!this->m_regions.find(id)->visible)
        this->m_regions.setVisible(id, true);   // hidden in Session Data: the row puts it back
    this->m_regions.select(id);
    this->onRegionListChanged();
    return true;
}

namespace {
const QString kLteTool = u"CO Isotopologues (LTE)"_s;
}

void vtkWindowImage::setupLteTool()
{
    if (!m_actLteCo)
        return;
    m_actLteCo->setCheckable(true);
    ToolRowText::markPanelTool(m_actLteCo);
    QObject::connect(m_actLteCo, &QAction::toggled, this,
                     [this](bool on) { this->setLteToolOn(on); });
}

void vtkWindowImage::setLteToolOn(bool on)
{
    if (!on) {
        if (m_lteBlock)
            this->unmountToolBlock(kLteTool, m_lteBlock);
        return;
    }
    if (this->remoteDatasetId.isEmpty()) {
        m_actLteCo->setChecked(false);   // runs this again, for "off"
        return;
    }
    LteParamBlock::Context ctx;
    ctx.backendUrl = this->remoteBackendUrl;
    ctx.backendToken = this->remoteBackendToken;
    ctx.sessionId = this->remoteSessionId;
    ctx.hostDatasetId = this->remoteDatasetId;
    ctx.regions = LteParamBlock::areaRegionChoices(this->m_regions);

    // Kept while the tool is off: its settings stay, and a run still in flight
    // has somewhere to report to. Shown again, it offers the regions drawn since.
    if (m_lteBlock) {
        m_lteBlock->refreshHostContext(ctx);
    } else {
        auto *block = new LteParamBlock(ctx, this);
        block->hide();   // mounted below
        QObject::connect(block, &LteParamBlock::runFinished, this,
                         [this](const LteRun &run) {
                             this->showLteResult(run);
                             ToolRowText::releasePanelTool(m_actLteCo);   // it has run (#947)
                         });
        m_lteBlock = block;
    }
    this->mountToolBlock(kLteTool, m_lteBlock);
}

void vtkWindowImage::showLteResult(const LteRun &run)
{
    // Each run is its own Session Data row and its own tab: two runs with other assumptions
    // are two results to compare, not one to overwrite. The run is kept with the row, so the
    // row reopens the tab after its X deleted it.
    const QString productId = this->scopedProductId(u"lte%1"_s.arg(++m_lteRuns));
    m_lteRunRecords.insert(productId, std::make_shared<LteRun>(run));
    m_resultTabs.bind(productId, visivo::resultrow::productTabKey(u"lte"_s, productId),
                      [this, productId]() { this->openLteTab(productId); });
    this->registerAnalysisProduct(u"lte"_s, LteResultView::recordedLabel(run),
                                  LteResultView::recordedParams(run), productId);
    this->openLteTab(productId);
}

void vtkWindowImage::openLteTab(const QString &productId)
{
    const auto it = m_lteRunRecords.constFind(productId);
    if (it == m_lteRunRecords.cend())
        return;
    auto *view = LteResultView::createTab(this);
    QObject::connect(view, &LteResultView::openMapRequested, this,
                     [this](const QString &path, const QString &label) {
                         emit this->openBackendFitsRequested(path, label);
                     });
    view->showRun(**it);
    this->addResultPlot(view, u"CO LTE"_s,
                        visivo::resultrow::productTabKey(u"lte"_s, productId));
}
