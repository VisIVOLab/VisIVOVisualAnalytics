// "Remove from Session" in the image viewer (issue #580) — partial class of
// vtkWindowImage.
//
// Until now a layer, once loaded, stayed: an additional image, a Faraday map or
// any other derived map could only be hidden. The gesture (Delete key, context
// menu, multi-selection) and the question belong to SessionDataTree; this file
// says what a removal means for an image window: the layer leaves the stack and
// the layer list, its image is freed, the state this window keeps by layer row
// follows, and the product bound to the layer goes with it. The layer list
// reaches the same code, so the two cannot drift apart. A file the user opened
// is never deleted: a layer is only ever a view of it.

#include "vtkWindowImage.h"

#include "BrightnessUnitControl.h"
#include "ImageFitController.h"

#include <QDockWidget>
#include <QStatusBar>

#include "LayerListModel.h"   // src/, not src/gui/
#include "PathProfileTool.h"
#include "ResultPlotRow.h"
#include "RegionImport.h"
#include "RegionSessionController.h"
#include "SessionDataTree.h"
#include "RegionMeasure.h"
#include "ResultPlotRowModel.h"
#include "ToolResultDialog.h"
#include "WorkspaceChrome.h"
#include "theme/VisivoTheme.h"
#include "app/ProductRegistry.h"
#include "app/LayerSelection.h"
#include "app/SessionRemoval.h"
#include "ui_vtkWindowImage.h"

#include <QDir>
#include <QListView>
#include <algorithm>
#include <functional>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QUuid>
#include <array>
#include <cmath>
#include <limits>
#include "LutScale.h"
#include <vtkImageSlice.h>
#include <vtkLookupTable.h>
#include <vtkImageStack.h>

using namespace Qt::StringLiterals;

QString vtkWindowImage::productIdForLayer(int row) const
{
    if (row < 0)
        return {};
    for (auto it = m_productLayer.cbegin(); it != m_productLayer.cend(); ++it)
        if (this->productLayerRow(it.key()) == row)
            return it.key();
    return {};
}

