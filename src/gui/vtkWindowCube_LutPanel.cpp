#include "vtkWindowCube.h"

#include "LUTCustomizerDialog.h"
#include "LUTCustomizerWidget.h"
#include "FieldComposite.h"
#include "FieldSelection.h"
#include "LutPanelDock.h"
#include "Pane2DView.h"

#include <vtkAlgorithm.h>
#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkRenderer.h>
#include <vtkTrivialProducer.h>

#include <QStatusBar>
#include <QTimer>
#include <QToolButton>

#include <cmath>

using namespace Qt::StringLiterals;
namespace vf = visivo::fields;

// ── The colour map editor as a panel under the panes ─────────────────────────
// The editor is LUTCustomizerWidget, the same one the three floating dialogs of
// this window host (showLUTCustomizer, showLUTCustomizer3D and
// showPaneLUTCustomizer in vtkWindowCube.cpp). LutPanelDock is the dock around
// it. Unlike the image window, which has one thing to edit (the selected
// layer), the panel here is bound to what the ACTIVE pane shows, and each kind
// answers an edit the way its dialog does (onSliceLutEdited, onVolumeLutEdited,
// onPaneLutEdited).

void vtkWindowCube::setupLutPanel()
{
    if (this->m_lutPanel)
        return;
    this->m_lutPanel = new LutPanelDock(this);
    this->addDockWidget(Qt::BottomDockWidgetArea, this->m_lutPanel);

    QObject::connect(this->m_lutPanel->editor(), &LUTCustomizerWidget::lutUpdated, this, [this]() {
        if (!this->m_lutPanel)
            return;
        LUTCustomizerWidget *editor = this->m_lutPanel->editor();
        // The edit changes the very state the panel is bound to; rebinding under
        // it would rewrite the fields the user is still working in.
        const bool wasEditing = this->m_lutPanelEditing;
        this->m_lutPanelEditing = true;
        switch (this->m_lutPanelBound) {
        case LutPanelTarget::Slice:
            this->onSliceLutEdited(editor);
            break;
        case LutPanelTarget::Volume:
            this->onVolumeLutEdited(editor);
            break;
        case LutPanelTarget::Pane:
            this->onPaneLutEdited(editor, this->m_lutPanelPane);
            break;
        case LutPanelTarget::Field:
            this->onFieldLutEdited(editor, this->m_lutPanelFieldSlot, this->m_lutPanelField);
            break;
        case LutPanelTarget::None:
            break;
        }
        this->m_lutPanelEditing = wasEditing;
    });
    QObject::connect(this->m_lutPanel, &LutPanelDock::shownChanged, this, [this](bool shown) {
        if (!shown)
            return;
        // One editor at a time: the panel takes over from the open windows.
        if (this->lutCustomizer)
            this->lutCustomizer->close();
        if (this->lutCustomizer3D)
            this->lutCustomizer3D->close();
        if (this->m_paneLutCustomizer)
            this->m_paneLutCustomizer->close();
        if (this->m_fieldLutCustomizer)
            this->m_fieldLutCustomizer->close();
        this->bindLutPanel(/*force=*/true);
    });
    // "Open in window": the editor of what the panel was showing, as a window.
    QObject::connect(this->m_lutPanel, &LutPanelDock::popOutRequested, this, [this]() {
        switch (this->resolveLutPanelTarget()) {
        case LutPanelTarget::Slice:
            this->showLUTCustomizer();
            break;
        case LutPanelTarget::Volume:
            this->showLUTCustomizer3D();
            break;
        case LutPanelTarget::Pane:
            this->showPaneLUTCustomizer();
            break;
        case LutPanelTarget::Field:
            this->showFieldLUTCustomizer();
            break;
        case LutPanelTarget::None:
            break;
        }
    });

    this->m_lutPanel->attachToolButton(this->findChild<QToolButton *>(u"colourMapToggle"_s));
    // The View menu entry is placed by regroupViewMenu().
    // The panel starts hidden whatever it was at the last close; Edit opens it.
}

