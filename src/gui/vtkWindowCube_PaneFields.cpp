// vtkWindowCube_PaneFields.cpp
// Add Field on a pane that shows another variable of a gridded simulation output (issue #825),
// as a partial class of vtkWindowCube.
//
// Add Field has always put the other variables of the run in the window's own view: the 2-D
// slice and the 3-D box (vtkWindowCube_Fields.cpp). A pane that shows a variable (prs, vx2:
// vtkWindowCube_PaneVariables.cpp) takes added fields too. Each such pane keeps its own list,
// drawn over its plane by the same code the slice uses (FieldComposite.h: one compositor, one
// table per field, one bar per layer) and shown as the same layer cards. The 3-D box keeps the
// window's own view's fields.
//
// An added field's data is the window's record of that variable (a SimField in m_paneVars or in
// m_fields): read once, whichever panes use it, and let go with the rest when no pane and no
// combined view needs it (PaneVariables.h reconcile, which counts the lists). What a pane
// keeps for itself is the look: colour map, stretch, range, weight, by-value ramp, bar. The
// rules (which pane, what is offered, what is kept read, the layout tokens) are in PaneFields.h.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "FieldComposite.h"
#include "FieldSelection.h"
#include "Pane2DView.h"
#include "VolumeColorbar.h"
#include "WorkspaceChrome.h"
#include "app/VolumeSeries.h"
#include "vtk/ColorMaps.h"
#include "theme/VisivoTheme.h"

#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>   // Pane2DView::renderer() is inline in its header

#include <QDockWidget>   // WorkspaceChrome::inspectorDock() is inline in its header
#include <QScopedValueRollback>
#include <QStatusBar>
#include <QTimer>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace vf = visivo::fields;
namespace vp = visivo::panevars;
namespace pf = visivo::panefields;
namespace vs = visivo::volseries;

vp::SlotNames vtkWindowCube::shownPaneVariables() const
{
    vp::SlotNames names;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product)
            names[std::size_t(i)] = this->variableOfRow(m_slots[i].view.productId);
    return names;
}

int vtkWindowCube::fieldTargetSlot() const
{
    return pf::targetSlot(m_activePane, this->shownPaneVariables());
}

FieldLook *vtkWindowCube::fieldLook(int slot, const QString &name) const
{
    if (slot < 0)
        return this->fieldNamed(name);
    if (slot > 3)
        return nullptr;
    return m_paneFields[std::size_t(slot)].extraNamed(name);
}

vtkImageData *vtkWindowCube::fieldPlane(const QString &name) const
{
    const SimField *f = this->variableNamed(name);
    if (!f || m_displayedSliceIndex < 0)
        return nullptr;
    const auto plane = f->slices.constFind(this->fieldSliceKey(m_displayedSliceIndex));
    return plane != f->slices.constEnd() ? plane->Get() : nullptr;
}

QStringList vtkWindowCube::variablesInPaneFields() const
{
    pf::Lists lists;
    for (int i = 0; i < 4; ++i)
        lists[std::size_t(i)] = m_paneFields[std::size_t(i)].names();
    return pf::needed(lists, this->shownPaneVariables(),
                      visivo::panes::visibleSlots(m_paneCount, m_paneAppliedStacked));
}

QList<QPair<QString, QString>> vtkWindowCube::paneFieldsToAdd(int slot) const
{
    if (slot < 0 || slot > 3)
        return {};
    return pf::offered(m_siblingFieldList, this->filepath,
                       this->shownPaneVariables()[std::size_t(slot)],
                       m_paneFields[std::size_t(slot)].names());
}

// ── Adding and removing ─────────────────────────────────────────────────────

