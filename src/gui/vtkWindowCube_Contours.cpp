// Contours of the cube's 2-D slice, of the 2-D maps in its panes, of the maps
// added from other files and of the PV diagram — partial class of vtkWindowCube.
//
// Every set is a ContourLayer (ContourLayer.h) styled by the same
// ContourSettingsPanel as the image viewer's, inside the same ContourToolBlock:
// levels by count, sigma, logarithm or list, an optional smoothing, colours,
// line width and dashed negative levels (issue #519). Show Contours is a Tools
// entry (cubeTools()); the block is mounted in the Inspector's Parameters tab
// while it is on, and its "Contours of" box picks the slice or a map (#681). The
// slice's set follows the channel on screen; the set of a map is drawn on the
// pane that shows it, and on the slice too when the map is on the slice's own
// pixel grid. A map added from a file (Data > Add 2-D Map, issue #584) is such a
// map too, but its set is drawn on every view that shares the cube's sky grid
// (its own pane, the other maps' panes, the slice); it lives in ExternalMap
// (vtkWindowCube_ExternalMap.cpp) and is one more line of the box (AddedMap).
// The PV diagram is a QCustomPlot, not a pane of VTK: its set lives in
// PvDiagramWidget, which draws it on the offset and spectral axes from the same
// ContourLayer engine; here it is one more line of the box (#581). A set can be
// saved as a ds9 region file or a table of vertices
// (issue #49).

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "ContourExport.h"
#include "ContourSets.h"
#include "ContourSettingsPanel.h"
#include "ContourToolBlock.h"
#include "Pane2DView.h"
#include "PvDiagramWidget.h"
#include "PvPathGeometry.h"
#include "RegionPanePlacement.h"

#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkTrivialProducer.h>

#include <QAction>
#include <QMenu>
#include <QMessageBox>
#include <QSet>
#include <QScopedValueRollback>
#include <QStatusBar>

#include <array>
#include <cmath>

using namespace Qt::StringLiterals;
namespace vc = visivo::contours;

namespace {

/// The slice on screen.
vtkImageData *sliceImageOf(vtkTrivialProducer *source)
{
    return source ? vtkImageData::SafeDownCast(source->GetOutputDataObject(0)) : nullptr;
}

/// Two bounds that are the same number as far as typing is concerned.
bool sameBound(double a, double b)
{
    return std::abs(a - b) <= 1e-6 * std::max({ std::abs(a), std::abs(b), 1e-30 });
}

/// How Show Contours remembers the slice's set among the sets it hid (a product
/// id never looks like this).
const QString kSliceMark = u"\x1f" u"slice"_s;
const QString kPvMark = u"\x1f" u"pv"_s;

/// The sky size of a cube pixel in arcsec along the latitude axis, which the
/// projection never stretches; 0 when it is not known.
double arcsecPerCubePixel(const std::array<double, 3> &cdelt)
{
    const double deg = std::abs(cdelt[1]);
    return std::isfinite(deg) ? deg * 3600.0 : 0.0;
}

}   // namespace

void vtkWindowCube::setupContours(vtkRenderer *renderer)
{
    // The levels start as the placeholder range of the constructor; they move
    // onto the data when the backend reports it (refreshContourBoundsFromData).
    vc::Settings s;
    s.count = this->level;
    s.lower = this->lowerBound;
    s.upper = this->upperBound;

    m_contourLayer = std::make_unique<ContourLayer>();
    m_contourLayer->attach(renderer);
    m_contourLayer->setInputConnection(this->remoteSliceDisplaySource->GetOutputPort());
    m_contourLayer->setSettings(s);
}

void vtkWindowCube::finishContours()
{
    if (m_contourLayer)
        m_contourLayer->finish();
    for (const ProductContourSet &set : std::as_const(m_productContours)) {
        if (set.layer)
            set.layer->finish();
        if (set.sliceLayer)
            set.sliceLayer->finish();
    }
    for (const ExternalMap &map : std::as_const(m_externalMaps))
        for (const auto &placed : map.placed)
            if (placed.second.layer)
                placed.second.layer->finish();
}

void vtkWindowCube::setupContourTool()
{
    m_actContours = ui->menuTools->addAction(u"Show Contours"_s);
    m_actContours->setCheckable(true);
    m_actContours->setToolTip(
            u"Contours of the 2D Slice or of a map shown in a pane. The source, the levels, "
            u"the colours and the rest are in Inspector ▸ Parameters. Turning it off hides "
            u"them."_s);

    // The same entry the image window's Tools menu has (the block's Export button runs it too).
    m_actExportContours = ui->menuTools->addAction(u"Export Contour Lines…"_s);
    m_actExportContours->setToolTip(
            u"Write the contour lines drawn on the slice or on a map (not the image itself) as a "
            u"ds9 region file (a polygon per line, with its colour and width) or as a table of "
            u"vertices, in the sky frame of the window or in pixels."_s);
    QObject::connect(m_actExportContours, &QAction::triggered, this,
                     &vtkWindowCube::exportContours);

    m_contourBlock = new ContourToolBlock(
            u"Write the contour lines of the source picked (not the image itself) as a ds9 "
            u"region file (a polygon per line, with its colour and width) or as a table of "
            u"vertices. The PV diagram's are written in its own pixels."_s,
            this);
    m_contourBlock->hide();
    m_contourPanel = m_contourBlock->panel();
    QObject::connect(m_actContours, &QAction::toggled, this,
                     &vtkWindowCube::onContoursActionToggled);
    QObject::connect(m_contourBlock, &ContourToolBlock::showToggled, this,
                     &vtkWindowCube::setEditedContoursShown);
    QObject::connect(m_contourBlock, &ContourToolBlock::targetPicked, this,
                     [this]() { showEditedContourSet(); });
    QObject::connect(m_contourBlock, &ContourToolBlock::deleteRequested, this,
                     &vtkWindowCube::deleteEditedContourSet);
    QObject::connect(m_contourBlock, &ContourToolBlock::exportRequested, this,
                     &vtkWindowCube::exportContours);
    QObject::connect(m_contourPanel, &ContourSettingsPanel::changed, this,
                     &vtkWindowCube::onContourPanelChanged);
    QObject::connect(m_contourPanel, &ContourSettingsPanel::estimateRequested, this,
                     &vtkWindowCube::estimateContourNoise);
}

