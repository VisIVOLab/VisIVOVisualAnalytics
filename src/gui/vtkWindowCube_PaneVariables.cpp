// vtkWindowCube_PaneVariables.cpp
// The variables of a gridded simulation output as choices of the panes of one cube window
// (issue #798), as a partial class of vtkWindowCube.
//
// A PLUTO output, a VTK or HDF5 grid and the other gridded formats open one variable per
// cube, and the backend lists the others beside it (the sibling-field list). Until now each
// of them opened in a window of its own. Here they are the pane model's: the list is in
// Session Data (the FIELD rows) and in the title dropdown of every pane, beside the views;
// a pane that shows a variable is the Pane2DView every map has, fed with that variable's
// plane of the slice the window is on, so the camera (Linked 2-D), the slice position and
// the time step are shared by construction. The variable is read when a pane first shows it
// (its dataset on the backend and one plane, the same read an added field makes) and let go
// when no pane shows it, unless Add Field keeps it in the combined view. A pane can be
// popped out into a window of its own and docked back, as any pane can.
//
// The rules (which variables the panes show, what to read and what to free, the look each
// variable keeps, the layout tokens) are in PaneVariables.h; the record of a variable is the
// SimField an added field has (vtkWindowCube_Fields.cpp), so the dataset, its units and its
// planes are read, cached and let go by the code that already does it.

#include "vtkWindowCube.h"
#include "ValueText.h"
#include "ui_vtkWindowCube.h"

#include "FieldOverlay.h"
#include "Pane2DView.h"
#include "WorkspaceChrome.h"
#include "theme/VisivoTheme.h"
#include "app/ProductRegistry.h"
#include "app/VolumeSeries.h"

#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkPointData.h>
#include <vtkRenderer.h>   // Pane2DView::renderer() is inline in its header

#include <QDebug>
#include <QDockWidget>   // WorkspaceChrome::inspectorDock() is inline in its header
#include <QLabel>
#include <QScopeGuard>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

using namespace Qt::StringLiterals;

namespace vp = visivo::panevars;
namespace vs = visivo::volseries;

bool vtkWindowCube::paneVariablesAvailable() const
{
    return m_simulationVolume && m_siblingFieldList.size() >= 2;
}

QString vtkWindowCube::variableOfRow(const QString &productId) const
{
    if (productId.isEmpty() || !this->paneVariablesAvailable())
        return {};
    for (const auto &sibling : m_siblingFieldList) {
        if (sibling.second != this->filepath && m_fieldProductIds.value(sibling.second) == productId)
            return sibling.first;
    }
    return {};
}

QString vtkWindowCube::variableRow(const QString &name)
{
    const QString path = vs::fieldReference(m_siblingFieldList, name);
    if (path.isEmpty() || path == this->filepath)
        return {};
    return this->ensureFieldRow(name, path, 0);
}

bool vtkWindowCube::hasVariable(const QString &path, const QString &backendUrl) const
{
    if (!this->paneVariablesAvailable() || path.isEmpty() || path == this->filepath)
        return false;
    if (!backendUrl.isEmpty() && backendUrl != this->remoteBackendUrl)
        return false;
    for (const auto &sibling : m_siblingFieldList)
        if (sibling.second == path)
            return true;
    return false;
}

QList<vtkWindowCube::PaneView> vtkWindowCube::variableViews() const
{
    QList<PaneView> out;
    if (!this->paneVariablesAvailable())
        return out;
    for (const auto &sibling : vp::choices(m_siblingFieldList, this->filepath)) {
        // A row the user removed from Session Data is not offered either: the variable is
        // out of this window's list until it is added again.
        const QString row = m_fieldProductIds.value(sibling.second);
        if (!row.isEmpty())
            out << PaneView{ ViewId::Product, row };
    }
    return out;
}

QString vtkWindowCube::variableTitle(const QString &name) const
{
    const SimField *f = this->variableNamed(name);
    return f ? this->fieldBarTitle(*f) : visivo::units::quantityLabel(name, QString());
}