bool vtkWindowImage::removeLayerRow(int row)
{
    if (!this->layers || row < 0 || row >= this->layers->rowCount())
        return false;
    // The last layer is the window: it closes with its title bar, not by a
    // button that would leave an empty frame.
    if (this->layers->rowCount() < 2) {
        this->statusBar()->showMessage(
                u"This is the only image of the window: close the window to remove it."_s, 6000);
        return false;
    }
    // The image the window is built on goes through removeMasterLayer.
    if (row == this->layers->getMasterIndex())
        return false;
    // While its layers and regions are being moved to the window that replaces it,
    // this window must stay exactly as it was: a failed move keeps it as the
    // user's only complete copy (#879).
    if (m_handoverActive) {
        this->statusBar()->showMessage(
                u"This window is handing its layers and regions to a new one: nothing can be "
                u"removed from it until that is done."_s,
                6000);
        return false;
    }

    // The products that ARE this layer, read before the rows move.
    QStringList bound;
    for (auto it = m_productLayer.cbegin(); it != m_productLayer.cend(); ++it)
        if (this->productLayerRow(it.key()) == row)
            bound << it.key();

    // Out of the stack first, while the actor is still the layer's.
    if (vtkImageSlice *actor = this->layers->getLayerActor(row))
        this->stack->RemoveImage(actor);

    // The state kept by layer ROW moves up with the layers below.
    if (static_cast<int>(this->savedLinearDisplayRanges.size()) > row)
        this->savedLinearDisplayRanges.erase(this->savedLinearDisplayRanges.begin() + row);
    m_stokesRoles = visivo::removal::shiftedAfterRemoval(m_stokesRoles, row);
    // An open histogram counted the pixels of a layer by its row: not known any more.
    m_histogramLayer = -1;
    // The copilot's undo remembers which layer it changed: it follows, or
    // forgets, rather than undoing onto a neighbour.
    if (m_copilotUndo.valid) {
        if (m_copilotUndo.layerIndex == row) {
            m_copilotUndo.colormapCaptured = false;
            m_copilotUndo.scaleCaptured = false;
        } else if (m_copilotUndo.layerIndex > row) {
            --m_copilotUndo.layerIndex;
        }
    }
    for (auto it = m_productLayer.begin(); it != m_productLayer.end(); ++it)
        if (it.value() > row)
            --it.value();

    // The layer itself: its image is freed with it.
    const int before = this->layers->rowCount();
    if (!this->layers->removeLayer(row) || this->layers->rowCount() != before - 1)
        return false;

    // The Blend mode keeps each layer's resampled pixels and holds its image:
    // a removed layer must not stay in it, in memory or in the next composite.
    this->dropBlendCache();

    // The product that was this layer has nothing left to show.
    for (const QString &id : std::as_const(bound)) {
        m_productLayer.remove(id);
        m_productLayerName.remove(id);
        m_productLayerActor.remove(id);
        if (auto *recorded = this->findChild<ToolResultDialog *>(u"recorded-result:"_s + id))
            recorded->close();
        ProductRegistry::instance().removeProduct(id);
    }

    // A layer is always selected: the one that took its place, or the one above.
    if (!ui->listLayer->currentIndex().isValid() && this->layers->rowCount() > 0)
        ui->listLayer->setCurrentIndex(
                this->layers->index(std::min(row, this->layers->rowCount() - 1), 0));

    if (this->m_workspaceChrome) {
        int mine = 0;
        for (const AnalysisProduct &ap : ProductRegistry::instance().productsFor(this->filepath))
            if (ap.ownerId == this->m_windowScope && ap.regionId < 0)   // a region's measurement has no row
                ++mine;
        this->m_workspaceChrome->setSessionRailCount(mine);
    }
    // Blink flips layers 0 and 1: with one layer left it has nothing to flip, and
    // it must leave the layer showing (toggleBlink restores them all).
    if (m_actBlink && m_actBlink->isChecked() && this->layers->rowCount() < 2)
        m_actBlink->setChecked(false);
    // The stack's active layer and the colour bar follow the selection by ROW,
    // and the rows have just moved: bring them back in step.
    this->showCurrentLayerSettings();
    // The selection moved while the row was still counted (the model reports
    // the new current row before the removal ends): count the layers again.
    this->refreshUnitAndBeamRows();
    this->vtkRender();
    return true;
}

void vtkWindowImage::forgetResultProduct(const QString &id)
{
    // The plots of this row, in the row under the image, go with it and free their curves.
    if (m_plotRow) {
        m_plotRow->closeKey(u"spectrum:"_s + id);
        m_plotRow->closeKey(u"power-spectrum:"_s + id);
    }
    m_extractedSpectra.remove(id);
    m_figureOptions.remove(id);
    m_powerSpectra.remove(id);
    m_powerSpectrumFits.remove(id);
    m_skeletonMasks.remove(id);
    // A component fit: its numbers, its table and the ellipses it drew
    // (the model and residual maps are layers of their own, removed as such).
    if (m_imageFit)
        m_imageFit->forgetRun(id);
    if (m_skeletonShownProduct == id)
        this->clearSkeletonOverlay();
    if (auto *recorded = this->findChild<ToolResultDialog *>(u"recorded-result:"_s + id))
        recorded->close();
    // A path profile's plot shows the numbers of this row: it goes with it.
    if (m_pathProfile)
        m_pathProfile->forgetProduct(id);
    // A result window a row keeps alive (a SED with its fits): the last row that
    // points at it takes it down, with the photometry and curves it holds.
    const AnalysisProduct gone = ProductRegistry::instance().product(id);
    // The statistics tab of a region's measurement goes with it (#883).
    if (m_plotRow && gone.regionId >= 0 && gone.kind == u"region"_s
        && visivo::measure::isRegionAnalysisRecord(gone.resultView))
        m_plotRow->closeKey(visivo::resultrow::regionStatisticsKey(gone.regionId));
    const QPointer<QWidget> kept = gone.window;
    ProductRegistry::instance().removeProduct(id);
    // The region it was measured on no longer carries its summary.
    if (gone.regionId >= 0 && m_regionSession)
        m_regionSession->refresh();
    if (kept && kept->property("keptByProducts").toBool()) {
        bool stillUsed = false;
        for (const AnalysisProduct &other : ProductRegistry::instance().productsFor(this->filepath))
            stillUsed = stillUsed || other.window == kept;
        if (!stillUsed)
            kept->deleteLater();
    }
}