// ── What is edited ───────────────────────────────────────────────────────────

const vc::Target *vtkWindowCube::editedContourTarget() const
{
    return m_contourBlock ? m_contourBlock->current() : nullptr;
}

vtkWindowCube::ProductContourSet *vtkWindowCube::productContourSet(const QString &productId)
{
    for (ProductContourSet &set : m_productContours)
        if (set.productId == productId)
            return &set;
    return nullptr;
}

ContourLayer *vtkWindowCube::editedContourLayer()
{
    const vc::Target *t = editedContourTarget();
    if (!t)
        return nullptr;
    if (t->kind == vc::Target::Kind::Slice)
        return m_contourLayer.get();
    if (t->kind == vc::Target::Kind::AddedMap) {
        const ExternalMap *em = externalMap(t->id);
        return em ? em->layer.get() : nullptr;
    }
    if (t->kind == vc::Target::Kind::Pv) {
        PvDiagramWidget *pv = this->pvWidgetFor(t->id);
        return pv ? pv->contourLayer() : nullptr;
    }
    const ProductContourSet *set = productContourSet(t->id);
    return set ? set->layer.get() : nullptr;
}

vtkImageData *vtkWindowCube::contourDataOf(const ContourLayer *layer) const
{
    if (layer == m_contourLayer.get())
        return sliceImageOf(this->remoteSliceDisplaySource.GetPointer());
    for (const ExternalMap &em : std::as_const(m_externalMaps))
        if (em.layer.get() == layer)
            return em.image;
    if (const PvDiagramWidget *pv = this->pvOwningContourLayer(layer))
        return pv->contourImage();
    for (const ProductContourSet &set : m_productContours)
        if (set.layer.get() == layer)
            return set.data;
    return nullptr;
}

int vtkWindowCube::contourPaneSlot(const QString &productId) const
{
    if (productId.isEmpty())
        return -1;
    const auto shows = [&](int i) {
        return m_slots[i].view.kind == ViewId::Product && m_slots[i].view.productId == productId
                && m_paneViews[i] && m_paneProductId[i] == productId && m_slots[i].frame
                && m_slots[i].frame->isVisible();
    };
    // A map shown in two panes has its contours on the one being worked in,
    // else on the first.
    if (m_activePane >= 0 && m_activePane < 4 && shows(m_activePane))
        return m_activePane;
    for (int i = 0; i < 4; ++i)
        if (shows(i))
            return i;
    return -1;
}

QString vtkWindowCube::activeContourProduct() const
{
    if (m_activePane < 0 || m_activePane > 3)
        return {};
    const PaneView &v = m_slots[m_activePane].view;
    if (v.kind != ViewId::Product || !m_products2d.contains(v.productId))
        return {};
    return contourPaneSlot(v.productId) == m_activePane ? v.productId : QString();
}

PvDiagramWidget *vtkWindowCube::pvOwningContourLayer(const ContourLayer *layer) const
{
    for (auto it = m_pvEntries.cbegin(); it != m_pvEntries.cend(); ++it)
        if (it->widget && it->widget->ownsContourLayer(layer))
            return it->widget.data();
    return nullptr;
}

bool vtkWindowCube::pvPaneActive() const
{
    return !this->activePanePvId().isEmpty();
}

void vtkWindowCube::renderContourViews(const QString &productId)
{
    if (this->sliceWin)
        this->sliceWin->Render();
    const int slot = contourPaneSlot(productId);
    if (slot >= 0 && m_paneViews[slot])
        m_paneViews[slot]->render();
}

void vtkWindowCube::dropProductContourSet(int index)
{
    if (index < 0 || index >= m_productContours.size())
        return;
    // Every placed copy of the set goes: the one on the pane and the one on the
    // slice. Each is taken off its renderer first and the views are drawn again,
    // so no frame keeps the lines of a map that is gone.
    const QString removedId = m_productContours.at(index).productId;
    const int slot = contourPaneSlot(removedId);
    ProductContourSet &set = m_productContours[index];
    set.layer->attach(nullptr);
    if (set.sliceLayer)
        set.sliceLayer->attach(nullptr);
    const bool onSlice = static_cast<bool>(set.sliceLayer);
    m_productContours.remove(index);   // frees the layers and the map's pixels
    if (onSlice && this->sliceWin)
        this->sliceWin->Render();
    if (slot >= 0 && m_paneViews[slot])
        m_paneViews[slot]->render();
    this->releaseContoursToolIfIdle(vc::Target::Kind::Product, removedId);
}

int vtkWindowCube::contourSetCount() const
{
    // Sets that EXIST, drawn or hidden: a hidden one comes back with the tool.
    int n = (m_sliceContoursStarted && m_contourLayer) ? 1 : 0;
    n += int(m_productContours.size());
    for (auto it = m_externalMaps.cbegin(); it != m_externalMaps.cend(); ++it)
        if (it->layer)
            ++n;
    for (auto it = m_pvEntries.cbegin(); it != m_pvEntries.cend(); ++it)
        if (it->widget && it->widget->hasContours())
            ++n;
    return n;
}