QString vtkWindowCube::mainVariableTitle() const
{
    // The window's own field, titled as the others are: its name and the unit shown.
    return visivo::units::quantityLabel(this->mainFieldName(), this->m_brightnessUnit);
}

SimField *vtkWindowCube::variableNamed(const QString &name) const
{
    if (SimField *f = this->fieldNamed(name))
        return f;
    for (const auto &f : m_paneVars)
        if (f->name == name)
            return f.get();
    return nullptr;
}

QStringList vtkWindowCube::variablesInPanes() const
{
    vp::SlotNames names;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product)
            names[i] = this->variableOfRow(m_slots[i].view.productId);
    return vp::shown(names, visivo::panes::visibleSlots(m_paneCount, m_paneAppliedStacked));
}

// ── Reading and letting go ──────────────────────────────────────────────────

void vtkWindowCube::wantVariable(const QString &name)
{
    if (name.isEmpty() || !this->paneVariablesAvailable())
        return;
    // A read that failed is not retried by every mount of the pane that shows it: the pane
    // says why, and a later pick of the variable (after another view) asks again.
    if (m_variableErrors.contains(name))
        return;
    if (SimField *f = this->variableNamed(name)) {
        if (f->datasetId.isEmpty())
            return;   // opening: finishFieldOpen asks for its plane
        // Read already (kept by the combined view, or just shown again): its plane for the
        // slice on screen, from the cache or the backend.
        const QString row = this->variableRow(name);
        if (!row.isEmpty() && !m_products2d.contains(row) && this->buildVariableProduct(*f))
            return;
        this->requestVariablePlanes();
        return;
    }
    const QString path = vs::fieldReference(m_siblingFieldList, name);
    if (path.isEmpty() || path == this->filepath)
        return;
    auto field = std::make_unique<SimField>();
    field->name = name;
    field->path = path;
    field->opening = true;
    m_paneVars.push_back(std::move(field));
    this->openFieldAsync(name, path);
}

void vtkWindowCube::requestVariablePlanes()
{
    if (m_displayedSliceIndex < 0 || !this->paneVariablesAvailable())
        return;
    const int index = m_displayedSliceIndex;
    const QString key = this->fieldSliceKey(index);
    const QString axis = visivo::simvol::axisLetter(m_sliceAxis);
    QStringList wanted = this->variablesInPanes();
    for (const QString &name : this->variablesInPaneFields())   // the fields added to a pane (#825)
        if (!wanted.contains(name))
            wanted << name;
    for (const QString &name : wanted) {
        SimField *f = this->variableNamed(name);
        if (!f || f->datasetId.isEmpty() || f->slices.contains(key) || f->sliceInFlight.contains(key))
            continue;
        this->fetchFieldSlice(*f, key, index, axis);
    }
}

void vtkWindowCube::variablesFollowSlice()
{
    if (!this->paneVariablesAvailable() || m_displayedSliceIndex < 0)
        return;
    const QString key = this->fieldSliceKey(m_displayedSliceIndex);
    for (const QString &name : this->variablesInPanes()) {
        SimField *f = this->variableNamed(name);
        if (f && f->slices.contains(key))
            this->applyVariablePlane(*f);
    }
    this->requestVariablePlanes();
    this->updatePaneComposites();   // the fields added to a pane, when all their planes are here
    // The panes say which plane their pixels are of while the new one is on its way.
    this->refreshVariableQualifiers();
}