vtkWindowCube::LutPanelTarget vtkWindowCube::resolveLutPanelTarget() const
{
    visivo::LutPaneKind kind = visivo::LutPaneKind::Other;
    if (this->activePane2DView()) {
        kind = visivo::LutPaneKind::ImageProduct;
    } else if (this->m_activePane >= 0 && this->m_activePane < 4) {
        const ViewId v = this->m_slots[this->m_activePane].view.kind;
        if (v == ViewId::Slice2D)
            kind = visivo::LutPaneKind::Slice2D;
        else if (v == ViewId::View3D)
            kind = visivo::LutPaneKind::View3D;
    }
    return visivo::resolveLutPanelTarget(this->m_lutPanelWant, this->m_lutPanelWantPane,
                                         this->activeLutPaneId(), kind);
}

visivo::LutPaneId vtkWindowCube::activeLutPaneId() const
{
    visivo::LutPaneId id;
    id.slot = this->m_activePane;
    if (this->m_activePane >= 0 && this->m_activePane < 4) {
        const PaneView &v = this->m_slots[this->m_activePane].view;
        id.view = static_cast<int>(v.kind);
        id.product = v.productId.toStdString();
    }
    return id;
}

bool vtkWindowCube::openLutPanelFor(LutPanelTarget target)
{
    if (!this->m_lutPanel || !LutPanelDock::preferred())
        return false;
    this->m_lutPanelWant = target;
    this->m_lutPanelWantPane = this->activeLutPaneId();
    this->m_lutPanel->setPanelShown(true);
    this->bindLutPanel(/*force=*/true);
    return true;
}

void vtkWindowCube::bindLutPanel(bool force, LutPanelTarget only)
{
    // An Edit button's request belongs to the pane it was pressed on, showing what
    // it showed: leaving that pane, or refilling its slot with another view, ends
    // it, so the panel follows what the pane shows now.
    if (this->m_lutPanelWant != LutPanelTarget::None
        && this->m_lutPanelWantPane != this->activeLutPaneId()) {
        this->m_lutPanelWant = LutPanelTarget::None;
    }
    if (!this->m_lutPanel || !this->m_lutPanel->panelShown() || this->m_lutPanelEditing)
        return;
    const LutPanelTarget target = this->resolveLutPanelTarget();
    if (only != LutPanelTarget::None && target != only)
        return;
    LUTCustomizerWidget *editor = this->m_lutPanel->editor();
    // A field has an auto end to move when the other is typed past it; a layer has not.
    editor->setHostMovesCrossedEnd(target == LutPanelTarget::Field);
    // Nothing to edit on this pane (a spectrum, an empty pane): say so rather
    // than leave the last view's controls live.
    editor->setEnabled(target != LutPanelTarget::None);
    if (target == LutPanelTarget::None) {
        this->m_lutPanelBound = LutPanelTarget::None;
        this->m_lutPanelImage = nullptr;
        this->m_lutPanelLut = nullptr;
        this->m_lutPanel->setWindowTitle(u"Colour map: select a view with a colour map"_s);
        return;
    }

    vtkImageData *image = nullptr;
    vtkLookupTable *lut = nullptr;
    QString title;
    Pane2DView *pane = nullptr;
    switch (target) {
    case LutPanelTarget::Slice: {
        // The slice or the moment map, whichever the window is showing: the
        // choice the slice/moment dialog makes.
        const bool slice = this->viewingSlice();
        vtkAlgorithm *source = slice ? this->remoteSliceDisplaySource.Get()
                                     : this->momentDisplaySource.Get();
        image = source ? vtkImageData::SafeDownCast(source->GetOutputDataObject(0)) : nullptr;
        lut = slice ? this->lutSlice.Get() : this->lutMoment.Get();
        this->m_lutCustomizerTargetsSlice = slice;
        title = slice ? u"2D slice"_s : u"moment map"_s;
        break;
    }
    case LutPanelTarget::Volume:
        image = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
        lut = this->lutVolume.Get();
        title = u"3D volume"_s;
        break;
    case LutPanelTarget::Pane:
        pane = this->activePane2DView();
        if (pane) {
            image = pane->imageData();
            lut = pane->lookupTable();
            title = this->viewTitle(this->m_slots[this->m_activePane].view);
        }
        break;
    case LutPanelTarget::Field:
        // The plane of the slice on screen: the field's own look, which the 2-D picture and
        // the 3-D box share.
        if (const FieldLook *f = this->fieldLook(this->m_lutPanelFieldSlot, this->m_lutPanelField)) {
            image = this->fieldPlane(f->name);
            lut = f->lut.Get();
            title = this->variableTitle(f->name);
        }
        break;
    case LutPanelTarget::None:
        break;
    }
    this->m_lutPanel->setWindowTitle(u"Colour map: %1"_s.arg(title));
    if (!image || !lut || image->GetNumberOfPoints() <= 0) {
        // Not there yet (a cube drawn only on the backend, a slice still loading):
        // the controls of the previous target must not stay live under this title.
        editor->setEnabled(false);
        this->m_lutPanelBound = LutPanelTarget::None;
        this->m_lutPanelImage = nullptr;
        this->m_lutPanelLut = nullptr;
        return;
    }

    const bool sameBinding = target == this->m_lutPanelBound && image == this->m_lutPanelImage
            && lut == this->m_lutPanelLut;
    if (sameBinding && !force)
        return;
    this->m_lutPanelBound = target;
    this->m_lutPanelImage = image;
    this->m_lutPanelLut = lut;
    this->m_lutPanelPane = pane;

    switch (target) {
    case LutPanelTarget::Slice:
        editor->init(image, lut, this->m_sliceScaleMode, this->m_sliceScaleGamma);
        break;
    case LutPanelTarget::Volume:
        if (sameBinding) {
            // Only the colour state moved: show it. The opening steps of the volume
            // editor re-seat the range, and would undo a range the user just set.
            if (this->volumeHasLocalData())
                editor->init(image, lut, this->m_volumeScaleMode, this->m_volumeScaleGamma);
            else
                this->initVolumeEditorFromBackend(editor);
        } else {
            this->bindVolumeLutEditor(editor);
        }
        break;
    case LutPanelTarget::Pane:
        this->m_paneLutTarget = pane;
        editor->init(image, lut, pane->scale(), pane->gamma());
        break;
    case LutPanelTarget::Field:
        if (const FieldLook *f = this->fieldLook(this->m_lutPanelFieldSlot, this->m_lutPanelField))
            editor->init(image, lut, f->scale, f->scaleGamma);
        break;
    case LutPanelTarget::None:
        break;
    }
    this->refreshValueUnits();
}