void vtkWindowCube::releaseContoursToolIfIdle(vc::Target::Kind removedKind, const QString &removedId)
{
    // Queued: this is reached from loops over the sets, and turning the tool off walks them.
    QTimer::singleShot(0, this, [this, removedKind, removedId]() {
        if (!m_actContours || !m_actContours->isChecked())
            return;
        if (!vc::contoursToolGoesOffAfterRemoval(this->contourSetCount(), this->editedContourTarget(),
                                                 removedKind, removedId))
            return;
        // An off, not a press: with no set shown on the source in use, a press would start
        // that source's contours instead (onContoursActionToggled).
        const QScopedValueRollback<bool> off(m_contoursGateUnarm, true);
        m_actContours->setChecked(false);
    });
}

// ── The "Contours of" box ────────────────────────────────────────────────────

void vtkWindowCube::refreshContourTargets(bool standOnSlice, const QString &standOnProduct)
{
    // A map that was removed takes its set with it.
    for (int i = m_productContours.size() - 1; i >= 0; --i)
        if (!m_products2d.contains(m_productContours.at(i).productId))
            this->dropProductContourSet(i);
    if (!m_contourBlock)
        return;

    QVector<vc::ProductSetInfo> sets;
    for (const ProductContourSet &set : std::as_const(m_productContours)) {
        vc::ProductSetInfo info;
        info.productId = set.productId;
        info.setKey = set.layer.get();
        info.visible = set.layer && set.layer->visible();
        sets.append(info);
    }
    const bool hadTarget = editedContourTarget() != nullptr;
    const vc::Target before = hadTarget ? *editedContourTarget() : vc::Target{};

    // The maps a pane shows, then the maps that have a set but are not on screen.
    QVector<vc::ProductInfo> products;
    const auto listed = [&products](const QString &id) {
        for (const auto &p : std::as_const(products))
            if (p.id == id)
                return true;
        return false;
    };
    for (int i = 0; i < 4; ++i) {
        const PaneView &v = m_slots[i].view;
        // The Channels pane (the slice's channels while a map is the slice's
        // backdrop) is a map like the others: its own set, following the channel.
        // An added map is a product too, but has its own kind of line (below).
        if (v.kind != ViewId::Product
            || !m_products2d.contains(v.productId) || contourPaneSlot(v.productId) != i
            || listed(v.productId) || m_externalMaps.contains(v.productId))
            continue;
        products.append({ v.productId, m_products2d.value(v.productId).label, true });
    }
    for (const vc::ProductSetInfo &set : std::as_const(sets))
        if (!listed(set.productId))
            products.append({ set.productId, m_products2d.value(set.productId).label, false });

    // The maps added from files, in a stable order.
    QVector<vc::ProductInfo> added;
    QVector<vc::ProductSetInfo> addedSets;
    QList<QString> addedIds = m_externalMaps.keys();
    std::sort(addedIds.begin(), addedIds.end(), [this](const QString &a, const QString &b) {
        return m_externalMaps[a].record.label < m_externalMaps[b].record.label;
    });
    for (const QString &id : std::as_const(addedIds)) {
        const ExternalMap &em = m_externalMaps[id];
        // Every added map is a source, shown or not: its lines go over the slice
        // and the other maps whether or not a pane has the map itself.
        added.append({ id, em.record.label, contourPaneSlot(id) >= 0 });
        if (em.layer)
            addedSets.append({ id, em.layer.get(), em.contoursOn });
    }

    auto targets = vc::cubeContourTargets(
            slice2dVisible(), m_sliceContoursStarted,
            m_contourLayer && m_contourLayer->visible(), products, sets);
    targets += vc::addedMapContourTargets(added, addedSets);
    // The PV diagrams, after the maps, in the order they were cut, while they are there.
    QList<QPair<int, QString>> pvOrder;
    for (auto it = m_pvEntries.cbegin(); it != m_pvEntries.cend(); ++it)
        if (it->widget)
            pvOrder.append({ it->number, it.key() });
    std::sort(pvOrder.begin(), pvOrder.end());
    for (const auto &entry : std::as_const(pvOrder)) {
        const PvDiagramWidget *pv = this->pvWidgetFor(entry.second);
        targets += vc::pvContourTargets(entry.second, pv != nullptr, pvPaneSlot(entry.second) >= 0,
                                        pv && pv->hasContours(), pv && pv->contoursVisible(),
                                        pvpath::diagramLabel(entry.first));
    }
    QString prefer = activeContourProduct();
    if (prefer.isEmpty())
        prefer = this->activePanePvId();
    int show = vc::cubeTargetToShow(
            targets, hadTarget ? vc::cubeTargetOfSource(targets, before) : -1, prefer);
    if (standOnSlice) {
        for (int i = 0; i < targets.size(); ++i)
            if (targets.at(i).kind == vc::Target::Kind::Slice)
                show = i;
    }
    if (const int at = vc::targetOfProduct(targets, standOnProduct); at >= 0)
        show = at;
    m_contourBlock->setTargets(targets, show);

    // The panel is redone only when what it shows may have changed: a pane
    // moved or a set hidden must not wipe what is being typed.
    const vc::Target *now = editedContourTarget();
    const bool same = hadTarget && now && now->kind == before.kind && now->id == before.id
            && now->hasSet == before.hasSet && now->key == before.key;
    if (!same)
        showEditedContourSet();
    else if (now)
        m_contourBlock->setShown(now->visible);
}