void vtkWindowCube::addPaneField(int slot, const QString &name, const QString &path)
{
    if (slot < 0 || slot > 3)
        return;
    PaneFieldState &st = m_paneFields[std::size_t(slot)];
    const QString base = this->shownPaneVariables()[std::size_t(slot)];
    if (base.isEmpty() || name == base || st.extraNamed(name) || !pf::mayAdd(int(st.extras.size()))) {
        this->statusBar()->showMessage(
                pf::whyNone(int(st.extras.size()), int(this->paneFieldsToAdd(slot).size())), 6000);
        return;
    }
    auto look = std::make_unique<FieldLook>();
    look->name = name;
    look->colourMap = QString::fromLatin1(vf::defaultMapFor(int(st.extras.size())));
    look->lut = vtkSmartPointer<vtkLookupTable>::New();
    st.extras.push_back(std::move(look));
    st.detail = name;
    // Its Session Data row (the FIELD row) exists, and the settings of the field just added are
    // the ones the dock shows.
    const QString row = this->ensureFieldRow(name, path, 0);
    if (!row.isEmpty() && m_workspaceChrome)
        m_workspaceChrome->selectSessionProduct(row);
    // Read once: a variable some pane or the combined view has read already is used as it is.
    m_variableErrors.remove(name);
    if (!this->variableNamed(name)) {
        this->statusBar()->showMessage(u"Adding the field %1..."_s.arg(name));
        this->wantVariable(name);
    } else {
        this->statusBar()->showMessage(u"Field %1 added."_s.arg(name), 4000);
        this->requestVariablePlanes();
    }
    this->queueVariableReconcile();   // saves the layout with the new list
    this->rebuildFieldsPanel();
    this->followFieldInLutPanel(name);
    this->updatePaneComposite(slot);
}

void vtkWindowCube::removePaneField(int slot, const QString &name)
{
    if (slot < 0 || slot > 3)
        return;
    PaneFieldState &st = m_paneFields[std::size_t(slot)];
    const auto it = std::find_if(st.extras.begin(), st.extras.end(),
                                 [&](const auto &e) { return e->name == name; });
    if (it == st.extras.end())
        return;
    if ((*it)->bar2d)
        (*it)->bar2d->deleteLater();
    st.extras.erase(it);
    if (st.detail == name)
        st.detail.clear();
    // The Colour map panel was on this field: it goes back to following the active pane.
    const bool wasBound = (m_lutPanelBound == LutPanelTarget::Field
                           || m_lutPanelWant == LutPanelTarget::Field)
            && m_lutPanelField == name && m_lutPanelFieldSlot == slot;
    this->releaseFieldFromLutEditors(name, slot);
    // Its record, planes and dataset go with the last pane that needs them (reconcile).
    this->queueVariableReconcile();
    this->updatePaneComposite(slot);
    this->rebuildFieldsPanel();
    if (wasBound)
        this->bindLutPanel(/*force=*/true);
}

void vtkWindowCube::reorderPaneFields(int slot, const QStringList &names)
{
    if (slot < 0 || slot > 3)
        return;
    PaneFieldState &st = m_paneFields[std::size_t(slot)];
    // @p names lists the pane's own variable too (it is the first card and stays so): orderLike
    // leaves it out, as it is not one of the added fields.
    if (!st.reorderTo(pf::orderLike(st.names(), names)))
        return;
    // The order is the compositing order: the picture (and the bars beside it) is redone, and
    // the layout saved with it.
    this->queuePaneComposite(slot);
    this->queueVariableReconcile();
}

void vtkWindowCube::forgetPaneField(const QString &name)
{
    for (int i = 0; i < 4; ++i) {
        this->removePaneField(i, name);
        m_pendingPaneFields[std::size_t(i)].removeAll(name);
        m_pendingPaneLooks[std::size_t(i)].removeIf([&](const pf::NamedLook &l) { return l.name == name; });
    }
    m_pendingMainFields.removeAll(name);
    m_pendingMainLooks.removeIf([&](const pf::NamedLook &l) { return l.name == name; });
}

// ── The picture ─────────────────────────────────────────────────────────────

void vtkWindowCube::updatePaneComposites()
{
    for (int i = 0; i < 4; ++i)
        if (!m_paneFields[std::size_t(i)].extras.empty() || (m_paneViews[i] && m_paneViews[i]->hasComposite()))
            this->updatePaneComposite(i);
}

void vtkWindowCube::queuePaneComposite(int slot)
{
    if (slot < 0 || slot > 3 || m_paneCompositeQueued[std::size_t(slot)])
        return;
    m_paneCompositeQueued[std::size_t(slot)] = true;
    // The table is touched several times by one change (map, range, invert): the picture is
    // drawn once, after them.
    QTimer::singleShot(0, this, [this, slot]() {
        m_paneCompositeQueued[std::size_t(slot)] = false;
        this->updatePaneComposite(slot);
        this->refreshFieldCards();   // the pane's own card shows its map
    });
}

