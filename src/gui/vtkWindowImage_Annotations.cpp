#include "vtkWindowImage.h"
#include "FileSheet.h"
#include "OverlayTreeRows.h"
#include "ui_vtkWindowImage.h"
#include "CubeWcsUtil.h"
#include "CubeViewportGeometry.h"

#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/LayerSelection.h"
#include "app/ThemeManager.h"
#include "CatalogueTableModel.h"
#include "ColorMaps.h"
#include "CatalogueOverlayUtils.h"
#include "DiagnosticsWindow.h"
#include "ImageLayerController.h"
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
#include "vtkFITSReader.h"
#include <vtkContourFilter.h>
#include <vtkFlyingEdges2D.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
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
#include <QFileDialog>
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
#include <set>
#include <utility>
#include <cmath>
#include <cstring>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)

// ── Annotations ──
// Extracted verbatim from vtkWindowImage.cpp. Text/arrow annotations, JSON save/load, blink.

namespace {
void buildArrowGeometry(vtkPoints *points, vtkCellArray *lines,
                        double x1, double y1, double x2, double y2)
{
    points->Reset();
    lines->Reset();

    // Shaft: from label pos (x1,y1) to tip (x2,y2)
    points->InsertNextPoint(x1, y1, 0.0); // 0
    points->InsertNextPoint(x2, y2, 0.0); // 1
    lines->InsertNextCell(2);
    lines->InsertCellPoint(0);
    lines->InsertCellPoint(1);

    // Arrowhead at (x2, y2) — fixed size, never larger than 30% of shaft
    const double dx = x2 - x1;
    const double dy = y2 - y1;
    const double len = std::sqrt(dx * dx + dy * dy);
    if (len > 1e-6) {
        constexpr double fixedHeadLen = 8.0;
        const double headLen = std::min(fixedHeadLen, len * 0.3);
        const double ndx = dx / len;
        const double ndy = dy / len;
        const double px = -ndy;
        const double py = ndx;
        const double headWidth = headLen * 0.4;
        const double bx = x2 - ndx * headLen;
        const double by = y2 - ndy * headLen;

        points->InsertNextPoint(bx + px * headWidth, by + py * headWidth, 0.0); // 2
        points->InsertNextPoint(bx - px * headWidth, by - py * headWidth, 0.0); // 3

        lines->InsertNextCell(2);
        lines->InsertCellPoint(1);
        lines->InsertCellPoint(2);

        lines->InsertNextCell(2);
        lines->InsertCellPoint(1);
        lines->InsertCellPoint(3);
    }
}
}  // namespace

void vtkWindowImage::addTextAnnotation()
{
    bool ok = false;
    const QPointer<vtkWindowImage> self(this);
    const QString text = QInputDialog::getText(
            this, u"Add Text Annotation"_s, u"Text:"_s, QLineEdit::Normal, QString(), &ok);
    if (!self)
        return;
    visivo::raiseHostWindow(this);   // the key goes back to the image window, not the Data Hub
    if (!ok || text.trimmed().isEmpty()) return;

    this->takePointerForAnnotation();
    m_annotMoveId = 0;   // a new one, not the move of another that was waiting
    m_pendingAnnotText = text.trimmed();
    m_annotPlaceMode = AnnotPlaceMode::Text;
    ui->vtk->setCursor(Qt::CrossCursor);
    // The mode strip says Annotate and the hint is at the top of the view (placementHint).
    this->syncModeStrip();
}

void vtkWindowImage::addArrowAnnotation()
{
    bool ok = false;
    const QPointer<vtkWindowImage> self(this);
    const QString text = QInputDialog::getText(
            this, u"Add Arrow Annotation"_s, u"Label (optional):"_s,
            QLineEdit::Normal, QString(), &ok);
    if (!self)
        return;
    visivo::raiseHostWindow(this);
    if (!ok) return;

    this->takePointerForAnnotation();
    m_annotMoveId = 0;
    m_arrowGesture.reset();
    m_pendingAnnotText = text.trimmed();
    m_annotPlaceMode = AnnotPlaceMode::ArrowTip;
    ui->vtk->setCursor(Qt::CrossCursor);
    this->syncModeStrip();
}