void vtkWindowCube::followFieldInLutPanel(const QString &fieldName)
{
    // This window's own field has no panel of its own: it is what the active pane shows
    // (the slice, the 3-D view), so the panel goes back to following the pane.
    // (A card of the pane's list is the field of that pane; the pane's own variable is the pane.)
    if (fieldName.isEmpty() || !this->fieldLook(this->m_fieldsSlot, fieldName)) {
        if (this->m_lutPanelWant == LutPanelTarget::Field)
            this->m_lutPanelWant = LutPanelTarget::None;
    } else {
        this->m_lutPanelField = fieldName;
        this->m_lutPanelFieldSlot = this->m_fieldsSlot;
        this->m_lutPanelWant = LutPanelTarget::Field;
        this->m_lutPanelWantPane = this->activeLutPaneId();
    }
    this->bindLutPanel(/*force=*/true);
}

void vtkWindowCube::fieldEditorsFollowPlane()
{
    if (m_lutPanelBound == LutPanelTarget::Field || m_lutPanelWant == LutPanelTarget::Field)
        this->bindLutPanel(/*force=*/false, LutPanelTarget::Field);
    this->rebindFieldLutDialog();
    this->syncFieldEditorRanges();
}

void vtkWindowCube::syncFieldEditorRanges()
{
    // A table is the bar's range once the composite has built it, which waits for every shown
    // field's plane: a plane that arrives first is bound at once, its range follows here.
    if (m_lutPanel && m_lutPanelBound == LutPanelTarget::Field
        && this->fieldLook(m_lutPanelFieldSlot, m_lutPanelField))
        m_lutPanel->editor()->showLutRange(/*onlyUntouched=*/true);
    if (m_fieldLutCustomizer && m_fieldLutCustomizer->isVisible()
        && this->fieldLook(m_fieldLutCustomizerSlot, m_fieldLutCustomizerField))
        m_fieldLutCustomizer->editor()->showLutRange(/*onlyUntouched=*/true);
}