void vtkWindowCube::updatePaneComposite(int slot)
{
    if (slot < 0 || slot > 3)
        return;
    Pane2DView *pv = m_paneViews[slot];
    if (!pv)
        return;
    PaneFieldState &st = m_paneFields[std::size_t(slot)];
    const QString base = this->shownPaneVariables()[std::size_t(slot)];
    const auto plain = [&]() {
        if (pv->hasComposite())
            pv->setComposite(nullptr);
        this->refreshPaneFieldBars(slot);
        pv->render();
    };
    // Only on a pane that shows its variable now (the product is mounted, not a state widget).
    const bool mounted = !base.isEmpty() && m_slots[slot].view.kind == ViewId::Product
            && m_paneProductId[slot] == m_slots[slot].view.productId && pv->lutInitialized();
    if (!mounted || m_displayedSliceIndex < 0) {
        if (pv->hasComposite())
            plain();
        return;
    }
    const QString key = this->fieldSliceKey(m_displayedSliceIndex);
    int shown = 0;
    bool missing = m_variablePlane.value(base, -1) != m_displayedSliceIndex;
    for (const auto &e : st.extras) {
        if (!e->shown)
            continue;
        ++shown;
        const SimField *rec = this->variableNamed(e->name);
        if (!rec || rec->datasetId.isEmpty() || !rec->slices.contains(key))
            missing = true;
    }
    if (shown == 0) {
        if (pv->hasComposite())
            plain();
        else
            this->refreshPaneFieldBars(slot);
        return;
    }
    if (missing) {
        this->requestVariablePlanes();
        // The plane alone is on screen until every plane of this slice is here: an older picture
        // would show another plane than the slider says.
        plain();
        return;
    }

    vf::ComposeRequest request;
    request.base.frame = pv->imageData();
    request.base.lut = pv->lookupTable();
    request.base.shown = st.mainShown;
    request.base.opacity = st.mainOpacity;
    request.layout = m_fieldLayout;
    request.rangeLocked = false;   // each plane re-seats an auto end; the pane's lock is its own
    request.seamColumn = [this](int width, double origin, double stride) {
        return this->fieldSeamColumn(width, origin, stride);
    };
    for (const auto &e : st.extras) {
        if (!e->shown)
            continue;
        vf::ExtraLayer layer;
        layer.look = e.get();
        layer.plane = this->fieldPlane(e->name);
        request.extras.push_back(layer);
    }
    const vf::ComposeResult composed = vf::composeLayers(request);
    if (composed.status != vf::ComposeResult::Status::Ok) {
        if (!composed.message.isEmpty())
            this->statusBar()->showMessage(composed.message, 8000);
        plain();
        return;
    }
    pv->setComposite(composed.image);
    this->refreshPaneFieldBars(slot);
    this->syncFieldEditorRanges();
    pv->render();
}

void vtkWindowCube::refreshPaneFieldBars(int slot)
{
    Pane2DView *pv = slot >= 0 && slot < 4 ? m_paneViews[slot] : nullptr;
    if (!pv || !pv->widget())
        return;
    PaneFieldState &st = m_paneFields[std::size_t(slot)];
    const QString base = this->shownPaneVariables()[std::size_t(slot)];
    // View > Colour Bars is the window's switch for every bar, the panes' too.
    const bool on = pv->hasComposite() && m_colourBarsShown;
    std::vector<vf::BarLayer> layers;
    {
        vf::BarLayer main;
        main.bar = &st.mainBar;
        main.lut = pv->lookupTable();
        main.mode = pv->scale();
        main.gamma = pv->gamma();
        main.lo = pv->rangeMin();
        main.hi = pv->rangeMax();
        main.title = this->variableTitle(base);
        main.wanted = on && st.mainShown && st.mainBarShown;
        layers.push_back(main);
    }
    for (const auto &e : st.extras) {
        vf::BarLayer layer;
        layer.bar = &e->bar2d;
        layer.lut = e->lut;
        layer.mode = e->scale;
        layer.gamma = e->scaleGamma;
        layer.lo = e->sliceRange[0];
        layer.hi = e->sliceRange[1];
        layer.title = this->variableTitle(e->name);
        layer.note = vf::autoEndsNote(e->lo, e->hi, u"plane"_s);
        layer.wanted = on && e->shown && e->barShown && e->sliceRangeKnown;
        layers.push_back(layer);
    }
    vf::showLayerBars(this, pv->widget(), layers);
    // The strip right of the picture is as wide as the bars in it.
    pv->refitForLut();
}