void vtkWindowImage::removeSessionProducts(const QStringList &productIds)
{
    int removed = 0;
    // A layer's row moves when a layer above it goes: each id is resolved
    // again at its turn rather than from a row read up front.
    for (const QString &id : productIds) {
        // Two products on one layer: the first removal took the other with it.
        if (ProductRegistry::instance().product(id).productId.isEmpty())
            continue;
        const int row = this->productLayerRow(id);
        if (row >= 0) {
            if (this->removeLayerRow(row))
                ++removed;
            continue;
        }
        // Not a layer: what the window kept to reopen it, and what it had open.
        this->forgetResultProduct(id);
        ++removed;
    }
    if (removed > 0)
        this->statusBar()->showMessage(
                removed == 1 ? u"Removed from this session."_s
                             : u"Removed %1 items from this session."_s.arg(QString::number(removed)),
                4000);
}

void vtkWindowImage::requestLayerRemoval(int row)
{
    if (!this->layers || row < 0 || row >= this->layers->rowCount())
        return;
    if (this->layers->rowCount() < 2) {
        this->statusBar()->showMessage(
                u"This is the only image of the window: close the window to remove it."_s, 6000);
        return;
    }
    if (row == this->layers->getMasterIndex()) {
        this->removeMasterLayer();
        return;
    }
    // A derived map is a Session Data product, and asks what any removal asks;
    // a layer that is just a file the user opened has nothing to lose.
    const QString productId = this->productIdForLayer(row);
    SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                    : nullptr;
    if (!productId.isEmpty() && tree)
        tree->requestRemoval({ productId });
    else
        this->removeLayerRow(row);
}

int vtkWindowImage::layerRowOfActor(const vtkImageSlice *actor) const
{
    if (!actor || !this->layers)
        return -1;
    QList<const void *> actors;
    for (int r = 0; r < this->layers->rowCount(); ++r)
        actors << this->layers->getLayerActor(r);
    return visivo::removal::rowOfIdentity(actors, actor);
}

void vtkWindowImage::requestLayerRemovalLater(int row)
{
    if (!this->layers || row < 0 || row >= this->layers->rowCount())
        return;
    vtkWeakPointer<vtkImageSlice> actor = this->layers->getLayerActor(row);
    QTimer::singleShot(0, this, [this, actor]() {
        // Looked up again: another removal may have moved the row, or taken the
        // layer (two key presses before the first request ran).
        const int now = this->layerRowOfActor(actor.GetPointer());
        if (now >= 0)
            this->requestLayerRemoval(now);
    });
}

void vtkWindowImage::appendSessionRemoveAction(QMenu &menu, const QString &productId)
{
    if (SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                        : nullptr)
        tree->appendRemoveAction(&menu, productId);
}