void vtkWindowCube::variablesFollowUnits()
{
    if (!this->paneVariablesAvailable())
        return;
    // A range typed for a variable no pane shows is in the old units, and cannot be converted
    // later (its units are not known): the variable comes back on the plane's own range.
    QStringList inPanes = this->variablesInPanes();
    for (const QString &name : this->variablesInPaneFields())
        if (!inPanes.contains(name))
            inPanes << name;
    // A typed limit of a field added to a pane is in the old units too, and cannot be converted
    // while its record is not read (its units are not known): it goes, and the field comes back
    // on the plane's own range.
    const auto forgetExtraLimits = [this](const QString &name) {
        for (PaneFieldState &st : m_paneFields)
            if (FieldLook *e = st.extraNamed(name)) {
                e->lo.reset();
                e->hi.reset();
                e->threshold.reset();
                e->sliceRangeKnown = false;
            }
    };
    for (const auto &sibling : m_siblingFieldList)
        if (!inPanes.contains(sibling.first)) {
            m_variableLooks.dropRange(sibling.first);
            forgetExtraLimits(sibling.first);   // a pane hidden now keeps its list
        }
    // Called before the combined view's own units step, so the old scale is still on the
    // dataset: the ratio keeps a range the user chose at the same physical value.
    for (const QString &name : inPanes) {
        SimField *f = this->variableNamed(name);
        if (!f || f->datasetId.isEmpty()) {
            // Not read: its units are not known, so a typed range cannot be converted. A field
            // added to a pane that is still opening keeps no typed limit either.
            m_variableLooks.dropRange(name);
            forgetExtraLimits(name);
            continue;
        }
        const double oldScale = BackendClient::displayValueScale(f->datasetId);
        const double newScale = visivo::units::columnScale(f->units, visivo::units::valueColumn(),
                                                           m_showPhysical);
        const double ratio = oldScale > 0.0 ? newScale / oldScale : 0.0;
        m_variableLooks.rescaleRange(name, ratio);
        // The same variable added to a pane: its typed limits keep their physical value.
        for (PaneFieldState &st : m_paneFields) {
            if (FieldLook *e = st.extraNamed(name)) {
                e->lo = visivo::fields::rescaleLimit(e->lo, oldScale, newScale);
                e->hi = visivo::fields::rescaleLimit(e->hi, oldScale, newScale);
                e->threshold = visivo::fields::rescaleLimit(e->threshold, oldScale, newScale);
                e->sliceRangeKnown = false;
            }
        }
        const QString row = m_fieldProductIds.value(f->path);
        for (int i = 0; i < 4; ++i) {
            if (m_slots[i].view != PaneView{ ViewId::Product, row } || !m_paneViews[i]
                || !m_paneRange[i].userSet || !(ratio > 0.0))
                continue;
            Pane2DView *pv = m_paneViews[i];
            const bool was = m_applyingPaneDisplay;
            m_applyingPaneDisplay = true;
            pv->setRange(pv->rangeMin() * ratio, pv->rangeMax() * ratio);
            m_applyingPaneDisplay = was;
        }
        for (int i = 0; i < 4; ++i)
            if (m_paneViews[i] && m_slots[i].view == PaneView{ ViewId::Product, row })
                m_paneViews[i]->setBarTitle(this->variableTitle(name));
        if (!this->fieldNamed(name)) {
            // Held for the panes alone: this window sets its scale; the combined view's fields
            // are set by fieldsFollowUnits.
            BackendClient::setDisplayValueScale(f->datasetId, newScale);
            f->renewReadId();
            f->slices.clear();
            f->sliceOrder.clear();
            f->sliceInFlight.clear();
            f->sliceRangeKnown = false;
        }
    }
    // The pane titles (and the main variable's) carry the unit now shown.
    this->refreshPaneChrome();
}