void vtkWindowCube::fieldLookChanged(int slot, FieldLook *look, bool rebuild3d)
{
    if (slot < 0) {
        this->fieldLookChanged(static_cast<SimField *>(look), rebuild3d);
        return;
    }
    Q_UNUSED(look);
    this->updatePaneComposite(slot);
}

// ── The section follows the active pane ─────────────────────────────────────

void vtkWindowCube::followFieldsContext()
{
    const int slot = this->fieldTargetSlot();
    const QString base = slot >= 0 ? this->shownPaneVariables()[std::size_t(slot)] : QString();
    if (slot == m_fieldsSlot && base == m_fieldsBase)
        return;
    this->rebuildFieldsPanel();
}

// ── Saved layouts and the next output of a series ───────────────────────────

QStringList vtkWindowCube::paneFieldTokens() const
{
    pf::Lists lists;
    for (int i = 0; i < 4; ++i)
        lists[std::size_t(i)] = m_paneFields[std::size_t(i)].names();
    return pf::layoutTokens(lists, m_pendingPaneFields);
}

void vtkWindowCube::applyPaneFieldTokens(const QStringList &tokens)
{
    for (int i = 0; i < 4; ++i) {
        const QStringList wanted = i < tokens.size() ? pf::decode(tokens[i]) : QStringList();
        m_pendingPaneFields[std::size_t(i)] = wanted;
        // A layout is the whole list of the pane: what it does not name goes (another layout, or
        // an older one with no fields, must not leave the previous extras on top).
        for (const QString &have : pf::unlisted(m_paneFields[std::size_t(i)].names(), wanted))
            this->removePaneField(i, have);
    }
}

namespace {
/// The colour maps this build has: a saved name outside them falls back to the default.
QStringList availableColourMaps()
{
    static const QStringList names = [] {
        QStringList out;
        for (const std::string &name : ColorMaps::GetColorMapNames())
            out << QString::fromStdString(name);
        return out;
    }();
    return names;
}

/// A saved look put on a field of a pane. A colour map this build lacks leaves the field's own.
void applySavedLook(FieldLook &field, const pf::NamedLook &saved)
{
    field.colourMap = pf::knownColourMap(saved.colourMap, availableColourMaps(), field.colourMap);
    field.scale = static_cast<LutScale::Mode>(saved.scale);
    field.scaleGamma = saved.gamma;
    // The stretch is the user's: the default one (log for a positive field over three decades) is
    // not chosen over it when the first plane arrives.
    field.scaleChosen = true;
    if (saved.opacity)
        field.opacity = *saved.opacity;
}
}   // namespace