void vtkWindowImage::setupSessionRemoval()
{
    // Session Data: the same Delete key, menu entry and question as every viewer.
    if (SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                        : nullptr) {
        visivo::removal::Handler handler;
        handler.refuse = [this](const AnalysisProduct &p) -> QString {
            // A product that is the image the window was opened on stays.
            const int row = this->productLayerRow(p.productId);
            if (row >= 0 && this->layers && row == this->layers->getMasterIndex())
                return u"it is the image this window was opened on"_s;
            return {};
        };
        handler.remove = [this](const QStringList &ids) { this->removeSessionProducts(ids); };
        tree->setRemovalHandler(std::move(handler));
    }

    // The layer list: right-click and Delete, ending in the same code.
    if (!ui->listLayer)
        return;
    // And the button on the list's header, which acts on the selected layer.
    if (ui->hboxLayerListHdr) {
        m_btnRemoveLayer = new QPushButton(u"Remove"_s);
        m_btnRemoveLayer->setFlat(true);
        m_btnRemoveLayer->setCursor(Qt::PointingHandCursor);
        // The theme gives every flat button the accent colour, enabled or not, so
        // the disabled Remove of a one-layer window looked like a live one.
        m_btnRemoveLayer->setStyleSheet(
                QStringLiteral("QPushButton{background:transparent;border:none;color:%1;"
                               "padding:0 6px;}"
                               "QPushButton:hover{color:%1;text-decoration:underline;}"
                               "QPushButton:disabled{color:%2;text-decoration:none;}")
                        .arg(QLatin1StringView(VisivoTheme::kPrimary()),
                             QLatin1StringView(VisivoTheme::kSecondary())));
        m_btnRemoveLayer->setToolTip(
                u"Take the selected layer out of the window and free its data (Delete). A file on "
                u"disk is never deleted."_s);
        ui->hboxLayerListHdr->addWidget(m_btnRemoveLayer);
        QObject::connect(m_btnRemoveLayer, &QPushButton::clicked, this, [this]() {
            const int row = this->currentLayerIndex();
            if (row >= 0)
                this->requestLayerRemoval(row);
        });
        const auto refresh = [this]() { this->updateRemoveLayerButton(); };
        QObject::connect(this->layers, &QAbstractItemModel::rowsInserted, this, refresh);
        QObject::connect(this->layers, &QAbstractItemModel::rowsRemoved, this, refresh);
        QObject::connect(this->layers, &QAbstractItemModel::modelReset, this, refresh);
        QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged,
                         this, refresh);
        this->updateRemoveLayerButton();
    }
    ui->listLayer->installEventFilter(this);
    ui->listLayer->viewport()->installEventFilter(this);
    ui->listLayer->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(ui->listLayer, &QWidget::customContextMenuRequested, this,
                     [this](const QPoint &pos) {
                         const QModelIndex idx = ui->listLayer->indexAt(pos);
                         if (!idx.isValid() || !this->layers)
                             return;
                         const int row = idx.row();
                         QMenu menu(this);
                         menu.setToolTipsVisible(true);
                         QAction *remove = menu.addAction(u"Remove Layer"_s);
                         const bool onlyOne = this->layers->rowCount() < 2;
                         remove->setEnabled(!onlyOne);
                         remove->setToolTip(
                                 onlyOne ? u"The only image of the window: close the window to "
                                           u"remove it."_s
                                         : u"Take this layer out of the window and free its "
                                           u"data. A file on disk is never deleted."_s);
                         QObject::connect(remove, &QAction::triggered, this,
                                          [this, row]() { this->requestLayerRemoval(row); });
                         menu.exec(ui->listLayer->viewport()->mapToGlobal(pos));
                     });
}

void vtkWindowImage::updateRemoveLayerButton()
{
    if (!m_btnRemoveLayer || !this->layers)
        return;
    // The only layer is the window: it has no Remove (the tooltip says why).
    const bool canRemove = this->layers->rowCount() > 1 && this->currentLayerIndex() >= 0;
    m_btnRemoveLayer->setEnabled(canRemove);
}

bool vtkWindowImage::layerIsCube(int row) const
{
    if (!this->layers || row < 0 || row >= this->layers->rowCount())
        return false;
    const vtkImageSlice *actor = this->layers->getLayerActor(row);
    return actor && std::any_of(m_cubeLayerActors.cbegin(), m_cubeLayerActors.cend(),
                                [actor](const vtkWeakPointer<vtkImageSlice> &a) {
                                    return a.GetPointer() == actor;
                                });
}