void vtkWindowImage::placeAnnotationAt(double worldX, double worldY)
{
    // The annotation made now: a new one, or (Move…) the one with m_annotMoveId, which it
    // replaces and whose number, row and visibility it keeps.
    const auto finish = [this](Annotation ann) {
        bool replaced = false;
        if (m_annotMoveId > 0) {
            for (Annotation &old : m_annotations) {
                if (old.id != m_annotMoveId)
                    continue;
                ann.id = old.id;
                ann.number = old.number;
                ann.visible = old.visible;
                old = ann;
                replaced = true;
                break;
            }
        }
        if (!replaced)
            m_annotations.push_back(ann);
        cancelAnnotationPlacement();   // also ends the move
        refreshAnnotationOverlay();
    };
    switch (m_annotPlaceMode) {
    case AnnotPlaceMode::Text: {
        Annotation ann;
        ann.type = Annotation::Text;
        ann.text = m_pendingAnnotText;
        ann.worldX = worldX;
        ann.worldY = worldY;
        finish(ann);
        break;
    }
    case AnnotPlaceMode::ArrowTip:
        m_pendingArrowTipX = worldX;
        m_pendingArrowTipY = worldY;
        m_annotPlaceMode = AnnotPlaceMode::ArrowLabel;
        updateAnnotationPreview(worldX, worldY);
        this->syncModeStrip();   // the hint now asks for the label
        break;
    case AnnotPlaceMode::ArrowLabel: {
        Annotation ann;
        ann.type = Annotation::Arrow;
        ann.text = m_pendingAnnotText;
        ann.worldX = worldX;
        ann.worldY = worldY;
        ann.arrowEndX = m_pendingArrowTipX;
        ann.arrowEndY = m_pendingArrowTipY;
        finish(ann);
        break;
    }
    default:
        break;
    }
}

void vtkWindowImage::annotationPointerEvent(vtkObject *, unsigned long eventId, void *)
{
    if (eventId == vtkCommand::LeftButtonReleaseEvent)
        m_annotPressTaken = false;
    if (m_annotPlaceMode == AnnotPlaceMode::None) {
        m_arrowGesture.reset();
        return;
    }
    // A right click gives the placement up (it is how this function was bound before the
    // arrow had a drag, and the one gesture that never was a placement).
    if (eventId == vtkCommand::RightButtonPressEvent) {
        this->cancelAnnotationPlacement();
        return;
    }
    if (!ui->vtk->renderWindow() || !ui->vtk->renderWindow()->GetInteractor())
        return;
    // A text or an arrow's tip clicked twice fast: VTK delivers the second press as a
    // double-click, which would otherwise be swallowed here (the press observer never sees it).
    if (eventId == vtkCommand::LeftButtonDoubleClickEvent
        && (m_annotPlaceMode == AnnotPlaceMode::Text || m_annotPlaceMode == AnnotPlaceMode::ArrowTip)) {
        // The guards of the press path: not while the window is busy or a catalogue box is drawn.
        if (this->isBusy() || this->m_vlkbSelectActive)
            return;
        if (const int *at = ui->vtk->renderWindow()->GetInteractor()->GetEventPosition())
            this->annotationPress(at[0], at[1]);
        return;
    }
    if (m_annotPlaceMode != AnnotPlaceMode::ArrowLabel)
        return;
    const int *position = ui->vtk->renderWindow()->GetInteractor()->GetEventPosition();
    if (!position)
        return;
    // The button of the tip press going up ends a drag (the label is here) or a click (the
    // label is still to be clicked). A double-click is the second click of a click-click that
    // came fast, which VTK may deliver as a double-click and not as a press.
    bool place = false;
    if (eventId == vtkCommand::LeftButtonReleaseEvent)
        place = m_arrowGesture.releaseEndsDrag(position[0], position[1]);
    else if (eventId == vtkCommand::LeftButtonDoubleClickEvent)
        place = true;
    if (!place) {
        this->updateViewHint();   // after a click the hint asks for a click, not a release
        return;
    }
    auto *ren = this->rendererAt(position[0], position[1]);
    double wc[3];
    if (ren && displayToWorldIn(ren, position[0], position[1], wc)) {
        this->placeAnnotationAt(wc[0], wc[1]);
        ui->vtk->renderWindow()->Render();
    }
}