QStringList vtkWindowCube::paneLookTokens() const
{
    const vp::SlotNames shown = this->shownPaneVariables();
    QStringList out;
    for (int i = 0; i < 4; ++i) {
        const auto slot = std::size_t(i);
        const PaneFieldState &st = m_paneFields[slot];
        QList<pf::NamedLook> looks;
        // The pane's own variable: as the pane shows it, else as it was last left (the pane is
        // not mounted yet, or the variable is still waiting for the run's list).
        const QString base = !shown[slot].isEmpty() ? shown[slot] : m_pendingVariablePanes[slot];
        if (!base.isEmpty()) {
            const Pane2DView *pv = m_paneViews[i];
            const bool mounted = !shown[slot].isEmpty() && pv && pv->lutInitialized()
                    && m_slots[i].view.kind == ViewId::Product
                    && m_paneProductId[slot] == m_slots[i].view.productId;
            pf::NamedLook own;
            own.name = base;
            if (mounted) {
                own.colourMap = pv->colorMapName();
                own.scale = static_cast<int>(pv->scale());
                own.gamma = pv->gamma();
                looks << own;
            } else if (const auto kept = m_variableLooks.lookOf(base); kept && (!kept->colourMap.isEmpty() || kept->scale != 0)) {
                own.colourMap = kept->colourMap;
                own.scale = kept->scale;
                own.gamma = kept->gamma;
                looks << own;
            }
        }
        for (const auto &e : st.extras) {
            pf::NamedLook look;
            look.name = e->name;
            look.colourMap = e->colourMap;
            look.scale = static_cast<int>(e->scale);
            look.gamma = e->scaleGamma;
            look.opacity = e->opacity;
            looks << look;
        }
        // A list still waiting for the run's list keeps the looks it came with.
        for (const QString &name : m_pendingPaneFields[slot])
            if (!pf::lookFor(looks, name))
                if (const auto kept = pf::lookFor(m_pendingPaneLooks[slot], name))
                    looks << *kept;
        out << pf::encodeLooks(looks);
    }
    return out;
}

void vtkWindowCube::applyPaneLookTokens(const QStringList &tokens, const QStringList &variables)
{
    for (int i = 0; i < 4; ++i) {
        const auto slot = std::size_t(i);
        m_pendingPaneLooks[slot] = pf::decodeLooks(i < tokens.size() ? tokens[i] : QString());
        // The pane's own variable keeps its look by name, as it does when it moves between panes
        // (#798): the pane takes it when its product is mounted. The layout is what the window
        // opens with (or the next output carries over), so its look replaces the one kept.
        const QString variable = i < variables.size() ? variables[i] : QString();
        const auto own = variable.isEmpty() ? std::nullopt
                                            : pf::lookFor(m_pendingPaneLooks[slot], variable);
        if (own) {
            // A map this build lacks leaves the variable's own (or the default at the mount); its
            // stretch is kept.
            vp::Look look = m_variableLooks.lookOf(variable).value_or(vp::Look{});
            look.colourMap = pf::knownColourMap(own->colourMap, availableColourMaps(), look.colourMap);
            look.scale = own->scale;
            look.gamma = own->gamma;
            m_variableLooks.remember(variable, look);
        }
        // Fields the pane already has are put to the layout's look now; the others when they are made.
        for (const auto &e : m_paneFields[slot].extras)
            if (const auto saved = pf::lookFor(m_pendingPaneLooks[slot], e->name))
                applySavedLook(*e, *saved);
        if (!m_paneFields[slot].extras.empty())
            this->queuePaneComposite(i);
    }
}

// ── The window's own view in a saved layout (#837) ──────────────────────────
// Its added fields (m_fields), their order and looks, and its slice's colour map and stretch are
// saved as the panes' are, with the same tokens and the same by-name looks. The fields wait for
// the run's list as a pane's do.

QString vtkWindowCube::mainFieldToken() const
{
    QStringList names;
    for (const auto &f : m_fields)
        names << f->name;
    // A list still waiting for the run's list keeps its names (a layout saved in that moment).
    return pf::encode(names.isEmpty() ? m_pendingMainFields : names);
}

QString vtkWindowCube::mainLookToken() const
{
    pf::NamedLook slice;
    // A map or a product worn on the slice has its own colours there: the channel's are what the
    // slice goes back to, and what is saved.
    const bool backdrop = !m_sliceBackdropProductId.isEmpty();
    slice.colourMap = backdrop ? m_sliceLutNameBeforeBackdrop : m_activeSliceLutName;
    slice.scale = static_cast<int>(backdrop ? m_sliceScaleBeforeBackdrop : m_sliceScaleMode);
    slice.gamma = backdrop ? m_sliceGammaBeforeBackdrop : m_sliceScaleGamma;
    QList<pf::NamedLook> looks;
    for (const auto &f : m_fields) {
        pf::NamedLook look;
        look.name = f->name;
        look.colourMap = f->colourMap;
        look.scale = static_cast<int>(f->scale);
        look.gamma = f->scaleGamma;
        look.opacity = f->opacity;
        looks << look;
    }
    for (const QString &name : m_pendingMainFields)
        if (!pf::lookFor(looks, name))
            if (const auto kept = pf::lookFor(m_pendingMainLooks, name))
                looks << *kept;
    return pf::encodeMainLooks(slice, looks);
}