visivo::removal::LayerDisplay vtkWindowImage::captureLayerDisplay(int row) const
{
    visivo::removal::LayerDisplay d;
    if (!this->layers || row < 0 || row >= this->layers->rowCount())
        return d;
    auto *lut = this->layers->getLookupTable(row);
    if (!lut)
        return d;
    d.valid = true;
    d.name = this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
    d.colourMap = QString::fromStdString(this->layers->getColorMapName(row));
    d.mode = static_cast<int>(this->layers->scaleMode(row));
    d.gamma = this->layers->scaleGamma(row);
    // The range is kept as it is held, with the unit it is in (#882): the layer is added again
    // in that unit. The base's unit is the dataset's choice, not the layer's.
    d.lo = lut->GetTableRange()[0];
    d.hi = lut->GetTableRange()[1];
    if (row == this->layers->getMasterIndex()) {
        if (m_brightness && m_brightness->scale() != 1.0) {
            d.unit = m_brightness->choice();
            d.fits = m_brightness->fitsUnit();
            d.unitScale = m_brightness->scale();
        }
    } else {
        const LayerValueUnit held = this->layers->valueUnit(row);
        d.unit = QString::fromStdString(held.unit);
        d.fits = QString::fromStdString(held.fits);
        d.unitScale = held.scale;
    }
    d.opacity = this->layers->getLayerOpacity(row);
    // What the user has on: under a blend the actors are hidden, and the layers would come
    // back off in the rebuilt window (#920).
    const QList<bool> shown = this->userLayerVisibility();
    d.visible = row < shown.size() ? shown.at(row) : true;
    return d;
}

void vtkWindowImage::applyLayerDisplay(int row, const visivo::removal::LayerDisplay &d)
{
    if (!d.valid || !this->layers || row < 0 || row >= this->layers->rowCount())
        return;
    auto *lut = this->layers->getLookupTable(row);
    if (!lut)
        return;
    // The unit first, so the range below (held in it) is set on values in that unit. The base
    // is not rescaled here: it is shown through the dataset's choice, and its caller has
    // already put the range in the unit it is shown in.
    double held = 1.0;
    if (d.unitScale != 1.0 && row != this->layers->getMasterIndex()) {
        if (!this->layers->rescaleValues(
                    row, { d.unit.toStdString(), d.fits.toStdString(), d.unitScale }))
            held = d.unitScale;   // refused: the layer stays in its file's unit
    }
    // The colour map first, then the stretch it is drawn through, then the range:
    // the map's own build() keeps the range it finds.
    if (!d.colourMap.isEmpty())
        this->layers->setColorMap(row, d.colourMap.toStdString());
    const auto mode = static_cast<LutScale::Mode>(d.mode);
    this->layers->setScaleMode(row, mode, d.gamma);
    if (std::isfinite(d.lo) && std::isfinite(d.hi) && d.hi > d.lo) {
        LutScale::setRange(lut, mode, d.lo / held, d.hi / held);
        lut->Build();
    }
    this->layers->setLayerOpacity(row, d.opacity);
    if (!d.name.isEmpty())
        this->layers->setLayerDisplayName(row, d.name);
    QList<bool> shown = this->layers->visibility();
    if (row < shown.size() && shown.at(row) != d.visible) {
        shown[row] = d.visible;
        this->layers->applyVisibility(shown);
    }
    if (row == this->currentLayerIndex()) {
        this->showCurrentLayerSettings();
        this->updateLUTCustomizer();
    }
    this->vtkRender();
}

void vtkWindowImage::onLayerRowsMoved(int start, int destinationRow)
{
    // A drop is announced with the row it goes BEFORE; the layer's own new row is
    // the one it has once taken out and put back (the layer list does the same).
    const int insertIndex = start < destinationRow ? destinationRow - 1 : destinationRow;
    namespace ls = visivo::layersel;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    this->savedLinearDisplayRanges = ls::movedVector(
            this->savedLinearDisplayRanges, start, insertIndex, std::array<double, 2>{ nan, nan });
    m_stokesRoles = ls::movedByRow(m_stokesRoles, start, insertIndex);
    for (auto it = m_productLayer.begin(); it != m_productLayer.end(); ++it)
        it.value() = ls::rowAfterMove(it.value(), start, insertIndex);
    if (m_copilotUndo.valid)
        m_copilotUndo.layerIndex = ls::rowAfterMove(m_copilotUndo.layerIndex, start, insertIndex);
    m_histogramLayer = -1;
    // The stack's active layer, the colour bar's table and title, the stretch the
    // bar is drawn through and the open histogram follow the selection by ROW, and
    // the selected layer has a new row: bring them back in step. The selection
    // model moves its current index with the layer without announcing a change.
    this->showCurrentLayerSettings();
    this->updateLUTCustomizer();
    this->refreshUnitAndBeamRows();
    // The other slots of rowsMoved (the panels, the layer modes) may have run before
    // this one, with the roles and names of the old rows: what they drew is drawn
    // again from the state now in step.
    this->refreshContourTargets();
    this->refreshLutPanelTitle();
    if (this->panelsActive()) {
        this->updatePanelChrome();
        this->updatePanelBars();
    }
}