bool vtkWindowCube::buildVariableProduct(SimField &f)
{
    const QString row = m_fieldProductIds.value(f.path);
    if (row.isEmpty() || m_displayedSliceIndex < 0)
        return false;
    const QString key = this->fieldSliceKey(m_displayedSliceIndex);
    vtkImageData *img = f.slices.value(key);
    if (!img)
        return false;
    // The plane's own range; a plane with no finite value shows on 0..1 rather than on nothing.
    double r[2] = { 0.0, 1.0 };
    if (vtkDataArray *scalars = img->GetPointData()->GetScalars()) {
        double fr[2] = { 1.0, -1.0 };
        scalars->GetFiniteRange(fr, 0);
        if (std::isfinite(fr[0]) && std::isfinite(fr[1]) && fr[1] >= fr[0]) {
            r[0] = fr[0];
            r[1] = fr[1];
        }
    }
    const auto before = m_products2d.constFind(row);
    const bool first = before == m_products2d.constEnd();
    Product2D p = first ? Product2D{} : *before;
    p.imageData = img;
    p.imageRange = { r[0], r[1] };
    if (first) {
        // Opened on the variable's own look when it has one (it follows the variable to
        // another pane, to the next output, into a saved layout), else the slice's colour map
        // and a log stretch for a positive variable over three decades, as an added field has.
        const auto look = m_variableLooks.lookOf(f.name);
        p.lutName = look && !look->colourMap.isEmpty()
                ? look->colourMap
                : (m_activeSliceLutName.isEmpty() ? u"Viridis"_s : m_activeSliceLutName);
        p.scaleMode = look ? static_cast<LutScale::Mode>(look->scale)
                           : (visivo::fields::prefersLog(r[0], r[1]) ? LutScale::Mode::Log
                                                                     : LutScale::Mode::Linear);
        p.gamma = look ? look->gamma : 2.0;
        p.defaultScaleMode = p.scaleMode;   // what Reset brings back
        p.defaultGamma = p.gamma;
    }
    p.label = this->variableTitle(f.name);
    p.unit = visivo::units::columnUnitLabel(f.units, visivo::units::valueColumn(), m_showPhysical,
                                            QString());
    m_products2d.insert(row, p);
    m_variablePlane.insert(f.name, m_displayedSliceIndex);
    return true;
}

void vtkWindowCube::applyVariablePlane(SimField &f)
{
    // Only while a pane shows the variable: the combined view's planes are its own.
    if (!this->variablesInPanes().contains(f.name))
        return;
    const QString row = m_fieldProductIds.value(f.path);
    const bool first = !m_products2d.contains(row);
    if (!this->buildVariableProduct(f))
        return;
    m_variableErrors.remove(f.name);
    const Product2D &p = m_products2d[row];
    for (int i = 0; i < 4; ++i) {
        if (m_slots[i].view != PaneView{ ViewId::Product, row } || !m_slots[i].frame
            || m_slots[i].frame->isHidden())
            continue;
        Pane2DView *pv = m_paneViews[i];
        if (!first && pv && pv->lutInitialized() && m_paneProductId[i] == row) {
            // Already showing it: only the pixels change, so the pane keeps its zoom and pan.
            // The range follows the plane unless the user chose one, as a moment's does.
            if (m_paneRange[i].userSet) {
                pv->setImageData(p.imageData, pv->rangeMin(), pv->rangeMax());
            } else {
                pv->setImageData(p.imageData, p.imageRange[0], p.imageRange[1], pv->scale());
                m_paneRange[i].seeded();
            }
            pv->render();   // setImageData only repoints the pipeline: the new plane is drawn now
            this->updatePaneComposite(i);   // and the fields added to the pane, over it
        } else {
            this->mountView(i);
        }
    }
    if (first)
        this->refreshPaneChrome();   // the title has its unit now, the dropdown its checks
    this->refreshVariableQualifiers();   // "plane 1, loading 70" ends with the plane
}

void vtkWindowCube::releaseVariableImage(const QString &name)
{
    const QString path = vs::fieldReference(m_siblingFieldList, name);
    const QString row = m_fieldProductIds.value(path);
    if (row.isEmpty())
        return;
    m_products2d.remove(row);
    m_variablePlane.remove(name);
    // A pane that showed it keeps its last image otherwise (parked behind another view).
    for (int i = 0; i < 4; ++i)
        if (m_paneProductId[i] == row) {
            if (m_paneViews[i]) {
                m_paneViews[i]->setComposite(nullptr);
                m_paneViews[i]->setImageData(nullptr, 0.0, 1.0);
            }
            m_paneProductId[i].clear();
        }
}

void vtkWindowCube::queueVariableReconcile()
{
    if (m_variableReconcileQueued)
        return;
    m_variableReconcileQueued = true;
    // After the change that asked: a layout change passes through states in which a pane
    // shows nothing for a moment, and a variable let go in one of them would be read again.
    QTimer::singleShot(0, this, [this]() { this->reconcilePaneVariables(); });
}

