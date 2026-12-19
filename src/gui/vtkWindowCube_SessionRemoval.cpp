// "Remove from Session" in the cube viewer (issue #580) — partial class of
// vtkWindowCube.
//
// The gesture (Delete key, context menu, multi-selection) and the question
// belong to SessionDataTree; what a removal means for a cube window is here:
// the panes showing the product, a pane that was popped out to its own window,
// the render caches, the PV diagram, a tool window, and the temporary file a
// baseline cube left on this machine. A permanent copy the user saved is never
// touched, whatever the product's parameters say (app/SessionRemoval.h).

#include "vtkWindowCube.h"
#include "vtkWindowImage.h"
#include "ImageFitController.h"

#include <QDockWidget>
#include <QStatusBar>
#include <vtkLookupTable.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>

#include "Pane2DView.h"
#include "PathProfileTool.h"
#include "ProfileWidget.h"
#include "ProductShownWatch.h"
#include "PvDiagramWidget.h"
#include "SessionDataTree.h"
#include "ToolResultDialog.h"
#include "WorkspaceChrome.h"
#include "app/DatasetRelease.h"
#include "app/ProductRegistry.h"
#include "app/SessionRemoval.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QTimer>

using namespace Qt::StringLiterals;

void vtkWindowCube::holdBackendDataset(const QString &datasetId)
{
    m_datasetHolds.hold(this->remoteBackendUrl, this->remoteSessionId, datasetId);
}

void vtkWindowCube::releaseBackendDataset(const QString &datasetId)
{
    visivo::releaseHeldDataset(m_datasetHolds, this->remoteBackendUrl, this->remoteBackendToken,
                               this->remoteSessionId, datasetId);
}

void vtkWindowCube::holdProductDataset(const QString &productId, const QString &datasetId)
{
    if (productId.isEmpty() || datasetId.isEmpty())
        return;
    // A product made again (a tool run twice into one row) leaves its first
    // dataset behind otherwise.
    const QString before = m_productDatasets.value(productId);
    this->holdBackendDataset(datasetId);
    m_productDatasets.insert(productId, datasetId);
    if (!before.isEmpty() && before != datasetId)
        this->releaseBackendDataset(before);
}