void vtkWindowCube::rebindFieldLutDialog()
{
    // The slice moved: the floating editor reads the field's plane now on screen.
    // Not under a Min or Max typed and not yet applied: binding again would wipe it.
    if (!m_fieldLutCustomizer || !m_fieldLutCustomizer->isVisible()
        || m_fieldLutCustomizer->editor()->rangeEdited())
        return;
    const FieldLook *f = this->fieldLook(m_fieldLutCustomizerSlot, m_fieldLutCustomizerField);
    if (!f || !f->lut)
        return;
    vtkImageData *plane = this->fieldPlane(f->name);
    if (!plane || plane->GetNumberOfPoints() <= 0)
        return;
    if (plane == m_fieldLutDialogPlane.Get())
        return;   // still the plane it edits: nothing moved, so nothing of its controls is reset
    m_fieldLutDialogPlane = plane;
    m_fieldLutCustomizer->init(plane, f->lut, f->scale, f->scaleGamma);
}

void vtkWindowCube::releaseFieldFromLutEditors(const QString &fieldName, int slot)
{
    if (m_lutPanelField == fieldName && m_lutPanelFieldSlot == slot) {
        if (m_lutPanelWant == LutPanelTarget::Field)
            m_lutPanelWant = LutPanelTarget::None;
        if (m_lutPanelBound == LutPanelTarget::Field) {
            m_lutPanelBound = LutPanelTarget::None;
            m_lutPanelImage = nullptr;
            m_lutPanelLut = nullptr;
            if (m_lutPanel)
                m_lutPanel->editor()->unbind();
        }
        m_lutPanelField.clear();
    }
    if (m_fieldLutCustomizer && m_fieldLutCustomizerField == fieldName
        && m_fieldLutCustomizerSlot == slot) {
        m_fieldLutCustomizer->close();
        m_fieldLutCustomizer->editor()->unbind();
        m_fieldLutCustomizerField.clear();
        m_fieldLutDialogPlane = nullptr;
    }
}

void vtkWindowCube::editFieldColourMap(const QString &fieldName)
{
    if (!this->fieldLook(this->m_fieldsSlot, fieldName))
        return;
    this->m_lutPanelField = fieldName;
    this->m_lutPanelFieldSlot = this->m_fieldsSlot;
    if (!this->openLutPanelFor(LutPanelTarget::Field))
        this->showFieldLUTCustomizer();
}

void vtkWindowCube::showFieldLUTCustomizer()
{
    FieldLook *f = this->fieldLook(this->m_lutPanelFieldSlot, this->m_lutPanelField);
    if (!f || !f->lut)
        return;
    vtkImageData *plane = this->fieldPlane(f->name);
    if (!plane || plane->GetNumberOfPoints() <= 0) {
        this->statusBar()->showMessage(
                u"%1's plane is not read yet: its colour map opens once it is."_s.arg(f->name), 5000);
        return;
    }
    if (!this->m_fieldLutCustomizer) {
        // A tool window of this one, parented to it: showing it brings up this window's
        // own group only, not the Data Hub or another window of the application.
        this->m_fieldLutCustomizer = new LUTCustomizerDialog(this);
        this->m_fieldLutCustomizer->editor()->setHostMovesCrossedEnd(true);
        this->m_fieldLutCustomizer->setWindowFlags(Qt::Tool | Qt::WindowTitleHint
                                                   | Qt::WindowCloseButtonHint);
        QObject::connect(this->m_fieldLutCustomizer, &LUTCustomizerDialog::lutUpdated, this, [this]() {
            if (!this->m_fieldLutCustomizer)
                return;
            this->onFieldLutEdited(this->m_fieldLutCustomizer->editor(),
                                   this->m_fieldLutCustomizerSlot, this->m_fieldLutCustomizerField);
            // A slice that moved while this range was typed and not yet applied was not
            // followed: the editor is bound to the plane on screen now that it is applied.
            QTimer::singleShot(0, this, [this]() { this->rebindFieldLutDialog(); });
        });
    }
    this->m_fieldLutCustomizerField = f->name;
    this->m_fieldLutCustomizerSlot = this->m_lutPanelFieldSlot;
    this->m_fieldLutDialogPlane = plane;
    this->m_fieldLutCustomizer->init(plane, f->lut, f->scale, f->scaleGamma);
    this->refreshValueUnits();
    const bool wasShown = this->m_fieldLutCustomizer->isVisible();
    this->m_fieldLutCustomizer->show();
    if (wasShown)
        this->m_fieldLutCustomizer->raise();
}