void vtkWindowCube::reconcilePaneVariables()
{
    m_variableReconcileQueued = false;
    this->resolvePendingVariablePanes();
    // What the panes show (a view or a variable picked from a title menu changes no layout
    // pass): saved once they settle, so a relaunch finds them.
    if (this->paneVariablesAvailable())
        this->saveLayoutSettings();
    if (m_paneVars.empty() && !this->paneVariablesAvailable())
        return;
    // What each pane made of its variable, before a variable is let go.
    for (int i = 0; i < 4; ++i)
        this->rememberVariableLook(i);
    // The fields added to panes (#825) are read like the variables the panes show: once, and let
    // go when no pane and no combined view uses them.
    QStringList shownNow = this->variablesInPanes();
    for (const QString &name : this->variablesInPaneFields())
        if (!shownNow.contains(name))
            shownNow << name;
    QStringList held, combined;
    for (const auto &f : m_paneVars)
        held << f->name;
    for (const auto &f : m_fields)
        combined << f->name;
    // The variable on show on the headset stays read while it is there, when this window
    // holds it already: it is never read for the headset alone.
    if (!m_headsetShownPath.isEmpty())
        for (const auto &sibling : m_siblingFieldList)
            if (sibling.second == m_headsetShownPath && sibling.second != this->filepath
                && held.contains(sibling.first) && !shownNow.contains(sibling.first))
                shownNow << sibling.first;
    // A failed read is forgotten once no pane shows the variable: picking it again retries.
    for (auto it = m_variableErrors.begin(); it != m_variableErrors.end();)
        it = shownNow.contains(it.key()) ? std::next(it) : m_variableErrors.erase(it);
    const vp::Plan plan = vp::reconcile(shownNow, held, combined);
    for (const QString &name : plan.toFree)
        this->dropPaneVariable(name);
    for (const QString &name : plan.toRead)
        this->wantVariable(name);
    // The image of a variable no pane shows goes too, whoever keeps the variable.
    for (const auto &sibling : m_siblingFieldList) {
        if (!shownNow.contains(sibling.first)
            && m_products2d.contains(m_fieldProductIds.value(sibling.second)))
            this->releaseVariableImage(sibling.first);
    }
    this->refreshVariableQualifiers();
}

void vtkWindowCube::dropPaneVariable(const QString &name)
{
    for (auto it = m_paneVars.begin(); it != m_paneVars.end(); ++it) {
        if ((*it)->name != name)
            continue;
        std::unique_ptr<SimField> gone = std::move(*it);
        m_paneVars.erase(it);
        this->releaseVariableImage(name);
        qDebug().noquote() << u"[panevars] %1 let go: %2 plane(s), dataset %3"_s
                                      .arg(name).arg(gone->slices.size()).arg(gone->datasetId);
        // Its dataset on the backend goes with it (as an added field's does, #683); the planes
        // are freed with the record. A read still out keeps the dataset open until it returns.
        const QString dataset = gone->datasetId;
        gone.reset();
        this->releaseBackendDataset(dataset);
        return;
    }
}

void vtkWindowCube::discardVariable(const QString &name)
{
    this->forgetPaneField(name);   // a pane's added field of it (#825)
    if (this->fieldNamed(name))
        this->removeField(name, /*keepForPanes=*/false);
    else
        this->dropPaneVariable(name);
    // The panes that showed it say why they cannot.
    const QString row = m_fieldProductIds.value(vs::fieldReference(m_siblingFieldList, name));
    for (int i = 0; i < 4; ++i)
        if (!row.isEmpty() && m_slots[i].view == PaneView{ ViewId::Product, row })
            this->mountView(i);
}

// ── The pane ────────────────────────────────────────────────────────────────