void vtkWindowCube::dropSessionProduct(const QString &id)
{
    if (id.isEmpty())
        return;
    // The slice may be wearing this map as its background: give the slice its
    // channels back first (that also re-assigns the panes it shuffled), or it
    // keeps showing a product that no longer exists.
    if (id == m_sliceBackdropProductId)
        this->setSliceBackdrop(QString());

    releaseBorrowedPane(id);   // hands back the view a borrowing product displaced

    // The row of a field added to this view: removing it takes the field out of
    // the view, with its planes, its volume and its dataset on the backend, and
    // the row's path is forgotten so the field can be added again.
    // The variable the row stands for (#798): read for a pane, or added; either way it goes
    // with the row, and the panes that showed it are emptied below.
    const QString variable = this->variableOfRow(id);
    // A field added to a pane (#825) goes from every pane's list; its record and dataset are let
    // go with the reconcile that follows, or below when no pane shows it.
    if (!variable.isEmpty())
        this->forgetPaneField(variable);
    if (const QString field = this->addedFieldOfRow(id); !field.isEmpty()) {
        const QString path = m_fieldProductIds.key(id);
        this->removeField(field, /*keepForPanes=*/false);
        m_fieldProductIds.remove(path);
    } else if (!variable.isEmpty()) {
        this->dropPaneVariable(variable);
    }
    if (!variable.isEmpty()) {
        this->releaseVariableImage(variable);   // before the row is forgotten below
        m_variableLooks.forget(variable);
        m_variableErrors.remove(variable);
    }
    // Whatever field the row stood for, it is gone: a later add registers a new one.
    for (auto it = m_fieldProductIds.begin(); it != m_fieldProductIds.end();)
        it = it.value() == id ? m_fieldProductIds.erase(it) : std::next(it);

    // Every pane showing it, a popped-out one included: the pane is brought
    // back into the grid first, so no window is left open on a product that is
    // gone, and its widget is emptied so the pixels are not kept alive by a
    // parked view. A pane currently showing another view still caches what it
    // last displayed (its widget and product id are kept when the slot is
    // reassigned), so the cache is cleared for every slot: a product computed
    // again under the same id must not inherit that stale display state.
    for (int i = 0; i < 4; ++i) {
        const bool showing = m_slots[i].view.kind == ViewId::Product
                && m_slots[i].view.productId == id;
        if (showing && paneDetached(i))
            bringBackPane(i);
        if (showing)
            m_slots[i].view = {};
        if (m_paneProductId[i] == id) {
            if (m_paneViews[i]) {
                m_paneViews[i]->setComposite(nullptr);
                m_paneViews[i]->setImageData(nullptr, 0.0, 1.0);
            }
            if (m_paneSpectra[i])
                m_paneSpectra[i]->updateSpectrumPlot({}, {}, QString(), /*live=*/false);
            m_paneProductId[i].clear();
        }
        // m_paneProductId names only the product mounted last, whichever
        // renderer it used: an image parked behind a spectrum (or the reverse)
        // is not named there any more. Empty every renderer the slot is not
        // showing right now; it only held a stale cache, and the next mount
        // of anything fills it again (its id no longer matches).
        if (!showing) {
            const QString shown = m_slots[i].view.kind == ViewId::Product
                    ? m_slots[i].view.productId : QString();
            if (m_paneViews[i] && !m_products2d.contains(shown))
                m_paneViews[i]->setImageData(nullptr, 0.0, 1.0);
            if (m_paneSpectra[i] && !m_products1d.contains(shown))
                m_paneSpectra[i]->updateSpectrumPlot({}, {}, QString(), /*live=*/false);
            // The renderer that held m_paneProductId was just emptied: forget
            // it, or mounting that product again would keep the placeholder
            // range instead of restoring its own.
            if (m_paneProductId[i] != shown)
                m_paneProductId[i].clear();
        }
        if (showing)
            mountView(i);
    }
    // The saved layout names a variable by its pane: it must not name this one any more.
    if (!variable.isEmpty())
        this->saveLayoutSettings();

    // The PV diagram is one widget hosted in a pane, not a cache entry: it
    // goes, and with it the path drawn on the maps. Its own tidy-up on
    // destruction is done here, now, so a PV started a moment later is not
    // cleared by the old widget's destroyed signal.
    QWidget *pvWidget = nullptr;
    if (!m_pvProductId.isEmpty() && id == m_pvProductId) {
        if (PvDiagramWidget *pv = this->pvDiagramWidget.data()) {
            pvWidget = pv;
            this->dropPvContourSet();   // free the set now, not when the widget is deleted
            pv->disconnect(this);
            this->pvDiagramWidget = nullptr;
            this->m_pvProductId.clear();
            this->m_pvPathOnAllMaps = false;   // per diagram
            this->clearPv();
            if (this->active2dWin())
                this->active2dWin()->Render();
            pv->hide();
            pv->deleteLater();
        }
    }

    // The kinematic model overlay: its 3-D surface, the model cube behind it and the 2-D
    // contour go with the row (the model lives on the client only; nothing is held on the
    // backend for it).
    if (!m_kinematicProductId.isEmpty() && id == m_kinematicProductId) {
        m_kinematicProductId.clear();
        // A residual still on its way belongs to the overlay that is going: it must not publish.
        ++m_kinOverlayGeneration;
        m_kinPendingResidual = nullptr;
        this->clearKinematicModelOverlay();
    }

    this->dropExternalMap(id);   // its contours leave the slice and the other panes
    // A component fit's numbers, table and unkept ellipses (its model and
    // residual maps are products of their own, dropped by their own rows).
    if (m_imageFit)
        m_imageFit->forgetRun(id);
    // A spectrum leaves the row first (its plot lets go of the curve; the row closes if it was the
    // last one), then the product itself goes.
    this->removeSpectrumFromRow(id);
    m_products2d.remove(id);
    m_products1d.remove(id);
    this->syncRowChrome();   // Keep (+) is on again for a curve whose product this was
    // Its contours go with it (and the "Contours of" box forgets it).
    this->refreshContourTargets();
    // The generation counter is NOT reset: a moment computed again under this id
    // must not look like the pixels the cached dataset below was written for.
    // The cube a baseline/lasso/mask made and the file a moment map was written
    // to for the map tools were opened on the backend for this product: they
    // are closed there now (a window still showing one keeps it).
    if (const QString owned = m_productDatasets.take(id); !owned.isEmpty())
        this->releaseBackendDataset(owned);
    if (const auto moment = m_momentDatasets.constFind(id); moment != m_momentDatasets.cend())
        this->releaseBackendDataset(moment->datasetId);
    m_momentDatasets.remove(id);
    m_momentPowerSpectra.remove(id);
    m_momentPowerFits.remove(id);
    // The tab of a result goes with its row (power spectrum, LTE, channel maps, fit table...):
    // the plot is deleted, and the records a reopen would build it from.
    m_resultTabs.forget(id);
    m_lteRunRecords.remove(id);
    m_channelMapsRuns.remove(id);
    m_momentPowerLabels.remove(id);
    if (m_lastComputedMomentProductId == id)
        m_lastComputedMomentProductId.clear();
    if (m_momentPipelineProductId == id) {
        m_momentPipelineProductId.clear();
        this->emptyMomentPipeline();
    }
    if (m_lastStatisticsProductId == id)
        m_lastStatisticsProductId.clear();

    // What was open on it: the tool's own window (a channel-map grid), and the
    // recorded-numbers window a row's double-click opens. Only a tool or result
    // dialog goes: a product may also name a whole viewer as its window (a
    // baseline opened as a cube of its own, this window for pane products), and
    // a viewer holds more than this product. A dialog another product still
    // shows stays too.
    const AnalysisProduct p = ProductRegistry::instance().product(id);
    if (QWidget *win = p.window.data()) {
        const bool isViewer = qobject_cast<vtkWindowCube *>(win) || qobject_cast<vtkWindowImage *>(win);
        bool usedByOther = false;
        for (const AnalysisProduct &other : ProductRegistry::instance().all())
            if (other.productId != id && other.window.data() == win)
                usedByOther = true;
        if (win != this && win != pvWidget && !isViewer && !usedByOther)
            win->close();
    }
    this->closeRecordedResult(id);
    // A path profile's plot shows the numbers of this row: it goes with it.
    if (m_pathProfile)
        m_pathProfile->forgetProduct(id);
    m_regionStatsProducts.remove(id);

    ProductRegistry::instance().removeProduct(id);
}