void vtkWindowCube::showEditedContourSet()
{
    if (!m_contourBlock)
        return;
    const vc::Target *t = editedContourTarget();
    ContourLayer *layer = editedContourLayer();
    const bool slice = t && t->kind == vc::Target::Kind::Slice;
    const PvDiagramWidget *pv = (t && t->kind == vc::Target::Kind::Pv && t->hasSet)
            ? this->pvWidgetFor(t->id) : nullptr;
    if (pv) {
        QString text = pv->contourProblem();
        if (!pv->contourNote().isEmpty()) {
            const QString why = pv->contourNote().left(1).toUpper() + pv->contourNote().mid(1);
            text = text.isEmpty() ? why : why + u"\n"_s + text;
        }
        m_contourBlock->showSettings(pv->contourSettings(), text, true);
    } else if (slice && m_contourLayer) {
        // Before it is started this is the levels it will start from: editable.
        m_contourBlock->showSettings(m_contourLayer->settings(), m_contourLayer->problem(), true);
    } else if (layer) {
        QString text = layer->problem();
        QString note;
        if (const ProductContourSet *set = productContourSet(t->id))
            note = set->note;
        else if (const ExternalMap *em = externalMap(t->id))
            note = em->styleNote;
        if (!note.isEmpty()) {
            const QString why = note.left(1).toUpper() + note.mid(1);
            text = text.isEmpty() ? why : why + u"\n"_s + text;
        }
        m_contourBlock->showSettings(layer->settings(), text, true);
    } else {
        // Nothing made yet (or deleted): the settings of the set that was shown
        // before must not be taken over by this one.
        m_contourBlock->showSettings(
                vc::Settings{},
                t ? u"No contours of this source yet: tick Show contours to draw them."_s
                  : QString(),
                false);
    }
    m_contourBlock->setShown(t ? t->visible : false);
    m_contourBlock->setDeletable(t && t->hasSet);
    this->applyMomentToolGate();   // Export Contour Lines… follows what is drawn
}

bool vtkWindowCube::contoursToExport()
{
    if (!m_actContours || !m_actContours->isChecked())
        return false;
    const ContourLayer *layer = editedContourLayer();
    return layer && layer->hasInput() && layer->visible();
}

// ── Starting, showing, deleting ──────────────────────────────────────────────

void vtkWindowCube::startSliceContours()
{
    if (!m_contourLayer)
        return;
    // Only the first time (a set the user hid and shows again keeps what it had),
    // and only while the levels are still the stock Count ones and no bound was
    // typed: whatever the user chose or typed wins.
    const bool first = !m_sliceContoursStarted;
    m_sliceContoursStarted = true;
    // The sigma of the slice on screen and the pixel scale are looked at now:
    // the levels may be in sigma.
    vc::Settings s = m_contourLayer->settings();
    vtkImageData *image = sliceImageOf(this->remoteSliceDisplaySource.GetPointer());
    if (s.levelMode == vc::LevelMode::Sigma && !(s.sigma > 0.0) && image)
        s.sigma = ContourLayer::noiseOf(image);
    if (first && !m_contourBoundsTyped && s.levelMode == vc::LevelMode::Count) {
        // The noise is the cube's when Estimate Noise measured it (median over
        // channels), else this channel's own; both in the unit on display.
        double noise = m_noiseSigma;
        if (!(noise > 0.0) && image)
            noise = ContourLayer::noiseOf(image);
        double slice[2] = { 0.0, 0.0 };
        if (this->lutSlice)
            this->lutSlice->GetTableRange(slice);
        const vc::Settings start =
                vc::sliceStartSettings(s, m_sliceRangeLocked, { slice[0], slice[1] }, noise);
        // The panel shows nine digits: two bounds must stay two numbers.
        if (QString::number(start.lower, 'g', 9).toDouble()
            < QString::number(start.upper, 'g', 9).toDouble())
            s = start;
    }
    this->applyContourPixelScale();
    m_contourLayer->setSettings(s);
    m_contourLayer->setVisible(true);
}

void vtkWindowCube::startProductContours(const QString &productId)
{
    if (ProductContourSet *set = productContourSet(productId)) {
        set->layer->setVisible(true);   // started before, hidden since
        return;
    }
    const int slot = contourPaneSlot(productId);
    const auto product = m_products2d.constFind(productId);
    if (slot < 0 || product == m_products2d.constEnd())
        return;
    vtkImageData *data = m_paneViews[slot]->imageData();
    vtkRenderer *ren = m_paneViews[slot]->renderer();
    if (!data || !ren)
        return;

    ProductContourSet set;
    set.productId = productId;
    set.data = data;
    set.layer = std::make_shared<ContourLayer>();
    set.layer->attach(ren);
    set.layer->setInputData(data);
    // The pane draws the map in its own pixels, one of them being its spacing.
    const double spacing = data->GetSpacing()[0] > 0.0 ? data->GetSpacing()[0] : 1.0;
    set.layer->setPixelScale(spacing, arcsecPerCubePixel(this->remoteDatasetCdelt) * spacing);
    // Radio contours are multiples of the noise of this map (3, 5, 10 and 20
    // sigma, and -3 sigma dashed); where sigma says nothing about it (a moment
    // that is zero outside its mask, a simulated field) the levels are
    // logarithmic between percentiles of the positive values, and the note says so.
    const bool radio = vc::isRadioUnit(product->unit) || std::isfinite(m_beamMajorDeg);
    // The pane's own colour range is what the fallback levels span.
    set.layer->setSettings(vc::defaultSettings(ContourLayer::statsOf(data), radio, &set.note,
                                               m_paneViews[slot]->rangeMin(),
                                               m_paneViews[slot]->rangeMax()));
    set.layer->setVisible(true);
    m_productContours.append(set);
    this->syncProductContours();
}