QWidget *vtkWindowCube::variableStateWidget(int slot, const PaneView &view)
{
    if (slot < 0 || slot > 3)
        return nullptr;
    const QString name = this->variableOfRow(view.productId);
    const QString error = m_variableErrors.value(name);
    // One per slot: several panes can be waiting for a variable at once, and a widget lives
    // in one host.
    if (!m_variableState[slot]) {
        auto *w = new QWidget(m_viewParkingLot);
        w->setStyleSheet(u"background:#000004;"_s);   // matches the viewport
        auto *outer = new QVBoxLayout(w);
        outer->addStretch(1);
        auto *label = new QLabel(w);
        label->setObjectName(u"variableState"_s);
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
        label->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:13px;")
                                     .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
        outer->addWidget(label);
        outer->addStretch(1);
        m_variableState[slot] = w;
    }
    if (auto *label = m_variableState[slot]->findChild<QLabel *>(u"variableState"_s))
        label->setText(error.isEmpty() ? u"Reading %1…"_s.arg(name)
                                       : u"%1 could not be read.\n%2"_s.arg(name, error));
    return m_variableState[slot];
}

void vtkWindowCube::finishVariableMount(int slot, Pane2DView *pv, const QString &productId,
                                        bool firstMount)
{
    const QString name = this->variableOfRow(productId);
    // The fields added to the pane (and a picture left by what the slot showed before) follow
    // whatever way this mount ends.
    // The pane's own card shows the look the mount gave it (a saved one, #832), not the one the
    // cards were made with before the pane was mounted.
    const auto composite = qScopeGuard([this, slot]() {
        this->updatePaneComposite(slot);
        if (slot == m_fieldsSlot)
            this->refreshFieldCards();
    });
    // The colour bar sits beside the pane (the gutter), and says what it is a bar of.
    // A map product (a moment, a polarisation map) titles its bar with its unit; the unit is
    // pretty, whatever spelling the product was registered with.
    const auto product = m_products2d.constFind(productId);
    const QString productUnit = (name.isEmpty() && product != m_products2d.constEnd())
            ? visivo::valuetext::mapBarTitle(product->unit) : QString();
    pv->setBarTitle(name.isEmpty() ? productUnit : this->variableTitle(name));
    if (name.isEmpty() || !firstMount)
        return;
    // The look the variable has in another pane now (as the user left it), else the one it had
    // in the output before, or in a saved layout.
    for (int j = 0; j < 4; ++j)
        if (j != slot && m_paneViews[j] && m_paneProductId[j] == productId)
            this->rememberVariableLook(j);
    const auto look = m_variableLooks.lookOf(name);
    if (!look)
        return;
    // A look with a stretch and no map (a saved map this build lacks, #832) keeps the pane's own map.
    if (!look->colourMap.isEmpty() || look->scale != 0)
        pv->setColorMap(look->colourMap.isEmpty() ? pv->colorMapName() : look->colourMap,
                        static_cast<LutScale::Mode>(look->scale), look->gamma, false);
    if (look->invert)
        pv->setInvert(true);
    if (look->hasRange && visivo::momentrange::rangeAcceptable(look->lo, look->hi)) {
        pv->setRange(look->lo, look->hi);
        m_paneRange[slot].chosen();
    }
}

void vtkWindowCube::rememberVariableLook(int slot)
{
    if (slot < 0 || slot > 3 || !m_paneViews[slot])
        return;
    // What the pane last showed, not what it is about to: the Pane2DView still carries the look
    // of the product mounted last (m_paneProductId) until the next mount seeds it.
    const QString name = this->variableOfRow(m_paneProductId[slot]);
    Pane2DView *pv = m_paneViews[slot];
    if (name.isEmpty() || !pv->lutInitialized())
        return;
    vp::Look look;
    look.colourMap = pv->colorMapName();
    look.scale = static_cast<int>(pv->scale());
    look.gamma = pv->gamma();
    look.invert = pv->invert();
    // The range only when the user chose it; the plane's own follows each plane.
    if (m_paneRange[slot].userSet
        && visivo::momentrange::rangeAcceptable(pv->rangeMin(), pv->rangeMax())) {
        look.hasRange = true;
        look.lo = pv->rangeMin();
        look.hi = pv->rangeMax();
    }
    m_variableLooks.remember(name, look);
}