void vtkWindowCube::removeImageProduct(const QString &stableKey)
{
    const QString id = this->scopedProductId(stableKey);
    if (!m_products2d.contains(id) && !m_products1d.contains(id))
        return;
    this->dropSessionProduct(id);
    refreshPaneChrome();
}

void vtkWindowCube::removeSessionProducts(const QStringList &productIds)
{
    ProductRegistry &reg = ProductRegistry::instance();
    // The temporary files to delete, read BEFORE the rows go: what a product
    // says about its storage lives in the registry entry.
    QStringList files;
    if (this->backendIsLocal()) {
        for (const QString &id : productIds) {
            const QString file =
                    visivo::removal::temporaryFileToDelete(reg.product(id), QDir::tempPath());
            if (!file.isEmpty())
                files << file;
        }
    }

    for (const QString &id : productIds)
        this->dropSessionProduct(id);
    refreshPaneChrome();
    saveLayoutSettings();   // the saved layout names panes by product: forget these

    // A baseline cube opened as a cube of its own reads that file for as long
    // as its window lives: leave the file when any other window is on it.
    // A window on its way out (hidden, waiting for its work to end) still reads
    // the file until it is destroyed, so the delete waits for the last one.
    for (const QString &file : std::as_const(files))
        removeTemporaryFileWhenUnused(file, this);
    this->statusBar()->showMessage(productIds.size() == 1
                                           ? u"Removed from this session."_s
                                           : u"Removed %1 items from this session."_s.arg(
                                                     QString::number(productIds.size())),
                                   4000);
}