bool vtkWindowImage::removeMasterLayer()
{
    if (!this->layers || this->layers->rowCount() < 2)
        return false;
    // The rebuild reads this window's layers and dataset: not while one loads.
    if (this->refuseWhileBusy(u"Remove Layer"_s))
        return false;

    const int master = this->layers->getMasterIndex();
    // A layer that is a file can be added again on the new image; a derived map
    // (a Faraday or polarisation product) exists only in this window.
    const auto isFile = [this](int row) {
        const QString path = this->layers->layerFilepath(row);
        return this->productIdForLayer(row).isEmpty() && QDir::isAbsolutePath(path);
    };
    const auto nameOf = [this](int row) {
        return this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
    };
    // A cube added as a layer comes back as a layer, but a window opened on it would
    // be a cube window: it never becomes the base.
    const int next = visivo::removal::replacementMasterRow(
            master, this->layers->rowCount(),
            [&](int row) { return isFile(row) && !this->layerIsCube(row); });
    if (next < 0) {
        this->statusBar()->showMessage(
                u"No other layer can take its place (the rest are maps derived from it, or cubes): "
                u"close the window instead."_s,
                7000);
        return false;
    }

    QList<visivo::removal::LayerEntry> entries;
    for (int row = 0; row < this->layers->rowCount(); ++row)
        entries.append({ this->layers->layerFilepath(row), nameOf(row), isFile(row),
                         this->layerIsCube(row), this->captureLayerDisplay(row) });
    const visivo::removal::RebuildPlan plan = visivo::removal::rebuildPlan(entries, master, next);
    const QStringList &paths = plan.paths;
    const QStringList &labels = plan.labels;

    QString text = u"%1 is the image this window is built on: its coordinates, data and pixel "
                   u"grid are the frame of every other layer. The window is rebuilt on %2, "
                   u"with %3 other layer(s) added on top of it; regions, measurements and "
                   u"annotations are moved to its pixels through the sky."_s
                           .arg(nameOf(master), nameOf(next), QString::number(paths.size()));
    if (plan.duplicates > 0)
        text += u" %1 more layer(s) are copies of %2 itself and are not added again."_s.arg(
                plan.duplicates).arg(nameOf(next));
    text += u"\n\nKept: each layer's name, colour map, stretch, range, opacity and visibility."_s;
    text += u"\nLeft behind: the contours"_s;
    if (plan.derived > 0)
        text += u" and %1 derived map(s)"_s.arg(plan.derived);
    text += u". A file on disk is never deleted."_s;
    QMessageBox box(QMessageBox::Question, u"Remove Layer"_s, text, QMessageBox::NoButton, this);
    box.setTextFormat(Qt::PlainText);
    QPushButton *go = box.addButton(u"Remove Layer"_s, QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != go)
        return false;

    emit this->rebuildOnLayerRequested(this->layers->layerFilepath(next), paths, labels,
                                       plan.displays, plan.base);
    return true;
}