void vtkWindowCube::startPvContours(const QString &productId)
{
    // The set is the diagram's own (PvDiagramWidget); it starts with the usual
    // levels for the diagram's pixels the first time it is shown.
    if (PvDiagramWidget *pv = this->pvWidgetFor(productId); pv && pv->hasData())
        pv->setContoursVisible(true);
}

void vtkWindowCube::dropPvContourSet(const QString &productId)
{
    // The diagram draws the lines itself (QCPCurve) and the engine is not on any
    // renderer, so there is no copy to detach: deleting the set takes the curves
    // off the plot, replots it and frees the engine.
    if (PvDiagramWidget *pv = this->pvWidgetFor(productId); pv && pv->hasContours())
        pv->deleteContours();
    this->releaseContoursToolIfIdle(vc::Target::Kind::Pv, productId);
}

void vtkWindowCube::setEditedContoursShown(bool on)
{
    const vc::Target *picked = editedContourTarget();
    if (!picked)
        return;
    const vc::Target t = *picked;
    if (t.kind == vc::Target::Kind::Slice) {
        if (on)
            startSliceContours();
        else if (m_contourLayer)
            m_contourLayer->setVisible(false);
    } else if (t.kind == vc::Target::Kind::Product) {
        if (on)
            startProductContours(t.id);
        else if (ProductContourSet *set = productContourSet(t.id))
            set->layer->setVisible(false);
    } else if (t.kind == vc::Target::Kind::AddedMap) {
        if (on)
            this->startExternalMapContours(t.id);
        else
            this->setExternalMapContoursShown(t.id, false);
    } else if (t.kind == vc::Target::Kind::Pv) {
        if (on)
            startPvContours(t.id);
        else if (PvDiagramWidget *pv = this->pvWidgetFor(t.id))
            pv->setContoursVisible(false);
    }
    this->syncProductContours();
    // A set just made has settings to show; a hidden one is listed as such.
    this->refreshContourTargets(false, t.id);
    this->showEditedContourSet();
    this->renderContourViews(t.id);
}

void vtkWindowCube::deleteEditedContourSet()
{
    const vc::Target *picked = editedContourTarget();
    if (!picked || !picked->hasSet)
        return;
    const vc::Target t = *picked;
    if (t.kind == vc::Target::Kind::Slice) {
        // The slice's set goes back to what it was before it was first shown:
        // the next time it is turned on it starts from the data's own range.
        m_contourLayer->setVisible(false);
        vc::Settings fresh;
        fresh.count = this->level;
        m_contourLayer->setSettings(fresh);
        m_contourBoundsInitialised = false;
        m_contourBoundsTyped = false;   // the bounds are the data's again
        m_sliceContoursStarted = false;
        this->refreshContourBoundsFromData();
    } else if (t.kind == vc::Target::Kind::AddedMap) {
        this->deleteExternalMapContours(t.id);
    } else if (t.kind == vc::Target::Kind::Pv) {
        this->dropPvContourSet(t.id);
    } else {
        for (int i = 0; i < m_productContours.size(); ++i)
            if (m_productContours.at(i).productId == t.id) {
                this->dropProductContourSet(i);
                break;
            }
    }
    this->refreshContourTargets();
    this->showEditedContourSet();
    this->statusBar()->showMessage(u"Deleted the contours of %1."_s.arg(t.name), 4000);
    this->renderContourViews(t.id);
    // The last set is gone: so is the lit button (#969).
    this->releaseContoursToolIfIdle(t.kind, t.id);
}

vtkWindowCube::ContourSource vtkWindowCube::activeContourSource() const
{
    // The map of the pane the user is working in, else the slice, else the first
    // map shown.
    ContourSource source;
    source.product = activeContourProduct();
    if (!source.product.isEmpty())
        return source;
    source.pvId = activePanePvId();
    source.pv = !source.pvId.isEmpty();
    source.slice = !source.pv && slice2dVisible();
    for (int i = 0; i < 4 && !source.pv && !source.slice && source.product.isEmpty(); ++i) {
        const QString &id = m_slots[i].view.productId;
        if (m_slots[i].view.kind == ViewId::Product && m_products2d.contains(id)
            && contourPaneSlot(id) == i)
            source.product = id;
    }
    // The diagram alone on screen is a source like any other.
    if (!source.pv && source.product.isEmpty() && !source.slice) {
        // The current PV when it is on screen, else the first that is.
        if (pvPaneSlot() >= 0)
            source.pvId = m_pvProductId;
        else
            for (auto it = m_pvEntries.cbegin(); it != m_pvEntries.cend() && source.pvId.isEmpty(); ++it)
                if (pvPaneSlot(it.key()) >= 0)
                    source.pvId = it.key();
        source.pv = !source.pvId.isEmpty();
    }
    return source;
}

bool vtkWindowCube::contourSourceShown(const ContourSource &source) const
{
    if (!source.product.isEmpty()) {
        const auto added = m_externalMaps.constFind(source.product);
        if (added != m_externalMaps.constEnd())
            return added->layer && added->contoursOn;
        for (const ProductContourSet &set : m_productContours)
            if (set.productId == source.product)
                return set.layer && set.layer->visible();
        return false;
    }
    if (source.pv) {
        const PvDiagramWidget *pv = this->pvWidgetFor(source.pvId);
        return pv && pv->hasContours() && pv->contoursVisible();
    }
    return source.slice && m_sliceContoursStarted && m_contourLayer && m_contourLayer->visible();
}