void vtkWindowCube::refreshVariableQualifiers()
{
    for (int i = 0; i < 4; ++i) {
        PaneSlot &s = m_slots[i];
        if (!s.qualifier || s.view.kind != ViewId::Product)
            continue;
        const QString name = this->variableOfRow(s.view.productId);
        if (name.isEmpty())
            continue;
        // The plane the pixels are of, said only while it is not the slice on screen.
        const int plane = m_variablePlane.value(name, -1);
        s.qualifier->setText(plane >= 0 && plane != m_displayedSliceIndex
                                     ? u"plane %1, loading %2"_s.arg(plane + 1).arg(m_displayedSliceIndex + 1)
                                     : QString());
    }
}

// ── A variable asked for from outside the dropdown ──────────────────────────

bool vtkWindowCube::showVariable(const QString &path)
{
    if (!this->paneVariablesAvailable())
        return false;
    PaneView view;
    if (path == this->filepath) {
        view = PaneView{ ViewId::Slice2D, {} };   // the window's own field is its slice
    } else {
        QString name;
        for (const auto &sibling : m_siblingFieldList)
            if (sibling.second == path)
                name = sibling.first;
        if (name.isEmpty())
            return false;
        // A variable the user removed from Session Data is offered again by asking for it.
        const QString row = this->variableRow(name);
        if (row.isEmpty())
            return false;
        view = PaneView{ ViewId::Product, row };
    }
    // Already on screen: that pane is the active one.
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].frame && !m_slots[i].frame->isHidden() && m_slots[i].view == view) {
            this->setActivePane(i);
            return true;
        }
    // A free pane, else a new one (the layout grows), else the active pane: the user asked for it.
    int slot = -1;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].frame && !m_slots[i].frame->isHidden() && m_slots[i].view.isNone()) {
            slot = i;
            break;
        }
    if (slot < 0 && m_paneCount < 4)
        this->showViewInPane(view, -1);
    else
        this->showViewInPane(view, slot >= 0 ? slot : m_activePane);
    // Said only when a pane shows it now (a window not on screen has no pane to give).
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].frame && !m_slots[i].frame->isHidden() && m_slots[i].view == view)
            return true;
    return false;
}

// ── Saved layouts and the next output of a series ───────────────────────────

QStringList vtkWindowCube::variableTokens() const
{
    QHash<QString, QString> rowToName;
    for (const auto &sibling : m_siblingFieldList) {
        // A variable whose row was removed from the session has none: it must not stand for the
        // slots that show no product (they would all be saved as that variable).
        const QString row = m_fieldProductIds.value(sibling.second);
        if (sibling.second != this->filepath && !row.isEmpty())
            rowToName.insert(row, sibling.first);
    }
    QStringList rows;
    for (const PaneSlot &s : m_slots)
        rows << (s.view.kind == ViewId::Product ? s.view.productId : QString());
    // A name still waiting is saved as it is: whatever the fill order put in the slot meanwhile,
    // a save must not wipe what the user left there.
    return vp::layoutTokens(rows, rowToName, m_pendingVariablePanes);
}

vtkWindowCube::PaneView vtkWindowCube::paneViewForVariableToken(const QString &name, int slot)
{
    if (name.isEmpty())
        return {};
    const QString row = this->paneVariablesAvailable() ? this->variableRow(name) : QString();
    if (row.isEmpty()) {
        // The constructor restores the saved layout before the run's list is known, or the
        // rows are not made yet: the pane waits, and the name is kept until it resolves.
        if (slot >= 0 && slot < 4) {
            m_pendingVariablePanes[std::size_t(slot)] = name;
            qInfo().noquote() << u"[panevars] pane %1 waits for %2"_s.arg(slot + 1).arg(name);
        }
        return {};
    }
    return PaneView{ ViewId::Product, row };
}

