#include "vtkWindowImage.h"

#include "vtk/LutScale.h"
#include "ui_vtkWindowImage.h"
#include "CubeViewportGeometry.h"
#include "CubeWcsUtil.h"

#include "app/BackendClient.h"
#include "app/DatasetBeam.h"
#include "app/DiagnosticsManager.h"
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
#include "MeasurementPropertiesBlock.h"
#include "MeasurementStyleDefaults.h"
#include "ProfileWidget.h"
#include "RemoteFileBrowserDialog.h"
#include "qcustomplot.h"
#include "SessionDataTree.h"
#include "SidebarPanel.h"
#include "WorkspaceChrome.h"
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
#include <QScopeGuard>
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
#include <QMenu>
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
#include <functional>
#include <memory>
#include <cstring>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)

// ── Measurement ──
// Ruler / angle measurements. One is drawn while it is placed (the dashed lines and label of
// m_measLine1/2); the last click commits it to m_measurements, where it stays, with solid
// lines of its own, until it is removed (#884).

namespace {
/// A display voxel of the master image as the world point (the full-resolution pixel frame)
/// it stands on. The extent's Y minimum is ext[2], not ext[1] (that is the X maximum).
/// A no-op for a full-resolution image (spacing 1, origin 0, extent 0).
std::array<double, 2> worldOfVoxel(LayerListModel *layers, const std::array<int, 2> &p)
{
    double mo[3] = { 0., 0., 0. };
    double ms[3] = { 1., 1., 1. };
    int me[6] = { 0, 0, 0, 0, 0, 0 };
    if (layers) {
        if (auto *img = layers->getImageData(layers->getMasterIndex())) {
            img->GetOrigin(mo);
            img->GetSpacing(ms);
            img->GetExtent(me);
        }
    }
    return { mo[0] + (p[0] - me[0]) * ms[0], mo[1] + (p[1] - me[2]) * ms[1] };
}

/// The style a new ruler or angle starts with: the last one set in Measurement Properties,
/// read once from Settings.ini and kept up to date as it is written (#964).
visivo::meas::MeasurementStyle &lastMeasurementStyle()
{
    static visivo::meas::MeasurementStyle style = visivo::meas::loadLastMeasurementStyle();
    return style;
}

/// A line's colour and width from the style.
void styleLines(const visivo::meas::MeasurementStyle &style, std::initializer_list<vtkActor *> lines)
{
    const QColor colour(visivo::meas::lineColour(style));
    for (vtkActor *line : lines) {
        if (!line)
            continue;
        line->GetProperty()->SetColor(colour.redF(), colour.greenF(), colour.blueF());
        line->GetProperty()->SetLineWidth(static_cast<float>(visivo::meas::lineWidth(style)));
    }
}

/// The segment a-b as the polydata a line actor draws: whole for a solid line, else cut into
/// dashes of the style's lengths (image pixels).
void fillLine(vtkPolyData *data, const std::array<double, 2> &a, const std::array<double, 2> &b,
              const std::array<double, 2> &dash)
{
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> cells;
    const auto segment = [&](double ax, double ay, double bx, double by) {
        const vtkIdType i = points->InsertNextPoint(ax, ay, 0.0);
        const vtkIdType j = points->InsertNextPoint(bx, by, 0.0);
        cells->InsertNextCell(2);
        cells->InsertCellPoint(i);
        cells->InsertCellPoint(j);
    };
    if (dash[0] > 0.0) {
        for (const auto &piece : visivo::regions::dashPolyline({ { a[0], a[1] }, { b[0], b[1] } },
                                                               false, dash[0], dash[1]))
            for (std::size_t k = 1; k < piece.size(); ++k)
                segment(piece[k - 1][0], piece[k - 1][1], piece[k][0], piece[k][1]);
    } else {
        segment(a[0], a[1], b[0], b[1]);
    }
    data->SetPoints(points);
    data->SetLines(cells);
    data->Modified();
}

void styleLabel(const visivo::meas::MeasurementStyle &style, vtkTextActor *label)
{
    if (!label)
        return;
    const QColor colour(visivo::meas::labelColour(style));
    auto *tp = label->GetTextProperty();
    tp->SetColor(colour.redF(), colour.greenF(), colour.blueF());
    tp->SetFontSize(visivo::meas::fontSize(style));
    tp->SetBold(style.bold);
    tp->SetShadow(style.halo);
}

vtkRenderer *firstRenderer(vtkRenderWindow *window)
{
    return window ? window->GetRenderers()->GetFirstRenderer() : nullptr;
}
}   // namespace