void vtkWindowCube::startContourSource(const ContourSource &source)
{
    // A set that exists keeps the visibility it had: one the user hid is not
    // brought back by turning the tool off and on.
    if (!source.product.isEmpty()) {
        if (ExternalMap *em = externalMap(source.product)) {
            if (!em->layer)
                this->startExternalMapContours(source.product);
        } else if (!productContourSet(source.product)) {
            this->startProductContours(source.product);
        }
    } else if (source.pv) {
        if (const PvDiagramWidget *pv = this->pvWidgetFor(source.pvId); pv && !pv->hasContours())
            this->startPvContours(source.pvId);
    } else if (source.slice && !m_sliceContoursStarted) {
        this->startSliceContours();
    }
}

void vtkWindowCube::onContoursActionToggled(bool on)
{
    if (m_contoursActionGuard)
        return;
    if (!on && !m_contoursGateUnarm) {
        // The press was on a tool that is on. When the source in use has no set
        // shown, the user asks for its contours, not for the tool to go off.
        const ContourSource source = this->activeContourSource();
        if (vc::showContoursPress(true, source.any(), this->contourSourceShown(source))
            == vc::ShowContoursPress::StartSource) {
            {
                const QScopedValueRollback<bool> guard(m_contoursActionGuard, true);
                m_actContours->setChecked(true);
            }
            // Shown if it was started and hidden since; the other sets stay as they are.
            if (externalMap(source.product))
                this->startExternalMapContours(source.product);
            else if (!source.product.isEmpty())
                this->startProductContours(source.product);
            else if (source.pv)
                this->startPvContours(source.pvId);
            else
                this->startSliceContours();
            this->syncProductContours();
            this->refreshContourTargets(source.slice,
                                        source.pv ? source.pvId : source.product);
            if (m_contourBlock)
                this->claimToolSettings(u"Contours"_s, m_contourBlock);
            this->renderContourViews(source.pv ? source.pvId : source.product);
            return;
        }
    }
    this->setContoursToolOn(on);
}

void vtkWindowCube::setContoursToolOn(bool on)
{
    if (on) {
        // What the tool hid when it was turned off comes back.
        const QStringList hidden = m_contourSetsHiddenByTool;
        m_contourSetsHiddenByTool.clear();
        for (const QString &mark : hidden) {
            if (mark == kSliceMark) {
                if (m_sliceContoursStarted && m_contourLayer)
                    m_contourLayer->setVisible(true);
            } else if (ExternalMap *em = externalMap(mark)) {
                if (em->layer)
                    this->setExternalMapContoursShown(mark, true);
            } else if (mark.startsWith(kPvMark)) {
                PvDiagramWidget *pv = this->pvWidgetFor(mark.mid(kPvMark.size()));
                if (pv && pv->hasContours())
                    pv->setContoursVisible(true);
            } else if (ProductContourSet *set = productContourSet(mark)) {
                set->layer->setVisible(true);
            }
        }
        // And one source is started if it has no contours yet.
        const ContourSource source = this->activeContourSource();
        this->startContourSource(source);
        const QString product = source.product;
        const bool slice = source.slice;
        const bool pv = source.pv;
        this->syncProductContours();
        this->refreshContourTargets(slice, product.isEmpty() && pv ? source.pvId : product);
        if (m_contourBlock)
            this->claimToolSettings(u"Contours"_s, m_contourBlock);
    } else {
        m_contourSetsHiddenByTool.clear();
        if (m_sliceContoursStarted && m_contourLayer && m_contourLayer->visible()) {
            m_contourSetsHiddenByTool << kSliceMark;
            m_contourLayer->setVisible(false);
        }
        for (ProductContourSet &set : m_productContours)
            if (set.layer->visible()) {
                m_contourSetsHiddenByTool << set.productId;
                set.layer->setVisible(false);
            }
        for (auto it = m_externalMaps.begin(); it != m_externalMaps.end(); ++it)
            if (it->layer && it->contoursOn) {
                m_contourSetsHiddenByTool << it.key();
                it->contoursOn = false;
            }
        this->refreshExternalContours();
        for (auto it = m_pvEntries.cbegin(); it != m_pvEntries.cend(); ++it)
            if (it->widget && it->widget->contoursVisible()) {
                m_contourSetsHiddenByTool << kPvMark + it.key();
                it->widget->setContoursVisible(false);
            }
        this->syncProductContours();
        this->refreshContourTargets();
        this->releaseToolSettings(u"Contours"_s);
        this->refreshToolSettingsPanel(/*reveal=*/false);
    }
    this->renderContourViews();
    for (const ProductContourSet &set : std::as_const(m_productContours))
        this->renderContourViews(set.productId);
    this->applyMomentToolGate();   // Export Contour Lines… needs the tool on
}

// ── The sets on the panes ────────────────────────────────────────────────────