void vtkWindowCube::parkSavedVariablePanes()
{
    // The saved layout's variables, read where the run's list arrives: the constructor's
    // restore names them too, but nothing there may be relied on to have kept them (the fill
    // order, a save in between). Only for the same layout as was saved, of the same dataset.
    const QString group = visivo::panes::savedLayoutGroup(this->datasetPersistKey());
    if (group.isEmpty())
        return;
    QSettings s;
    s.beginGroup(group);
    const QStringList tokens = s.value(u"viewVariables"_s).toStringList();
    const QList<int> kinds = s.value(u"viewKinds"_s).value<QList<int>>();
    const int savedCount = s.value(u"paneCount"_s, 1).toInt();
    s.endGroup();
    if (savedCount != m_paneCount)
        return;
    for (int i = 0; i < 4 && i < tokens.size(); ++i) {
        // Only a pane that was a product pane when saved holds a variable (a layout saved before
        // a variable's row was removed named it on every slot).
        if (tokens[i].isEmpty() || !m_pendingVariablePanes[std::size_t(i)].isEmpty()
            || i >= kinds.size() || kinds[i] != static_cast<int>(ViewId::Product)
            || !this->variableOfRow(m_slots[i].view.productId).isEmpty())
            continue;
        m_pendingVariablePanes[std::size_t(i)] = tokens[i];
        qInfo().noquote() << u"[panevars] pane %1 takes %2 from the saved layout"_s.arg(i + 1).arg(tokens[i]);
    }
}

void vtkWindowCube::resolvePendingVariablePanes()
{
    if (!this->paneVariablesAvailable())
        return;   // the list is not here yet: the names wait
    // By the layout, not by widget state: a window that is not on screen yet has no pane that
    // reads as shown, and the name used to be dropped there.
    const auto visible = visivo::panes::visibleSlots(m_paneCount, m_paneAppliedStacked);
    bool any = false;
    for (int i = 0; i < 4; ++i) {
        const QString name = m_pendingVariablePanes[std::size_t(i)];
        if (name.isEmpty())
            continue;
        m_pendingVariablePanes[std::size_t(i)].clear();   // parked again below when it must wait
        // A name the list has no row for (another output, or the rows are not made yet) is
        // looked up again at the next settle: it is kept, not dropped.
        const QString ref = vs::fieldReference(m_siblingFieldList, name);
        if (ref.isEmpty() || ref == this->filepath) {
            qInfo().noquote() << u"[panevars] pane %1: %2 is not a variable to show here"_s.arg(i + 1).arg(name);
            m_pendingVariablePanes[std::size_t(i)].clear();
            continue;
        }
        const PaneView view = this->paneViewForVariableToken(name, i);
        qInfo().noquote() << u"[panevars] restored pane %1: %2 -> %3"_s.arg(i + 1).arg(
                name, view.isNone() ? u"waits"_s : view.productId);
        if (view.isNone())
            continue;   // its row is not there yet: paneViewForVariableToken parked it again
        m_slots[i].view = view;
        if (visible[std::size_t(i)])
            this->mountView(i);
        any = true;
    }
    if (any)
        this->refreshPaneChrome();
    this->resolvePendingPaneFields();
}

// ── The headset ─────────────────────────────────────────────────────────────

bool vtkWindowCube::useActivePaneVariable(VrLink::Inputs &inputs, QString *why) const
{
    // "Show on Headset" sends what the user is looking at: the active pane's variable. Its
    // dataset is open in this window's own session, which is the session the headset joins.
    if (m_activePane < 0 || m_activePane > 3 || m_slots[m_activePane].view.kind != ViewId::Product)
        return true;
    const QString name = this->variableOfRow(m_slots[m_activePane].view.productId);
    if (name.isEmpty())
        return true;   // another product: the window's own cube, as before
    const SimField *f = this->variableNamed(name);
    if (!f || f->datasetId.isEmpty()) {
        if (why)
            *why = m_variableErrors.contains(name)
                    ? u"%1 could not be read: %2"_s.arg(name, m_variableErrors.value(name))
                    : u"%1 is still being read: try again in a moment."_s.arg(name);
        return false;
    }
    inputs.datasetId = f->datasetId;
    inputs.path = f->path;
    return true;
}