void vtkWindowImage::setMeasurementMode(MeasurementMode mode)
{
    // However this function returns, the strip ends up showing the state it
    // left behind — including the early returns.
    const QScopeGuard syncStrip([this]() { this->syncModeStrip(); });
    if (m_measMode == mode) return;

    // Whatever else had the pointer (a pending annotation, the probe, a region shape, a pick)
    // was turned off first, by the pointer group (#947).
    m_measMode = mode;
    // Only the measurement in hand goes: the ones finished stay until they are removed (#884).
    clearMeasurementDraft();
    this->updateViewHint();
    if (mode == MeasurementMode::None) {
        setInteractorStyleImage();
        ui->vtk->setCursor(Qt::ArrowCursor);
    } else {
        setInteractorStyleRegion();
        ui->vtk->setCursor(Qt::CrossCursor);
    }
}

void vtkWindowImage::addMeasurementPoint(int voxelX, int voxelY)
{
    m_measPoints.push_back({ voxelX, voxelY });
    const int needed = (m_measMode == MeasurementMode::Ruler) ? 2 : 3;
    if (static_cast<int>(m_measPoints.size()) >= needed) {
        // The last click: it stays, and the next click starts another.
        this->commitMeasurement();
        return;
    }
    this->refreshMeasurementOverlay();
    this->updateViewHint();
    this->syncModeStrip();   // the hint says which point is next
    this->updateDeleteAction();
    if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::updateMeasurementPreview(double worldX, double worldY)
{
    const int needed = (m_measMode == MeasurementMode::Ruler) ? 2 : 3;
    if (m_measMode == MeasurementMode::None || m_measPoints.empty()
        || static_cast<int>(m_measPoints.size()) >= needed)
        return;
    m_measHover = std::array<double, 2>{ worldX, worldY };
    this->refreshMeasurementOverlay();
}

vtkWindowImage::MeasView vtkWindowImage::measurementView(
        visivo::meas::Kind kind, const std::vector<std::array<double, 2>> &pts) const
{
    MeasView v;
    if (pts.size() < 2)
        return v;
    const auto a = pts[0];
    const auto b = pts[1];
    v.a1 = a;
    v.b1 = b;
    v.line1 = true;
    if (kind == visivo::meas::Kind::Ruler) {
        const double dx = b[0] - a[0];
        const double dy = b[1] - a[1];
        const double pixDist = std::sqrt(dx * dx + dy * dy);
        v.label = QStringLiteral("%1 px").arg(pixDist, 0, 'f', 1);

        const double angDeg = angularSeparationDeg(a[0], a[1], b[0], b[1]);
        QString angular;
        if (angDeg >= 0.0) {
            angular = visivo::beam::formatAngularSize(angDeg);
            v.label += QStringLiteral("  (%1)").arg(angDeg < 1.0
                                                          ? angular
                                                          : QStringLiteral("%1°").arg(angDeg, 0, 'f', 4));
        }
        v.summary = visivo::meas::rulerSummary(pixDist, angular);
        v.labelAt = { (a[0] + b[0]) / 2.0 + 3.0, (a[1] + b[1]) / 2.0 + 3.0 };
    } else if (pts.size() >= 3) {
        // The first arm joins the vertex b; the second arm runs from b to the third point,
        // which is the pointer until it is clicked.
        const auto c = pts[2];
        v.a2 = b;
        v.b2 = c;
        v.line2 = true;
        const double angleDeg = visivo::meas::angleDegrees(a, b, c);
        v.label = QStringLiteral("%1°").arg(angleDeg, 0, 'f', 2);
        v.summary = visivo::meas::angleSummary(angleDeg);
        v.labelAt = { b[0] + 5.0, b[1] + 5.0 };
    } else {
        return v;   // an angle with its first arm only: the line, no label yet
    }
    return v;
}

void vtkWindowImage::refreshMeasurementOverlay()
{
    // Stored measurement points are 0-based *display* voxel indices; the ruler
    // renders in world coordinates and angularSeparationDeg needs full-res pixel
    // indices, so each is mapped voxel → world first (worldOfVoxel).
    const auto kind = m_measMode == MeasurementMode::Angle ? visivo::meas::Kind::Angle
                                                           : visivo::meas::Kind::Ruler;
    // The points placed, and the pointer as the one still to come (the rubber band, from the
    // first click on, as the polyline has): the distance or the angle is read live.
    const int needed = visivo::meas::pointsNeeded(kind);
    std::vector<std::array<double, 2>> pts;
    for (const auto &p : m_measPoints)
        pts.push_back(worldOfVoxel(this->layers, p));
    const bool previewing = static_cast<int>(pts.size()) < needed && m_measHover.has_value()
            && !pts.empty();
    if (previewing)
        pts.push_back(*m_measHover);

    m_measLineActor1->VisibilityOff();
    m_measLineActor2->VisibilityOff();
    if (m_measLabelActor)
        m_measLabelActor->VisibilityOff();

    if (m_measMode != MeasurementMode::None) {
        // The one in hand is drawn in the colour and width the next one will stay in.
        styleLines(lastMeasurementStyle(), { m_measLineActor1, m_measLineActor2 });
        styleLabel(lastMeasurementStyle(), m_measLabelActor);
        const MeasView v = this->measurementView(kind, pts);
        if (v.line1) {
            m_measLine1->SetPoint1(v.a1[0], v.a1[1], 0.0);
            m_measLine1->SetPoint2(v.b1[0], v.b1[1], 0.0);
            m_measLineActor1->VisibilityOn();
        }
        if (v.line2) {
            m_measLine2->SetPoint1(v.a2[0], v.a2[1], 0.0);
            m_measLine2->SetPoint2(v.b2[0], v.b2[1], 0.0);
            m_measLineActor2->VisibilityOn();
        }
        if (!v.label.isEmpty() && m_measLabelActor) {
            m_measLabelActor->SetInput(v.label.toUtf8().constData());
            m_measLabelActor->GetPositionCoordinate()->SetCoordinateSystemToWorld();
            m_measLabelActor->SetPosition(v.labelAt[0], v.labelAt[1]);
            m_measLabelActor->VisibilityOn();
        }
    }
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::commitMeasurement()
{
    const auto kind = m_measMode == MeasurementMode::Angle ? visivo::meas::Kind::Angle
                                                           : visivo::meas::Kind::Ruler;
    std::vector<std::array<double, 2>> world;
    for (const auto &p : m_measPoints)
        world.push_back(worldOfVoxel(this->layers, p));
    const MeasView v = this->measurementView(kind, world);
    const auto &made = m_measurements.add(kind, std::move(world), v.summary,
                                          lastMeasurementStyle());
    const QString name = visivo::meas::rowText(made);
    // The one in hand is empty again: the next click starts another.
    this->clearMeasurementDraft();
    this->syncMeasurementActors();
    this->statusBar()->showMessage(
            u"%1 stays on the image; Delete or its Session Data row removes it."_s.arg(name), 5000);
}

void vtkWindowImage::rebuildMeasurementActors()
{
    // Out of the renderer they were added to (when it still exists), then all again on the
    // window's current one.
    if (auto *old = m_measRenderer.GetPointer()) {
        for (const auto &entry : m_measActors) {
            if (entry.second.line1) old->RemoveViewProp(entry.second.line1);
            if (entry.second.line2) old->RemoveViewProp(entry.second.line2);
            if (entry.second.label) old->RemoveViewProp(entry.second.label);
        }
    }
    m_measActors.clear();
    m_measRenderer = nullptr;
    this->syncMeasurementActors();
}

void vtkWindowImage::syncMeasurementActors()
{
    auto *ren = firstRenderer(ui->vtk->renderWindow());
    // The renderer changed under the actors: those drawn for the old one are not in this scene.
    if (ren && !m_measActors.empty() && m_measRenderer.GetPointer() != ren) {
        this->rebuildMeasurementActors();
        return;
    }
    if (ren)
        m_measRenderer = ren;
    // The actors of measurements removed: out of the scene, and freed with their sources.
    for (auto it = m_measActors.begin(); it != m_measActors.end();) {
        if (m_measurements.find(it->first)) {
            ++it;
            continue;
        }
        if (ren) {
            if (it->second.line1) ren->RemoveViewProp(it->second.line1);
            if (it->second.line2) ren->RemoveViewProp(it->second.line2);
            if (it->second.label) ren->RemoveViewProp(it->second.label);
        }
        it = m_measActors.erase(it);
    }
    if (ren) {
        // The line's own polydata, filled below with the style's dashes.
        const auto makeLine = [ren](vtkPolyData *data) {
            vtkNew<vtkPolyDataMapper> mapper;
            mapper->SetInputData(data);
            auto actor = vtkSmartPointer<vtkActor>::New();
            actor->SetMapper(mapper);
            ren->AddActor(actor);   // its colour and width are the measurement's style, below
            return actor;
        };
        for (const auto &m : m_measurements.items()) {
            if (m_measActors.count(m.id))
                continue;
            const MeasView v = this->measurementView(m.kind, m.world);
            MeasActors actors;
            if (v.line1) {
                actors.ends1 = { v.a1, v.b1 };
                actors.data1 = vtkSmartPointer<vtkPolyData>::New();
                actors.line1 = makeLine(actors.data1);
            }
            if (v.line2) {
                actors.ends2 = { v.a2, v.b2 };
                actors.data2 = vtkSmartPointer<vtkPolyData>::New();
                actors.line2 = makeLine(actors.data2);
            }
            if (!v.label.isEmpty()) {
                actors.label = vtkSmartPointer<vtkTextActor>::New();
                actors.label->SetInput(v.label.toUtf8().constData());
                CubeWcs::applyOverlayFont(actors.label->GetTextProperty());   // ′ and ″ (#877)
                actors.label->GetPositionCoordinate()->SetCoordinateSystemToWorld();
                actors.label->SetPosition(v.labelAt[0], v.labelAt[1]);
                ren->AddViewProp(actors.label);
            }
            m_measActors[m.id] = std::move(actors);
        }
        for (const auto &m : m_measurements.items()) {
            const auto it = m_measActors.find(m.id);
            if (it == m_measActors.end())
                continue;
            if (it->second.line1) it->second.line1->SetVisibility(m.visible);
            if (it->second.line2) it->second.line2->SetVisibility(m.visible);
            if (it->second.label) it->second.label->SetVisibility(m.visible);
            styleLines(m.style, { it->second.line1, it->second.line2 });
            styleLabel(m.style, it->second.label);
            this->cutMeasurementLines(m, it->second);
        }
    }
    this->closeMeasurementPropertiesIfGone();
    if (m_actClearAllMeas)
        m_actClearAllMeas->setEnabled(!m_measurements.empty());
    this->refreshOverlayRows();
    this->updateDeleteAction();
    this->syncModeStrip();
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::cutMeasurementLines(const visivo::meas::Measurement &m, MeasActors &actors)
{
    // A dash is a length on the screen, so it is cut for the zoom the window has now.
    const double perPixel = this->worldPerDisplayPixel();
    const auto dash = visivo::meas::dashesInImagePixels(m.style, perPixel);
    if (actors.data1)
        fillLine(actors.data1, actors.ends1[0], actors.ends1[1], dash);
    if (actors.data2)
        fillLine(actors.data2, actors.ends2[0], actors.ends2[1], dash);
    m_measDashScale = perPixel;
}

void vtkWindowImage::refreshDashedOverlays(bool force)
{
    // A dash keeps its length on the screen: the dashed lines (a ruler's, an arrow's shaft) are
    // cut again when the zoom changes. A pan or a clipping-range update also modifies the camera,
    // and only a dashed or dotted line has anything to redo.
    using visivo::regions::LineStyle;
    const bool dashedMeasurement = std::any_of(
            m_measurements.items().begin(), m_measurements.items().end(),
            [](const visivo::meas::Measurement &m) { return m.style.look.lineStyle != LineStyle::Solid; });
    const bool dashedArrow = std::any_of(
            m_annotations.cbegin(), m_annotations.cend(), [](const Annotation &a) {
                return a.type == Annotation::Arrow && a.style.look.lineStyle != LineStyle::Solid;
            });
    if (!dashedMeasurement && !dashedArrow)
        return;
    const double perPixel = this->worldPerDisplayPixel();
    if (!force && std::abs(perPixel - m_measDashScale) <= 1e-3 * std::max(perPixel, 1e-12))
        return;
    if (dashedMeasurement)
        for (const auto &m : m_measurements.items())
            if (const auto it = m_measActors.find(m.id); it != m_measActors.end())
                this->cutMeasurementLines(m, it->second);
    m_measDashScale = perPixel;   // before the arrows' rebuild, which reads the zoom itself
    if (dashedArrow)
        this->refreshAnnotationOverlay();   // the arrows are cut for the zoom as they are built
    else if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

QList<int> vtkWindowImage::selectedMeasurementIds() const
{
    QList<int> ids;
    SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                    : nullptr;
    if (!tree)
        return ids;
    for (const QString &key : tree->selectedOverlayKeys()) {
        const int id = visivo::meas::idOfKey(key);
        if (id > 0 && m_measurements.find(id))
            ids << id;
    }
    return ids;
}

void vtkWindowImage::removeMeasurements(const QList<int> &ids)
{
    bool any = false;
    for (int id : ids)
        any = m_measurements.remove(id) || any;
    if (any)
        this->syncMeasurementActors();
}

void vtkWindowImage::setMeasurementsVisible(const QList<int> &ids, bool visible)
{
    bool any = false;
    for (int id : ids)
        any = m_measurements.setVisible(id, visible) || any;
    if (any)
        this->syncMeasurementActors();
}

void vtkWindowImage::clearAllMeasurements()
{
    this->clearMeasurementDraft();
    QList<int> ids;
    for (const auto &m : m_measurements.items())
        ids << m.id;
    this->removeMeasurements(ids);
    this->statusBar()->showMessage(u"All measurements cleared."_s, 3000);
}

void vtkWindowImage::clearMeasurement()
{
    // The one being placed first, as Esc does.
    if (!m_measPoints.empty()) {
        this->clearMeasurementDraft();
        return;
    }
    QList<int> ids = this->selectedMeasurementIds();
    if (ids.isEmpty() && m_measurements.size() == 1)
        ids << m_measurements.items().front().id;
    if (ids.isEmpty()) {
        this->statusBar()->showMessage(
                m_measurements.empty()
                        ? u"There is no measurement to clear."_s
                        : u"Several rulers and angles: select one in Session Data (or "
                          u"right-click it on the image) and remove it, or use Clear All "
                          u"Measurements."_s,
                5000);
        return;
    }
    this->removeMeasurements(ids);
    this->statusBar()->showMessage(ids.size() == 1 ? u"Measurement cleared."_s
                                                    : u"%1 measurements cleared."_s.arg(ids.size()),
                                   4000);
}

void vtkWindowImage::showMeasurementMenu(int id, const QPoint &globalPos)
{
    const visivo::meas::Measurement *m = m_measurements.find(id);
    if (!m)
        return;
    // No parent: a stack menu owned by the window would be deleted twice if the window went
    // away while the menu runs its loop.
    QMenu menu;
    menu.setToolTipsVisible(true);
    menu.setTitle(visivo::meas::rowText(*m));
    QAction *properties = menu.addAction(u"Properties…"_s);
    properties->setToolTip(u"Edit its colour, line, width and the size of its reading, in the "
                           u"Inspector."_s);
    menu.addSeparator();
    QAction *remove = menu.addAction(u"Remove"_s);
    remove->setToolTip(u"Take this %1 off the image."_s.arg(visivo::meas::kindName(m->kind).toLower()));
    const QPointer<vtkWindowImage> self(this);
    QAction *chosen = menu.exec(globalPos);
    if (!self)
        return;
    if (chosen == properties) {
        this->openMeasurementProperties(id);
        return;
    }
    if (chosen != remove)
        return;
    this->removeMeasurements({ id });
    this->statusBar()->showMessage(u"Measurement removed."_s, 4000);
}

void vtkWindowImage::openMeasurementProperties(int id)
{
    const visivo::meas::Measurement *m = m_measurements.find(id);
    if (!m)
        return;
    if (!m_measPropertiesBlock) {
        m_measPropertiesBlock = new MeasurementPropertiesBlock(this);
        m_measPropertiesBlock->hide();   // mounted below
        QObject::connect(m_measPropertiesBlock, &MeasurementPropertiesBlock::closeRequested, this,
                         [this]() { this->closeMeasurementProperties(); });
        QObject::connect(m_measPropertiesBlock, &MeasurementPropertiesBlock::measurementEdited, this,
                         &vtkWindowImage::applyMeasurementEdit);
    }
    m_measPropertiesBlock->showMeasurement(
            m->id, u"%1 %2"_s.arg(visivo::meas::kindName(m->kind)).arg(m->number), m->style);
    this->mountToolBlock(u"Measurement Properties"_s, m_measPropertiesBlock);
    m_measPropertiesBlock->activateWindow();   // a tool window; harmless in the Inspector
}

void vtkWindowImage::closeMeasurementPropertiesIfGone()
{
    // The measurement its properties were open for is gone (removed or cleared).
    if (m_measPropertiesBlock && !m_measurements.find(m_measPropertiesBlock->measurementId()))
        this->closeMeasurementProperties();
}

void vtkWindowImage::closeMeasurementProperties()
{
    if (!m_measPropertiesBlock)
        return;
    this->unmountToolBlock(u"Measurement Properties"_s, m_measPropertiesBlock);
    m_measPropertiesBlock->deleteLater();
    m_measPropertiesBlock = nullptr;
}

void vtkWindowImage::applyMeasurementEdit(int id, const visivo::meas::MeasurementStyle &style)
{
    if (!m_measurements.setStyle(id, style))
        return;
    // What the next ruler or angle starts with; written only when it changed.
    if (!(lastMeasurementStyle() == style)) {
        lastMeasurementStyle() = style;
        visivo::meas::saveLastMeasurementStyle(style);
    }
    // The actors are shared by every panel, so styling them is the edit in all of them.
    this->syncMeasurementActors();
}

void vtkWindowImage::clearMeasurementDraft()
{
    m_measPoints.clear();
    m_measHover.reset();
    m_measLineActor1->VisibilityOff();
    m_measLineActor2->VisibilityOff();
    if (m_measLabelActor) m_measLabelActor->VisibilityOff();
    this->updateDeleteAction();
    this->syncModeStrip();   // its hint names the next point, and updates the view hint
    if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
}

double vtkWindowImage::angularSeparationDeg(double vx1, double vy1, double vx2, double vy2) const
{
    if (!remoteHasCelestialAxes()) return -1.0;
    double lon1 = 0.0, lat1 = 0.0, lon2 = 0.0, lat2 = 0.0;
    if (!remoteNativeSkyAt(vx1, vy1, lon1, lat1) || !remoteNativeSkyAt(vx2, vy2, lon2, lat2))
        return -1.0;

    const double deg2rad = M_PI / 180.0;
    const double dlon = (lon2 - lon1) * deg2rad;
    const double la1 = lat1 * deg2rad;
    const double la2 = lat2 * deg2rad;
    const double a = std::sin(dlon / 2.0);
    const double b = std::sin((la2 - la1) / 2.0);
    const double h = b * b + std::cos(la1) * std::cos(la2) * a * a;
    return 2.0 * std::asin(std::sqrt(std::clamp(h, 0.0, 1.0))) * 180.0 / M_PI;
}