void vtkWindowCube::removeTemporaryFileWhenUnused(const QString &file, const QObject *except)
{
    QList<vtkWindowCube *> holders;
    for (QWidget *w : QApplication::topLevelWidgets()) {
        auto *other = qobject_cast<vtkWindowCube *>(w);
        if (other && other != except
            && QFileInfo(other->datasetPersistKey()).canonicalFilePath() == file)
            holders << other;
    }
    if (holders.isEmpty()) {
        QFile::remove(file);
        return;
    }
    // A live viewer keeps the file for good: it is that window's data now.
    for (vtkWindowCube *holder : std::as_const(holders))
        if (holder->isVisible() && !holder->m_closeWhenIdle)
            return;
    // Only closing viewers hold it: watch one, and look again when it is
    // destroyed (one connection at a time, so the checks do not multiply).
    QObject::connect(holders.first(), &QObject::destroyed, qApp, [file](QObject *gone) {
        removeTemporaryFileWhenUnused(file, gone);
    });
}

void vtkWindowCube::setupSessionRemoval()
{
    SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                    : nullptr;
    if (!tree)
        return;
    visivo::removal::Handler handler;
    handler.remove = [this](const QStringList &ids) { this->removeSessionProducts(ids); };
    tree->setRemovalHandler(std::move(handler));
}

void vtkWindowCube::appendSessionRemoveAction(QMenu &menu, const QString &productId)
{
    if (SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                        : nullptr)
        tree->appendRemoveAction(&menu, productId);
}

// ── The visibility box of a product row (#883) ───────────────────────────────
// The window's result windows (a power spectrum, the numbers of a measurement)
// are rows of Session Data with the box of a region row: untick closes the window
// and keeps the product, tick or double-click opens it again. Products shown in a
// pane, and files, have no window to put away and get no box.

std::optional<bool> vtkWindowCube::productShown(const AnalysisProduct &p) const
{
    if (!p.renderer.isEmpty())
        return std::nullopt;   // a pane shows it
    // A result that is a tab of the Results row: its box says whether the tab is open.
    if (m_resultTabs.owns(p.productId))
        return m_resultTabs.shown(p.productId);
    if (p.window && p.window != this)
        return p.window->isVisible();
    // The numbers of a measurement, only once their window was shown: a product that
    // never had one (a map not mounted in a pane) has nothing to put away.
    if (!m_recordedProducts.contains(p.productId))
        return std::nullopt;
    return this->recordedResultTab(p.productId) != nullptr;
}

void vtkWindowCube::setProductShown(const QString &productId, bool shown)
{
    const AnalysisProduct p = ProductRegistry::instance().product(productId);
    if (p.productId.isEmpty())
        return;
    if (m_resultTabs.owns(productId)) {
        if (shown)
            m_resultTabs.show(productId);
        else
            m_resultTabs.hide(productId);   // put away, not deleted: Remove frees it
    } else if (shown) {
        if (p.window && p.window != this) {
            p.window->show();
            p.window->raise();
        } else {
            this->reopenProductFromFile(productId);   // what a double-click does
        }
    } else {
        // Put away, not deleted: Remove is what frees what the product holds.
        if (p.window && p.window != this)
            p.window->close();
        this->closeRecordedResult(productId);
    }
    this->refreshProductChecks();
}

void vtkWindowCube::refreshProductChecks()
{
    if (m_productChecksQueued)
        return;
    m_productChecksQueued = true;
    const QPointer<vtkWindowCube> self(this);
    QTimer::singleShot(0, this, [self]() {
        if (!self)
            return;
        self->m_productChecksQueued = false;
        self->applyProductChecks();
    });
}

void vtkWindowCube::applyProductChecks()
{
    SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree() : nullptr;
    if (!tree)
        return;
    const QPointer<vtkWindowCube> self(this);
    tree->syncProductChecks([this, self](const AnalysisProduct &p) {
        // A window the user closes with its own X must clear the box too (a result is a tab of
        // the results row, which says when one closes).
        QWidget *window = p.window && p.window != this ? p.window.data() : nullptr;
        visivo::watchShown(window, [self]() {
            if (self)
                self->refreshProductChecks();
        });
        return this->productShown(p);
    });
}