void vtkWindowCube::syncProductContours()
{
    if (m_productContours.isEmpty())
        return;
    // The maps on the slice's own pixel grid get a copy of their set on the slice.
    QSet<QString> onGrid;
    for (const auto &c : sliceBackdropCandidates())
        onGrid.insert(c.first);
    vtkRenderer *sliceRen = this->sliceWin ? this->sliceWin->GetRenderers()->GetFirstRenderer()
                                           : nullptr;
    for (ProductContourSet &set : m_productContours) {
        const int slot = contourPaneSlot(set.productId);
        vtkRenderer *ren = slot >= 0 ? m_paneViews[slot]->renderer() : nullptr;
        vtkImageData *image = slot >= 0 ? m_paneViews[slot]->imageData() : nullptr;
        set.layer->attach(ren);   // nullptr takes it off a pane that no longer shows the map
        if (image && image != set.data.GetPointer()) {
            // The map was computed again under the same name: follow its pixels.
            set.data = image;
            set.layer->setInputData(image);
            if (set.sliceLayer)
                set.sliceLayer->setInputData(image);
        }
        const bool wantSlice = image && sliceRen && onGrid.contains(set.productId)
                && set.layer->visible();
        if (!wantSlice) {
            if (set.sliceLayer) {
                // The copy on the slice goes as soon as it is not wanted (the map
                // left its pane, was hidden or is no longer on the slice's grid).
                set.sliceLayer->attach(nullptr);
                set.sliceLayer.reset();
                if (this->sliceWin)
                    this->sliceWin->Render();
            }
            continue;
        }
        if (!set.sliceLayer) {
            set.sliceLayer = std::make_shared<ContourLayer>();
            set.sliceLayer->attach(sliceRen);
            set.sliceLayer->setInputData(set.data);
            const double spacing =
                    set.data->GetSpacing()[0] > 0.0 ? set.data->GetSpacing()[0] : 1.0;
            set.sliceLayer->setPixelScale(
                    spacing, arcsecPerCubePixel(this->remoteDatasetCdelt) * spacing);
            set.sliceLayer->setSettings(set.layer->settings());
            set.sliceLayer->setVisible(true);
        }
    }
}

// ── Editing ──────────────────────────────────────────────────────────────────

void vtkWindowCube::applyContourPixelScale()
{
    if (!m_contourLayer)
        return;
    // World units per cube pixel along the slice: 1 when the slice is drawn on
    // the cube's own pixels, more when it is a strided view of a large one.
    double worldPerPixel = 1.0;
    if (const auto placement = this->regionPlacement(this->sliceWin.GetPointer())) {
        const double perWorld = placement->cubePerWorld();
        if (std::isfinite(perWorld) && perWorld > 0.0)
            worldPerPixel = 1.0 / perWorld;
    }
    m_contourLayer->setPixelScale(worldPerPixel, arcsecPerCubePixel(this->remoteDatasetCdelt));
}

void vtkWindowCube::applyAddedMapSettings(const ContourLayer *layer, const vc::Settings &s)
{
    // The set of an added map is drawn in several views, each with a copy.
    for (ExternalMap &em : m_externalMaps) {
        if (em.layer.get() != layer)
            continue;
        for (auto &placed : em.placed)
            placed.second.layer->setSettings(s);
        this->refreshExternalContours(/*renderNow=*/true);
    }
}

void vtkWindowCube::onContourPanelChanged()
{
    ContourLayer *layer = editedContourLayer();
    if (!layer || !m_contourPanel)
        return;
    const bool slice = layer == m_contourLayer.get();
    PvDiagramWidget *pv = this->pvOwningContourLayer(layer);
    vc::Settings s = m_contourPanel->settings();
    const vc::Settings before = layer->settings();
    // Typing a bound claims it: the data-driven initialisation must not
    // overwrite the user's own numbers if the preview lands afterwards.
    // Only the slice's own bounds feed the slice's initialisation and the timeline.
    if (slice && (!sameBound(s.lower, before.lower) || !sameBound(s.upper, before.upper))) {
        m_contourBoundsInitialised = true;
        m_contourBoundsTyped = true;   // the user's, as against the data's (the timeline keeps them)
    }
    // Levels in sigma need a noise: start from the pixels' own.
    if (s.levelMode == vc::LevelMode::Sigma && !(s.sigma > 0.0)) {
        if (vtkImageData *image = contourDataOf(layer)) {
            s.sigma = ContourLayer::noiseOf(image);
            m_contourPanel->setSettings(s);
        }
    }
    if (slice)
        this->applyContourPixelScale();
    // The diagram draws its own lines: it takes the settings, not the layer.
    m_contourPanel->setProblem(pv ? pv->setContourSettings(s) : layer->setSettings(s));
    QString product;
    for (ProductContourSet &set : m_productContours)
        if (set.layer.get() == layer) {
            product = set.productId;
            if (set.sliceLayer)
                set.sliceLayer->setSettings(s);
        }
    this->applyAddedMapSettings(layer, s);
    this->renderContourViews(product);
}

void vtkWindowCube::estimateContourNoise()
{
    ContourLayer *layer = editedContourLayer();
    if (!layer || !m_contourPanel)
        return;
    const bool slice = layer == m_contourLayer.get();
    PvDiagramWidget *pv = this->pvOwningContourLayer(layer);
    vtkImageData *image = contourDataOf(layer);
    const double sigma = image ? ContourLayer::noiseOf(image) : 0.0;
    if (!(sigma > 0.0)) {
        this->statusBar()->showMessage(u"The noise could not be measured: type it."_s, 6000);
        return;
    }
    vc::Settings s = m_contourPanel->settings();   // edits not applied yet are kept
    s.sigma = sigma;
    m_contourPanel->setSettings(s);
    if (slice)
        this->applyContourPixelScale();
    m_contourPanel->setProblem(pv ? pv->setContourSettings(s) : layer->setSettings(s));
    QString product;
    for (ProductContourSet &set : m_productContours)
        if (set.layer.get() == layer) {
            product = set.productId;
            if (set.sliceLayer)
                set.sliceLayer->setSettings(s);
        }
    this->applyAddedMapSettings(layer, s);
    this->statusBar()->showMessage(
            u"Noise σ = %1 (1.4826 × MAD of the pixels of %2)"_s.arg(sigma, 0, 'g', 6)
                    .arg(slice ? u"this channel"_s : pv ? u"this diagram"_s : u"this map"_s),
            8000);
    this->renderContourViews(product);
}