void vtkWindowCube::applyMainSliceLook(const pf::NamedLook &saved)
{
    // A layout is not a choice to send to the windows this one is linked to.
    const QScopedValueRollback<bool> guard(m_applyingLinkedUpdate, true);
    const auto mode = static_cast<LutScale::Mode>(saved.scale);
    // No plane yet: a log stretch is accepted and its floor sampled when the plane arrives.
    if (this->anchorSliceLogFloor(mode))
        m_sliceScaleMode = mode;
    m_sliceScaleGamma = saved.gamma;
    // The stretch is the user's: the volume's default (log, for a positive cube over three
    // decades) does not take the slice over it when the first data arrives.
    m_sliceScaleSaved = true;
    // A map this build lacks leaves the slice's own.
    this->applySliceLutByName(pf::knownColourMap(saved.colourMap, availableColourMaps(),
                                                 m_activeSliceLutName));
    if (const int slot = this->sliceSlot(); slot >= 0)
        this->refreshPaneLutStrip(slot);
    this->updateDisplaySectionForActivePane();
    this->refreshFieldCards();
}

void vtkWindowCube::applyMainViewTokens(const QString &fields, const QString &looks)
{
    const QStringList wanted = pf::decode(fields);
    const pf::MainLooks saved = pf::decodeMainLooks(looks);
    m_pendingMainFields = wanted;
    m_pendingMainLooks = saved.fields;
    // A layout is the whole list of the view: what it does not name goes (another layout, or an
    // older one with no fields, must not leave the previous extras on top).
    QStringList have;
    for (const auto &f : m_fields)
        have << f->name;
    for (const QString &name : pf::unlisted(have, wanted))
        this->removeField(name);
    // Fields the view already has are put to the layout's look now; the others when they are made.
    bool changed = false;
    for (const auto &f : m_fields)
        if (const auto look = pf::lookFor(saved.fields, f->name)) {
            applySavedLook(*f, *look);
            this->fieldLookChanged(f.get(), true);
            changed = true;
        }
    if (changed)
        this->updateFieldComposite();
    // The slice's table is made when its renderer is set up (the constructor restores before
    // that and would be overwritten): the look waits for it.
    m_pendingSliceLook = saved.slice;
    if (m_sliceRendererReady)
        this->applyPendingSliceLook();
}

void vtkWindowCube::applyPendingSliceLook()
{
    if (!m_pendingSliceLook)
        return;
    const pf::NamedLook look = *m_pendingSliceLook;
    m_pendingSliceLook.reset();
    this->applyMainSliceLook(look);
}

void vtkWindowCube::reorderMainFields(const QStringList &names)
{
    QStringList have;
    for (const auto &f : m_fields)
        have << f->name;
    // @p names lists the window's own variable too (the first card, which stays so): orderLike
    // leaves it out, as it is not one of the added fields.
    if (!pf::reorderNamed(m_fields, pf::orderLike(have, names)))
        return;
    // The order is the order the fields are composed in, on the slice and in the 3-D box: both
    // are drawn again, with the bars (stacked in that order), and the layout is saved.
    this->rebuildFieldVolumes();
    this->updateFieldComposite();
    this->refreshVolumeColorbar();
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
    this->queueVariableReconcile();
}

void vtkWindowCube::resolvePendingMainFields()
{
    if (!this->paneVariablesAvailable())
        return;   // the run's list is not here yet: the names wait
    if (m_pendingMainFields.isEmpty() && m_pendingMainLooks.isEmpty())
        return;
    const QStringList pending = m_pendingMainFields;
    const QList<pf::NamedLook> pendingLooks = m_pendingMainLooks;
    m_pendingMainFields.clear();
    m_pendingMainLooks.clear();
    for (const QString &name : pf::resolve(pf::encode(pending), m_siblingFieldList, this->filepath,
                                           this->mainFieldName())) {
        if (this->fieldNamed(name))
            continue;   // already there (a series carried it): its look is the carried one
        if (!this->whyNoFieldCanBeAdded().isEmpty())
            break;
        const QString path = vs::fieldReference(m_siblingFieldList, name);
        if (path.isEmpty())
            continue;
        this->addField(name, path);
        SimField *field = this->fieldNamed(name);
        if (!field)
            continue;
        if (const auto saved = pf::lookFor(pendingLooks, name)) {
            applySavedLook(*field, *saved);
            this->fieldLookChanged(field, true);
        }
    }
    // The order is the layout's: the picture, the box and the bars are redone for it.
    QStringList have;
    for (const auto &f : m_fields)
        have << f->name;
    if (pf::reorderNamed(m_fields, pf::orderLike(have, pending)))
        this->rebuildFieldVolumes();
    this->updateFieldComposite();
    this->rebuildFieldsPanel();
}