void vtkWindowCube::onFieldLutEdited(LUTCustomizerWidget *editor, int slot, const QString &fieldName)
{
    FieldLook *f = this->fieldLook(slot, fieldName);
    if (!f || !f->lut)
        return;
    // A crossed range: the typed end stands and the other follows the data, only when the other
    // is auto. One the user set earlier is theirs, and is not overruled silently.
    QString refusal;
    if (editor->rangeCrossed()) {
        const bool minTyped = editor->minEnd() == LUTCustomizerWidget::RangeEnd::Typed;
        const bool maxTyped = editor->maxEnd() == LUTCustomizerWidget::RangeEnd::Typed;
        const bool minReset = editor->minEnd() == LUTCustomizerWidget::RangeEnd::Reset;
        const bool maxReset = editor->maxEnd() == LUTCustomizerWidget::RangeEnd::Reset;
        if (minTyped && f->hi && !maxReset)
            refusal = u"Max is set to %1: reset Max (or type a larger Max) to put Min above it."_s
                              .arg(*f->hi);
        else if (maxTyped && f->lo && !minReset)
            refusal = u"Min is set to %1: reset Min (or type a smaller Min) to put Max below it."_s
                              .arg(*f->lo);
    }
    // The editor rewrote the field's own table: adopt its map and stretch, and, when Min or
    // Max was typed or dragged (not a map or stretch change), the range as the user's.
    const std::string map = f->lut->GetObjectName();
    if (!map.empty())
        f->colourMap = QString::fromStdString(map);
    f->scale = editor->scaleMode();
    f->scaleGamma = editor->scaleGamma();
    f->scaleChosen = true;
    if (!refusal.isEmpty()) {
        // The map and stretch chosen with the edit stand; the range stays as it was.
        editor->refuseCrossedRange(refusal);
        f->sliceRangeKnown = false;
        this->fieldLookChanged(slot, f, /*rebuild3d=*/false);
        this->refreshFieldCards();
        return;
    }
    const bool ranged = editor->rangeEdited();
    if (ranged) {
        // Only an end the user typed or dragged is read back from the table; the reset puts an
        // end back to auto, and an end left alone stays as it was (the editor floors a Log
        // range itself, which is not the user's Min).
        const auto how = [](LUTCustomizerWidget::RangeEnd e) {
            switch (e) {
            case LUTCustomizerWidget::RangeEnd::Typed:
                return visivo::fields::EndEdit::Typed;
            case LUTCustomizerWidget::RangeEnd::Reset:
                return visivo::fields::EndEdit::Reset;
            case LUTCustomizerWidget::RangeEnd::Untouched:
                break;
            }
            return visivo::fields::EndEdit::Untouched;
        };
        // A crossed range never reached the table: the typed values are the editor's.
        const double crossed[2] = { editor->requestedMin(), editor->requestedMax() };
        const double *r = editor->rangeCrossed() ? crossed : f->lut->GetTableRange();
        f->lo = visivo::fields::endAfterEditor(f->lo, how(editor->minEnd()), r[0]);
        f->hi = visivo::fields::endAfterEditor(f->hi, how(editor->maxEnd()), r[1]);
    }
    f->sliceRangeKnown = false;
    this->fieldLookChanged(slot, f, /*rebuild3d=*/ranged);
    if (ranged && editor->rangeCrossed()) {
        // The composite waits for planes that are not here, or the field is not shown: the
        // table still has to hold the range the crossed edit settled on.
        vtkImageData *plane = this->fieldPlane(f->name);
        if (plane && plane->GetNumberOfPoints() > 0)
            vf::applyPlaneRange(*f, plane, slot < 0 && m_sliceRangeLocked);
    }
    // The editor shows what the bar shows: the table's range, where it floored a Log Min or
    // moved the end a crossed range left behind.
    editor->showLutRange();
    this->refreshFieldCards();
}