void vtkWindowImage::annotationPress(int x, int y)
{
    auto *ren = this->rendererAt(x, y);
    double wc[3];
    if (!ren || !displayToWorldIn(ren, x, y, wc))
        return;
    const bool tipPress = this->m_annotPlaceMode == AnnotPlaceMode::ArrowTip;
    m_annotPressTaken = true;
    this->placeAnnotationAt(wc[0], wc[1]);
    // The button is down on the tip: its release tells a drag from a click (#891).
    if (tipPress && this->m_annotPlaceMode == AnnotPlaceMode::ArrowLabel) {
        this->m_arrowGesture.tipPressed(x, y);
        this->updateViewHint();
    }
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::disarmDrawingTools()
{
    // The pointer group has at most one tool on: a region shape, the probe, a measurement,
    // a VLKB pick or the annotation being placed. Turning it off runs its own teardown.
    if (m_pointerGroup)
        if (QAction *armed = m_pointerGroup->checkedAction())
            armed->setChecked(false);
}

void vtkWindowImage::takePointerForAnnotation()
{
    // A region, ruler, probe or pick that stayed on would act on the same press, so the
    // annotation takes the pointer like any other tool: through the group, which turns the
    // previous one off before this one is on.
    if (m_actAnnotPlacing && !m_actAnnotPlacing->isChecked())
        m_actAnnotPlacing->setChecked(true);
}

void vtkWindowImage::updateAnnotationPreview(double worldX, double worldY)
{
    if (m_annotPlaceMode != AnnotPlaceMode::ArrowLabel) {
        m_annotPreviewActor->VisibilityOff();
        return;
    }

    vtkNew<vtkPoints> pts;
    vtkNew<vtkCellArray> cells;
    buildArrowGeometry(pts, cells, worldX, worldY, m_pendingArrowTipX, m_pendingArrowTipY);
    m_annotPreviewData->SetPoints(pts);
    m_annotPreviewData->SetLines(cells);
    m_annotPreviewData->Modified();
    m_annotPreviewActor->VisibilityOn();
}

void vtkWindowImage::cancelAnnotationPlacement()
{
    m_annotPlaceMode = AnnotPlaceMode::None;
    m_annotMoveId = 0;
    m_arrowGesture.reset();
    // The pointer is free again (the mode is None first, so the action's own handler is quiet).
    if (m_actAnnotPlacing && m_actAnnotPlacing->isChecked())
        m_actAnnotPlacing->setChecked(false);
    this->syncModeStrip();
    m_pendingAnnotText.clear();
    m_annotPreviewActor->VisibilityOff();
    const bool needsCross = this->probeModeActive
            || this->regionMode != RegionMode::None
            || this->m_measMode != MeasurementMode::None;
    ui->vtk->setCursor(needsCross ? Qt::CrossCursor : Qt::ArrowCursor);
    statusBar()->clearMessage();
    if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
}

QString vtkWindowImage::placementHint() const
{
    switch (m_annotPlaceMode) {
    case AnnotPlaceMode::Text:
        return u"Click on the image to place the text"_s;
    case AnnotPlaceMode::ArrowTip:
        return u"Press where the arrow points and drag to the label, or click the tip and then the label"_s;
    case AnnotPlaceMode::ArrowLabel:
        return m_arrowGesture.buttonHeld() ? u"Release where the label goes"_s
                                           : u"Click where the label goes"_s;
    case AnnotPlaceMode::None:
        break;
    }
    const int placed = static_cast<int>(m_measPoints.size());
    if (m_measMode == MeasurementMode::Ruler) {
        return placed == 0 ? u"Click the first end of the distance"_s
             : placed == 1 ? u"Click the second end"_s
                           : u"Click to measure another distance"_s;
    }
    if (m_measMode == MeasurementMode::Angle) {
        return placed == 0 ? u"Click the end of the first arm"_s
             : placed == 1 ? u"Click the vertex of the angle"_s
             : placed == 2 ? u"Click the end of the second arm"_s
                           : u"Click to measure another angle"_s;
    }
    return {};
}

void vtkWindowImage::updateViewHint()
{
    if (!m_viewHintActor)
        return;
    // A placement in hand names its next click; otherwise the armed tool says what it wants
    // (the same table as the mode strip's hint). The probe takes no click, so it says nothing.
    QString hint = this->placementHint();
    bool escCancels = true;
    if (hint.isEmpty()) {
        visivo::PointerTool armed{};
        if (this->armedPointerTool(&armed) && armed != visivo::PointerTool::Probe) {
            hint = visivo::pointerToolHint(armed);
            escCancels = visivo::pointerToolCancelsOnEsc(armed);
        }
    }
    if (hint.isEmpty()) {
        m_viewHintActor->VisibilityOff();
    } else {
        m_viewHintActor->SetInput(
                (escCancels ? hint + u"  \u00b7  Esc cancels"_s : hint).toStdString().c_str());
        m_viewHintActor->VisibilityOn();
    }
    if (ui->vtk && ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::cancelPendingPlacement()
{
    if (m_annotPlaceMode != AnnotPlaceMode::None) {
        this->cancelAnnotationPlacement();
        return;
    }
    if (m_measMode == MeasurementMode::None) {
        // No placement in hand: Esc leaves the armed tool (region, Profile, VLKB pick), and
        // the VLKB pick's own teardown ends its rubber band.
        visivo::PointerTool armed{};
        if (this->armedPointerTool(&armed) && visivo::pointerToolCancelsOnEsc(armed))
            this->disarmDrawingTools();
        return;
    }
    // The first Esc drops the measurement in hand (the ones finished stay, #884), the next
    // leaves the tool.
    if (!m_measPoints.empty()) {
        this->clearMeasurementDraft();
        return;
    }
    for (QAction *a : { m_actRuler.data(), m_actAngle.data() })
        if (a && a->isChecked())
            a->setChecked(false);
}

void vtkWindowImage::clearAnnotations()
{
    auto *ren = ui->vtk->renderWindow()
                ? ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
    if (ren) {
        for (auto &a : m_annotTextActors) if (a) ren->RemoveViewProp(a);
        for (auto &a : m_annotArrowActors) if (a) ren->RemoveActor(a);
    }
    m_annotations.clear();
    m_annotTextActors.clear();
    m_annotArrowActors.clear();
    if (m_annotMoveId > 0)
        cancelAnnotationPlacement();
    this->refreshOverlaysBlock();   // the count, and the rows of Session Data
    if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::removeAnnotations(const QList<int> &ids)
{
    const auto gone = std::remove_if(m_annotations.begin(), m_annotations.end(),
                                     [&ids](const Annotation &a) { return ids.contains(a.id); });
    if (gone == m_annotations.end())
        return;
    m_annotations.erase(gone, m_annotations.end());
    // The one being moved went: what is placed next is a new one.
    if (m_annotMoveId > 0 && ids.contains(m_annotMoveId))
        cancelAnnotationPlacement();
    refreshAnnotationOverlay();   // rebuilds the actors: the removed ones are released
}

void vtkWindowImage::setAnnotationRowsVisible(const QList<int> &ids, bool visible)
{
    bool any = false;
    for (Annotation &a : m_annotations)
        if (ids.contains(a.id) && a.visible != visible) {
            a.visible = visible;
            any = true;
        }
    if (any)
        refreshAnnotationOverlay();
}

void vtkWindowImage::beginMoveAnnotation(int id)
{
    const auto it = std::find_if(m_annotations.cbegin(), m_annotations.cend(),
                                 [id](const Annotation &a) { return a.id == id; });
    if (it == m_annotations.cend())
        return;
    if (m_annotPlaceMode != AnnotPlaceMode::None)
        cancelAnnotationPlacement();
    this->takePointerForAnnotation();
    // The old one stays where it is until the new place is clicked; Esc keeps it there.
    m_annotMoveId = id;
    m_pendingAnnotText = it->text;
    m_annotPlaceMode = it->type == Annotation::Arrow ? AnnotPlaceMode::ArrowTip : AnnotPlaceMode::Text;
    ui->vtk->setCursor(Qt::CrossCursor);
    this->syncModeStrip();
}

void vtkWindowImage::refreshAnnotationOverlay()
{
    auto *ren = ui->vtk->renderWindow()
                ? ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
    // A note or an arrow is a row of Session Data, known by an id and numbered per type
    // ("Arrow 2"). Those that came without (loaded from a file, handed over from another
    // window) are numbered here, and a number or id met twice is given a new one. Ids never
    // repeat in a window, also after a delete (m_annotLastId only goes up).
    {
        std::vector<visivo::overlays::AnnotationTag> tags;
        for (const Annotation &a : m_annotations)
            tags.push_back({ a.type == Annotation::Arrow, a.id, a.number });
        m_annotLastId = visivo::overlays::numberAnnotations(tags, m_annotLastId);
        for (std::size_t i = 0; i < m_annotations.size(); ++i) {
            m_annotations[i].id = tags[i].id;
            m_annotations[i].number = tags[i].number;
        }
    }

    if (!ren) return;

    for (auto &a : m_annotTextActors) if (a) ren->RemoveViewProp(a);
    for (auto &a : m_annotArrowActors) if (a) ren->RemoveActor(a);
    m_annotTextActors.clear();
    m_annotArrowActors.clear();

    for (const auto &ann : m_annotations) {
        auto textActor = vtkSmartPointer<vtkTextActor>::New();
        textActor->SetInput(ann.text.toUtf8().constData());
        textActor->GetTextProperty()->SetColor(1.0, 1.0, 0.3);
        textActor->GetTextProperty()->SetFontSize(14);
        textActor->GetTextProperty()->SetBold(true);
        textActor->GetTextProperty()->SetShadow(true);
        CubeWcs::applyOverlayFont(textActor->GetTextProperty());   // ′ and ″ in a note (#877)
        textActor->GetPositionCoordinate()->SetCoordinateSystemToWorld();
        textActor->SetPosition(ann.worldX, ann.worldY);
        ren->AddViewProp(textActor);
        m_annotTextActors.push_back(textActor);

        if (ann.type == Annotation::Arrow) {
            vtkNew<vtkPoints> pts;
            vtkNew<vtkCellArray> cells;
            buildArrowGeometry(pts, cells,
                               ann.worldX, ann.worldY,
                               ann.arrowEndX, ann.arrowEndY);
            vtkNew<vtkPolyData> arrowData;
            arrowData->SetPoints(pts);
            arrowData->SetLines(cells);
            vtkNew<vtkPolyDataMapper> mapper;
            mapper->SetInputData(arrowData);
            auto arrowActor = vtkSmartPointer<vtkActor>::New();
            arrowActor->SetMapper(mapper);
            arrowActor->GetProperty()->SetColor(1.0, 1.0, 0.3);
            arrowActor->GetProperty()->SetLineWidth(2.0);
            ren->AddActor(arrowActor);
            m_annotArrowActors.push_back(arrowActor);
        } else {
            m_annotArrowActors.push_back(nullptr);
        }
    }

    // The actors are rebuilt from scratch here, so the visibility toggle has to
    // be re-applied: otherwise hiding the annotations and then adding one shows
    // the whole set again.
    // A row hidden in Session Data hides its own.
    for (std::size_t i = 0; i < m_annotations.size(); ++i) {
        const bool show = m_annotationsVisible && m_annotations[i].visible;
        if (m_annotTextActors[i]) m_annotTextActors[i]->SetVisibility(show);
        if (m_annotArrowActors[i]) m_annotArrowActors[i]->SetVisibility(show);
    }
    this->refreshOverlaysBlock();

    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::saveAnnotationsJson()
{
    if (m_annotations.empty()) {
        statusBar()->showMessage(u"No annotations to save."_s, 2000);
        return;
    }

    const QString defaultPath = annotationsJsonPath();
    const QString path = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile,
            u"Save Annotations"_s,
            defaultPath.isEmpty() ? QDir::homePath() : defaultPath,
            u"JSON files (*.json);;All files (*)"_s);
    if (path.isEmpty()) return;

    QJsonArray arr;
    for (const auto &ann : m_annotations) {
        QJsonObject obj;
        obj[u"type"_s] = (ann.type == Annotation::Arrow) ? u"arrow"_s : u"text"_s;
        obj[u"text"_s] = ann.text;
        obj[u"x"_s] = ann.worldX;
        obj[u"y"_s] = ann.worldY;
        if (ann.type == Annotation::Arrow) {
            obj[u"arrowEndX"_s] = ann.arrowEndX;
            obj[u"arrowEndY"_s] = ann.arrowEndY;
        }
        arr.append(obj);
    }

    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        statusBar()->showMessage(
                QStringLiteral("Saved %1 annotations to %2")
                        .arg(m_annotations.size())
                        .arg(QFileInfo(path).fileName()),
                3000);
    } else {
        QMessageBox::warning(this, u"Save Annotations"_s,
                u"Could not write to:\n%1"_s.arg(path));
    }
}

void vtkWindowImage::loadAnnotationsJson()
{
    const QString defaultDir = filepath.isEmpty()
            ? QDir::homePath()
            : QFileInfo(filepath).absolutePath();
    const QString path = visivo::runFileSheet(this, visivo::FileSheetKind::OpenFile,
            u"Load Annotations"_s, defaultDir,
            u"JSON files (*.json);;All files (*)"_s);
    if (path.isEmpty()) return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, u"Load Annotations"_s,
                u"Could not read:\n%1"_s.arg(path));
        return;
    }

    const QJsonArray arr = QJsonDocument::fromJson(file.readAll()).array();
    if (arr.isEmpty()) {
        statusBar()->showMessage(u"No annotations found in file."_s, 2000);
        return;
    }

    clearAnnotations();
    for (const auto &val : arr) {
        const QJsonObject obj = val.toObject();
        Annotation ann;
        ann.type = obj[u"type"_s].toString() == u"arrow"_s ? Annotation::Arrow : Annotation::Text;
        ann.text = obj[u"text"_s].toString();
        ann.worldX = obj[u"x"_s].toDouble();
        ann.worldY = obj[u"y"_s].toDouble();
        ann.arrowEndX = obj[u"arrowEndX"_s].toDouble();
        ann.arrowEndY = obj[u"arrowEndY"_s].toDouble();
        m_annotations.push_back(ann);
    }
    refreshAnnotationOverlay();
    statusBar()->showMessage(
            QStringLiteral("Loaded %1 annotations from %2")
                    .arg(m_annotations.size())
                    .arg(QFileInfo(path).fileName()),
                3000);
}

QString vtkWindowImage::annotationsJsonPath() const
{
    if (filepath.isEmpty()) return {};
    return filepath + u".annotations.json"_s;
}

void vtkWindowImage::toggleBlink(bool active)
{
    if (active && (!this->layers || this->layers->rowCount() < 2)) {
        statusBar()->showMessage(u"Blink requires at least two layers."_s, 2000);
        if (m_actBlink) m_actBlink->setChecked(false);
        return;
    }
    if (!this->layers) {
        m_blinkTimer.stop();
        return;
    }

    if (active) {
        // Step shows one layer by hand; Blink shows them by itself.
        if (m_actStepLayers && m_actStepLayers->isChecked())
            m_actStepLayers->setChecked(false);
        // The blend image is drawn over the layers and would hide the blink.
        if (m_blendOn)
            setBlendOn(false);
        // So does a swipe: it keeps two layers on screen.
        if (m_swipeActive && m_actSwipe)
            m_actSwipe->setChecked(false);
        // And panels: each layer is on its own panel, there is nothing to alternate.
        if (this->panelsActive() && m_actPanels)
            m_actPanels->setChecked(false);
        // The visible layers (#881; every layer when fewer than two are shown): fixed now,
        // as the layers themselves, for the whole blink.
        const QList<int> rows = visivo::layersel::blinkRows(this->layers->visibility());
        m_blinkActors.clear();
        for (int row : rows)
            m_blinkActors.append(this->layers->getLayerActor(row));
        rememberVisibility();
        m_blinkShown = nullptr;
        m_blinkTimer.start(m_blinkIntervalMs);
        statusBar()->showMessage(u"Blinking %1 layers."_s.arg(rows.size()), 3000);
        blinkTick();
    } else {
        // A refused Blink (fewer than two layers) unchecks its action too: it
        // never drove anything, and the saved state may be another mode's.
        const bool drove = m_blinkTimer.isActive();
        m_blinkTimer.stop();
        m_blinkActors.clear();
        // What the user had on goes back, not "everything on".
        if (drove)
            restoreVisibility();
    }
}

void vtkWindowImage::blinkTick()
{
    if (!this->layers) {
        m_blinkTimer.stop();
        return;
    }

    // The layers of the cycle that are still there, in the list's order.
    QList<int> rows;
    for (const vtkImageSlice *actor : std::as_const(m_blinkActors)) {
        const int row = layerRowOfActor(actor);
        if (row >= 0)
            rows.append(row);
    }
    std::sort(rows.begin(), rows.end());
    if (rows.size() < 2) {
        // Nothing left to alternate between: Blink ends and the layers return.
        if (m_actBlink && m_actBlink->isChecked())
            m_actBlink->setChecked(false);
        else
            m_blinkTimer.stop();
        return;
    }

    // The next layer of the cycle after the one on screen (the first when that
    // one is gone), found by the layer, not by a row that may have moved.
    const int onScreen = rows.indexOf(layerRowOfActor(m_blinkShown));
    const int shown = rows.at(visivo::layersel::steppedPosition(onScreen, +1, rows.size()));
    m_blinkShown = this->layers->getLayerActor(shown);
    driveVisibility(visivo::layersel::onlyShown(this->layers->rowCount(), shown));
}