void vtkWindowCube::swapPaneFields(int a, int b)
{
    if (a == b || a < 0 || b < 0 || a > 3 || b > 3)
        return;
    // The list belongs to the view, not to the slot: it moves with the view it was added to.
    std::swap(m_paneFields[std::size_t(a)], m_paneFields[std::size_t(b)]);
    std::swap(m_pendingPaneFields[std::size_t(a)], m_pendingPaneFields[std::size_t(b)]);
    std::swap(m_pendingPaneLooks[std::size_t(a)], m_pendingPaneLooks[std::size_t(b)]);
    for (int *slot : { &m_lutPanelFieldSlot, &m_fieldLutCustomizerSlot })
        if (*slot == a)
            *slot = b;
        else if (*slot == b)
            *slot = a;
    // Each pane's picture is redone for its list once its view is mounted (the bars follow the
    // pane they are drawn in: showLayerBars re-attaches them).
    this->queuePaneComposite(a);
    this->queuePaneComposite(b);
    this->queueVariableReconcile();
    this->rebuildFieldsPanel();
}

void vtkWindowCube::resolvePendingPaneFields()
{
    if (!this->paneVariablesAvailable())
        return;   // the run's list is not here yet: the names wait
    this->resolvePendingMainFields();
    const vp::SlotNames bases = this->shownPaneVariables();
    bool any = false;
    for (int i = 0; i < 4; ++i) {
        PaneFieldState &st = m_paneFields[std::size_t(i)];
        // A pane whose variable is still waiting for the run's list keeps its names waiting too.
        if (!m_pendingVariablePanes[std::size_t(i)].isEmpty())
            continue;
        const QStringList pending = m_pendingPaneFields[std::size_t(i)];
        const QList<pf::NamedLook> pendingLooks = m_pendingPaneLooks[std::size_t(i)];
        m_pendingPaneLooks[std::size_t(i)].clear();
        m_pendingPaneFields[std::size_t(i)].clear();
        for (const QString &name : pf::resolve(pf::encode(pending), m_siblingFieldList,
                                               this->filepath, bases[std::size_t(i)])) {
            if (st.extraNamed(name) || !pf::mayAdd(int(st.extras.size())))
                continue;
            auto look = std::make_unique<FieldLook>();
            look->name = name;
            look->colourMap = QString::fromLatin1(vf::defaultMapFor(int(st.extras.size())));
            look->lut = vtkSmartPointer<vtkLookupTable>::New();
            if (const auto saved = pf::lookFor(pendingLooks, name))
                applySavedLook(*look, *saved);
            this->variableRow(name);   // its Session Data row
            st.extras.push_back(std::move(look));
            any = true;
        }
        // The order is the layout's (Layered and Split read it): the looks kept and the ones just
        // made are put in it, the kept looks as they are.
        // Only the order changed: the picture already composed and the cards are of the old
        // order, so both are redone.
        if (st.reorderTo(pf::orderLike(st.names(), pending))) {
            this->queuePaneComposite(i);
            any = true;
        }
        // The pane now shows a variable that is also in its list (the user picked it from the
        // dropdown): it is the pane's own card, not a second one.
        if (const QString base = bases[std::size_t(i)]; !base.isEmpty() && st.extraNamed(base)) {
            this->removePaneField(i, base);
            any = true;
        }
    }
    if (any) {
        this->rebuildFieldsPanel();
        this->queueVariableReconcile();   // reads what the lists need
    }
}