void vtkWindowImage::handOverTo(vtkWindowImage *next, const std::function<void(bool ok)> &done)
{
    namespace vr = visivo::regions;
    if (!next || next == this) {
        if (done)
            done(next == this);
        return;
    }
    // The annotations and the measurements are points of this image's pixels like any
    // region's centre, so they travel with the regions and are told apart by a name no
    // region of the user's can have (a fresh token in front of it).
    const QString tag = u"annotation-anchor-%1-"_s.arg(
            QUuid::createUuid().toString(QUuid::WithoutBraces));
    std::vector<vr::Region> moving = this->m_regions.regions();
    for (std::size_t i = 0; i < m_annotations.size(); ++i) {
        const Annotation &a = m_annotations[i];
        const auto point = [&](double x, double y, int part) {
            vr::Region r;
            r.shape = vr::Shape::Point;
            r.center = { x, y };
            r.name = u"%1%2.%3"_s.arg(tag).arg(i + 1).arg(part);
            moving.push_back(r);
        };
        point(a.worldX, a.worldY, 0);
        if (a.type == Annotation::Arrow)
            point(a.arrowEndX, a.arrowEndY, 1);
    }
    // A ruler or an angle is its clicked points: each goes as a point named after the
    // measurement ("m<id>.<index>") so it is read back whole.
    for (const auto &m : m_measurements.items())
        for (std::size_t j = 0; j < m.world.size(); ++j) {
            vr::Region r;
            r.shape = vr::Shape::Point;
            r.center = { m.world[j][0], m.world[j][1] };
            r.name = u"%1m%2.%3"_s.arg(tag).arg(m.id).arg(j);
            moving.push_back(r);
        }
    if (moving.empty()) {
        if (done)
            done(true);
        return;
    }

    const std::vector<Annotation> annotations = m_annotations;
    const std::vector<visivo::meas::Measurement> measurements = m_measurements.items();
    const QPointer<vtkWindowImage> target(next);
    // Run by the replacement, not by this window: the watcher and the report
    // belong to it, so the transfer does not end if this window is closed on the
    // way (it is kept open until done(), but nothing should depend on that).
    vr::sendRegionsToDataset(
            next, moving, this->regionContext(), next->regionContext(),
            u"from %1"_s.arg(visivo::datasetDisplayName(this->filepath)),
            [target, annotations, measurements, tag](const vr::ImportResult &result) {
                if (!target)
                    return;
                vr::ImportResult regionsOnly = result;
                regionsOnly.regions.clear();
                QHash<QString, vr::Vec2> anchors;
                for (const vr::Region &r : result.regions) {
                    if (r.name.startsWith(tag))
                        anchors.insert(r.name, r.center);
                    else
                        regionsOnly.regions.push_back(r);
                }
                if (!regionsOnly.regions.empty())
                    target->applyImportedRegions(regionsOnly);
                // An annotation whose anchor fell off the new image is left out.
                for (std::size_t i = 0; i < annotations.size(); ++i) {
                    Annotation a = annotations[i];
                    const auto at = anchors.constFind(u"%1%2.0"_s.arg(tag).arg(i + 1));
                    if (at == anchors.cend())
                        continue;
                    a.worldX = at->at(0);
                    a.worldY = at->at(1);
                    if (a.type == Annotation::Arrow) {
                        const auto end = anchors.constFind(u"%1%2.1"_s.arg(tag).arg(i + 1));
                        if (end == anchors.cend())
                            continue;
                        a.arrowEndX = end->at(0);
                        a.arrowEndY = end->at(1);
                    }
                    target->m_annotations.push_back(a);
                }
                target->refreshAnnotationOverlay();
                // A measurement with a point off the new image is left out, as an annotation is;
                // the rest keep their order and visibility, and are numbered afresh in the new window.
                for (const auto &m : measurements) {
                    std::vector<visivo::meas::Point> world;
                    for (std::size_t j = 0; j < m.world.size(); ++j) {
                        const auto at = anchors.constFind(u"%1m%2.%3"_s.arg(tag).arg(m.id).arg(j));
                        if (at == anchors.cend())
                            break;
                        world.push_back({ at->at(0), at->at(1) });
                    }
                    if (world.size() != m.world.size())
                        continue;
                    // The distance is read again on the new image: its sky scale may differ.
                    const QString summary = target->measurementView(m.kind, world).summary;
                    const auto &made = target->m_measurements.add(m.kind, std::move(world), summary);
                    target->m_measurements.setVisible(made.id, m.visible);
                }
                target->syncMeasurementActors();
            },
            [target, done](const vr::ImportResult &result) {
                // The new window was closed meanwhile: this one, which still has
                // the regions and annotations, stays.
                if (!target)
                    return;
                // What lies off the new image is left out, and the report that
                // sendRegionsToDataset opened on the new window says which. What
                // the backend could not convert is lost, not left out: the old
                // window must stay for it.
                if (done)
                    done(result.notConverted == 0);
            });
}