void vtkWindowCube::refreshContourBoundsFromData()
{
    // Only the first time: after that the layer holds the user's own numbers and
    // a later data update must not overwrite them.
    if (m_contourBoundsInitialised || !m_contourLayer)
        return;
    if (!(this->lowerBound < this->upperBound))
        return;
    vc::Settings s = m_contourLayer->settings();
    s.lower = this->lowerBound;
    s.upper = this->upperBound;
    // The panel shows the numbers with nine digits: they must still be two
    // different numbers when they come back from the text.
    if (!(QString::number(s.lower, 'g', 9).toDouble() < QString::number(s.upper, 'g', 9).toDouble()))
        return;
    m_contourBoundsInitialised = true;
    this->applyContourPixelScale();
    const QString problem = m_contourLayer->setSettings(s);
    // The panel shows the slice's numbers only while the box stands on the slice.
    const vc::Target *t = editedContourTarget();
    if (m_contourPanel && t && t->kind == vc::Target::Kind::Slice) {
        m_contourPanel->setSettings(s);
        m_contourPanel->setProblem(problem);
    }
    this->sliceWin->Render();
}

void vtkWindowCube::exportContours()
{
    // The set the box stands on: the slice's, or a map's on its pane.
    const vc::Target *t = editedContourTarget();
    ContourLayer *layer = editedContourLayer();
    vtkRenderWindow *win = this->sliceWin.GetPointer();
    if (t && t->kind == vc::Target::Kind::Pv) {
        // The diagram's lines are in its own pixels (the offset axis along x,
        // the rows along y), which belong to no sky and no cube: they are
        // written as such, with no WCS on offer.
        bool tooMany = false;
        vc::LineSource source = layer
                ? layer->lineSource(
                        [](double x, double y) { return std::array<double, 2>{ x, y }; },
                        vc::kMaxExportSegments, &tooMany)
                : vc::LineSource{};
        if (tooMany) {
            QMessageBox::information(this, u"Export Contour Lines"_s,
                                     u"These contours have more than %1 million segments, too "
                                     u"many to write: raise the lowest level, smooth the diagram "
                                     u"or draw fewer levels."_s.arg(vc::kMaxExportSegments / 1'000'000));
            return;
        }
        vc::exportContours(this, std::move(source),
                           { this->remoteBackendUrl, this->remoteBackendToken,
                             this->remoteSessionId, QString(), this->filepath },
                           QString());
        return;
    }
    if (t && t->kind == vc::Target::Kind::AddedMap) {
        // The map is on the cube's grid: its pixels are the cube's pixels.
        bool tooMany = false;
        vc::LineSource source = layer
                ? layer->lineSource(
                        [](double x, double y) { return std::array<double, 2>{ x, y }; },
                        vc::kMaxExportSegments, &tooMany)
                : vc::LineSource{};
        if (tooMany) {
            QMessageBox::information(this, u"Export Contour Lines"_s,
                                     u"These contours have more than %1 million segments, too "
                                     u"many to write: raise the lowest level, smooth the image or "
                                     u"draw fewer levels."_s.arg(vc::kMaxExportSegments / 1'000'000));
            return;
        }
        const QString addedFrame = ui->actionGalactic->isChecked()
                ? u"galactic"_s
                : (ui->actionEcliptic->isChecked() ? u"ecliptic"_s : u"fk5"_s);
        vc::exportContours(this, std::move(source),
                           { this->remoteBackendUrl, this->remoteBackendToken,
                             this->remoteSessionId, this->remoteDatasetId, this->filepath },
                           addedFrame);
        return;
    }
    if (t && t->kind == vc::Target::Kind::Product) {
        const int slot = contourPaneSlot(t->id);
        win = slot >= 0 && m_paneViews[slot] && m_paneViews[slot]->renderer()
                ? m_paneViews[slot]->renderer()->GetRenderWindow()
                : nullptr;
    }
    const auto placement = this->regionPlacement(win);
    if (!layer || !placement) {
        this->statusBar()->showMessage(
                u"There is nothing on screen to take these contours from."_s, 5000);
        return;
    }
    // The set's world to the cube's pixels (0-based), as the regions are.
    bool tooMany = false;
    vc::LineSource source = layer->lineSource(
            [placement](double x, double y) {
                const visivo::regions::Vec2 p = placement->toCube(x, y);
                return std::array<double, 2>{ p[0], p[1] };
            },
            vc::kMaxExportSegments, &tooMany);
    if (tooMany) {
        QMessageBox::information(this, u"Export Contour Lines"_s,
                                 u"These contours have more than %1 million segments, too many to "
                                 u"write: raise the lowest level, smooth the image or draw fewer "
                                 u"levels."_s.arg(vc::kMaxExportSegments / 1'000'000));
        return;
    }
    const QString frame = ui->actionGalactic->isChecked()
            ? u"galactic"_s
            : (ui->actionEcliptic->isChecked() ? u"ecliptic"_s : u"fk5"_s);
    vc::exportContours(this, std::move(source),
                       { this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
                         this->remoteDatasetId, this->filepath },
                       frame);
}
