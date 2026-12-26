#include "vtkWindowCatalogue3D.h"
#include "CubeViewportGeometry.h"
#include "theme/DockWidgets.h"
#include "CameraPresetActions.h"
#include "RemoteCameraPreset.h"
#include "RemotePointStyle.h"
#include "RemotePointView.h"
#include "RemoteRenderWidget.h"
#include "RaytraceViewport.h"
#include "ParticleLightReport.h"
#include "BlackHoleHistoryDialog.h"
#include "ObjectPropertiesDialog.h"
#include "SimulationDiagnosticsDialog.h"
#include "SnapshotMovie.h"
#include "SubfindTargetFraming.h"
#include "vtk/CubeAxesEdgeOnVtk.h"
#include "BoxAxisTicks.h"
#include "RaytraceSettingsPanel.h"
#include <vtkPointGaussianMapper.h>
#include "ui_vtkWindowCatalogue3D.h"

#include "app/DatasetName.h"
#include "app/DiagnosticsManager.h"
#include "DiagnosticsWindow.h"
#include "Catalogue3DTableModel.h"
#include "Catalogue3DParser.h"
#include "CataloguePlacement.h"
#include "theme/VisivoTheme.h"

// ── VTK ──────────────────────────────────────────────────────────────────────
#include <QVTKOpenGLNativeWidget.h>
#include <vtkActor.h>
#include <vtkAppendPolyData.h>
#include <vtkAxesActor.h>
#include <vtkBillboardTextActor3D.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCubeSource.h>
#include <vtkCubeAxesActor.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkGlyph3DMapper.h>
#include <vtkIntArray.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkLookupTable.h>
#include <vtkMath.h>
#include <vtkMatrix4x4.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkSphereSource.h>
#include <vtkTextProperty.h>

// ── Qt ───────────────────────────────────────────────────────────────────────
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMetaObject>
#include <QMouseEvent>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QStatusBar>
#include <QTableView>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <optional>

/// Returns true when @p errorText looks like a backend session-expiry error.
// ── std ───────────────────────────────────────────────────────────────────────
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "CatalogueWcsUtil.h"
#include "SelectionMarkerSize.h"

using namespace Qt::StringLiterals;

// ── Interaction ──
// Extracted verbatim from vtkWindowCatalogue3D.cpp.

void vtkWindowCatalogue3D::onMouseEvent(unsigned long eid)
{
    int x = 0, y = 0;
    ui->vtk->interactor()->GetEventPosition(x, y);

    if (eid == vtkCommand::LeftButtonDoubleClickEvent) {
        const int idx = entries.empty() ? -1 : pickNearestSource(x, y);
        qInfo() << "[catalogue3d] double-click observer fired, picked source:" << idx;
        if (idx >= 0) {
            // The gesture's first click has already selected (or deselected)
            // it; the double-click selects it, not toggle it a second time.
            if (idx != selectedIndex)
                setSelectedSource(idx);
            // A SubFind target is framed by its radius, as Source Info says;
            // any other source stays where it is (a double-click used to dive
            // in, which lost the view on dense catalogues).
            const bool frame = this->framingRadius(idx) > 0.0;
            qInfo() << "[catalogue3d] double-click selection index:" << idx
                    << (frame ? "(framing the target)" : "(no zoom action executed)");
            if (frame)
                this->centerOnSource(idx);
        } else {
            qInfo() << "[catalogue3d] double-click miss; clearing selection"
                    << "(no zoom action executed)";
            setSelectedSource(-1);
        }
        this->leftClickCandidate = false;
        return;
    }

    if (eid == vtkCommand::LeftButtonPressEvent) {
        leftButtonDown = true;
        leftClickCandidate = true;
        pressX = x;
        pressY = y;
        pressPickIndex = entries.empty() ? -1 : pickNearestSource(x, y);
        qInfo() << "[catalogue3d] left press observed; camera remains owned by VTK style";
        qInfo() << "[catalogue3d] left press position:" << pressX << pressY
                << "press-pick-index:" << pressPickIndex;
        return;
    }

    if (eid == vtkCommand::LeftButtonReleaseEvent) {
        leftButtonDown = false;
        // Treat as a click only when the pointer hasn't moved significantly.
        const int dx = x - pressX;
        const int dy = y - pressY;
        qInfo() << "[catalogue3d] left release position:" << x << y
                << "click-candidate dx/dy:" << dx << dy;
        const bool isClick = this->leftClickCandidate
                && (dx * dx + dy * dy <= clickDragThresholdPx * clickDragThresholdPx);
        this->leftClickCandidate = false;
        if (isClick && !entries.empty()) {
            qInfo() << "[catalogue3d] click accepted with threshold:" << clickDragThresholdPx;
            int idx = this->pressPickIndex;
            if (idx < 0) {
                idx = pickNearestSource(x, y);
            }
            qInfo() << "[catalogue3d] click selection hit/miss index:" << idx;
            if (idx >= 0) {
                setSelectedSource(idx == selectedIndex ? -1 : idx);
            } else {
                qInfo() << "[catalogue3d] selection cleared by empty click";
                setSelectedSource(-1);
            }
        } else if (isClick) {
            qInfo() << "[catalogue3d] click accepted on empty scene; selection cleared";
            setSelectedSource(-1);
        } else {
            qInfo() << "[catalogue3d] drag rejected for selection";
        }
        return;
    }

    // MouseMoveEvent: hover-highlight the nearest source (yellow sphere). Camera
    // drag stays owned by VTK. Picking is now cheap (one-time matrix + inline
    // projection), so it can run on motion — but throttle it so a flood of move
    // events can't saturate the pick on a multi-million-point catalogue.
    if (leftButtonDown) {
        // A drag past the threshold is a camera move, even if it comes back
        // to where it started: the release must not count as a click.
        const int dx = x - pressX;
        const int dy = y - pressY;
        if (dx * dx + dy * dy > clickDragThresholdPx * clickDragThresholdPx)
            this->leftClickCandidate = false;
        // Don't trail a stale highlight while rotating the camera.
        setHoveredSource(-1);
        return;
    }
    if (entries.empty())
        return;
    constexpr qint64 kHoverThrottleMs = 30;
    if (m_hoverThrottle.isValid() && m_hoverThrottle.elapsed() < kHoverThrottleMs)
        return;
    m_hoverThrottle.start();   // (re)start the throttle window
    setHoveredSource(pickNearestSource(x, y));
}

int vtkWindowCatalogue3D::pickNearestSource(int displayX, int displayY) const
{
    vtkCamera *camera = this->renderer ? this->renderer->GetActiveCamera() : nullptr;
    if (!camera)
        return -1;
    const int *size = this->renderer->GetSize();
    return this->pickNearestSource(camera, size[0], size[1], displayX, displayY);
}

int vtkWindowCatalogue3D::pickNearestSource(vtkCamera *camera, double w, double h,
                                            int displayX, int displayY) const
{
    // Nearest source whose screen projection is within hoverThresholdPx of the
    // click. Rather than a vtkCoordinate world→display transform per entry
    // (millions of virtual calls per click on large catalogues), fetch the
    // camera's composite world→clip matrix ONCE and project inline — same result
    // (verified to ≤1 px, the vtkCoordinate int-rounding, against VTK 9.6.2),
    // ~10–50× faster. Picking still scans every entry, so it stays exact and
    // independent of the render-budget LOD (which only thins the GPU-fed cloud).
    if (!camera || this->mappedPositions.empty())
        return -1;
    if (w <= 0.0 || h <= 0.0)
        return -1;

    // world → clip (homogeneous: x/y ∈ [-cw, cw] before the perspective divide,
    // cw = clip-w below). Assumes the configured perspective/trackball camera —
    // for a parallel projection cw would not be a behind-camera test.
    vtkMatrix4x4 *cpt = camera->GetCompositeProjectionTransformMatrix(w / h, -1.0, 1.0);
    double m[16];
    for (int i = 0; i < 16; ++i)
        m[i] = cpt->GetElement(i / 4, i % 4);

    double bestDist2 = hoverThresholdPx * hoverThresholdPx;
    int bestIdx = -1;

    const std::size_t n = this->mappedPositions.size();
    for (std::size_t i = 0; i < n; ++i) {
        const auto &p = this->mappedPositions[i];
        const double x = p[0], y = p[1], z = p[2];
        const double cw = m[12] * x + m[13] * y + m[14] * z + m[15];
        if (cw <= 0.0)
            continue;   // at or behind the camera plane
        const double cx = m[0] * x + m[1] * y + m[2] * z + m[3];
        const double cy = m[4] * x + m[5] * y + m[6] * z + m[7];
        const double sx = (cx / cw * 0.5 + 0.5) * w;   // NDC → viewport pixels
        const double sy = (cy / cw * 0.5 + 0.5) * h;
        const double dx = sx - displayX;
        const double dy = sy - displayY;
        const double dist2 = dx * dx + dy * dy;
        if (dist2 < bestDist2) {
            bestDist2 = dist2;
            bestIdx = static_cast<int>(i);
        }
    }
    return bestIdx;
}

double vtkWindowCatalogue3D::highlightRadius(int idx, double radiusFactor)
{
    // Ellipsoids, spheres and crosses are wrapped by the marker; points,
    // splats and arrows have no body of their own to wrap.
    const bool wrapsGlyph = this->geometryMode == GeometryMode::Ellipsoid
            || this->geometryMode == GeometryMode::Sphere
            || this->geometryMode == GeometryMode::Cross;
    const double inData = this->highlightRadiusInData(idx, radiusFactor, wrapsGlyph);

    // Then kept to a few pixels on screen, at the source's depth: sized by the
    // data alone it could cover half the view (a few particles in a large box,
    // a bright source's glyph) or shrink to nothing.
    vtkCamera *camera = this->renderer ? this->renderer->GetActiveCamera() : nullptr;
    const int *size = this->renderer ? this->renderer->GetSize() : nullptr;
    if (!camera || !size || idx < 0 || static_cast<std::size_t>(idx) >= this->mappedPositions.size())
        return inData;
    const auto &p = this->mappedPositions[static_cast<std::size_t>(idx)];
    double eye[3], dir[3];
    camera->GetPosition(eye);
    camera->GetDirectionOfProjection(dir);
    const double depth = (p[0] - eye[0]) * dir[0] + (p[1] - eye[1]) * dir[1]
            + (p[2] - eye[2]) * dir[2];
    const double perPixel = visivo::worldPerPixel(camera->GetParallelProjection() != 0,
                                                  camera->GetViewAngle(),
                                                  camera->GetParallelScale(), depth, size[1]);
    // The hover ring a little larger than the selection's, as in data units.
    visivo::MarkerPixelRange range = visivo::markerPixelRange(wrapsGlyph);
    const double ringScale = radiusFactor / 1.18;
    range.minPx *= ringScale;
    range.maxPx *= ringScale;
    return visivo::clampMarkerRadius(inData, perPixel, range);
}

void vtkWindowCatalogue3D::hideEdgeOnAxes()
{
    // The same rule and the same blanking as the cube's 3-D WCS axes (CubeAxesEdgeOnVtk.h).
    // Only a change of what is shown touches the actor, so a render with no camera change
    // modifies nothing.
    const std::array<bool, 3> shown =
            CubeAxesEdgeOn::shownAxes(this->cubeAxesActor.Get(), this->renderer->GetActiveCamera());
    if (shown != this->m_cubeAxisShown) {
        this->m_cubeAxisShown = shown;
        this->applyCubeAxesFaces();
    }
}

void vtkWindowCatalogue3D::applyCubeAxesFaces()
{
    const double rangeTop = visivo::boxAxisRangeTop(++this->m_cubeAxesRefreshes);
    for (int axis = 0; axis < 3; ++axis) {
        CubeAxesEdgeOn::AxisFace face;
        face.title = this->m_cubeAxisTitle[std::size_t(axis)];
        CubeAxesEdgeOn::setAxisFace(this->cubeAxesActor.Get(), axis,
                                    this->m_cubeAxisShown[std::size_t(axis)], face, rangeTop);
    }
}

void vtkWindowCatalogue3D::refreshHighlightSizes()
{
    // The camera moved: the markers keep their size on screen.
    if (this->selectedIndex >= 0)
        this->updateHighlightSphere(this->selectSphere.Get(), this->selectActor.Get(),
                                    this->selectedIndex, 1.18);
    if (this->hoveredIndex >= 0)
        this->updateHighlightSphere(this->hoverSphere.Get(), this->hoverActor.Get(),
                                    this->hoveredIndex, 1.35);
}

double vtkWindowCatalogue3D::highlightRadiusInData(int idx, double radiusFactor,
                                                   bool wrapsGlyph) const
{
    if (!wrapsGlyph) {
        // Points and splats have no glyph of their own: a marker sized by the
        // particles' mean spacing (∛(occupied volume / N), as the splats are sized), not
        // the catalogue glyph's size, which round a particle is a large sphere.
        double b[6];
        this->sourcePoints->GetBounds(b);
        const double dims[3] = { b[1] - b[0], b[3] - b[2], b[5] - b[4] };
        const double longest = std::max({ dims[0], dims[1], dims[2], 1.0e-6 });
        double volume = 1.0;
        for (const double d : dims)
            volume *= std::max(d, longest * 1.0e-3);
        const double n = std::max<double>(1.0, static_cast<double>(this->entries.size()));
        // Under one spacing: it marks the particle, it does not cover its
        // neighbours.
        return 0.6 * std::cbrt(volume * this->m_splatOccupied / n) * radiusFactor;
    }
    double tuple[3] = { defaultGlyphRadius, defaultGlyphRadius, defaultGlyphRadius };
    if (idx >= 0 && idx < this->glyphScaleVectors->GetNumberOfTuples())
        this->glyphScaleVectors->GetTuple(idx, tuple);
    return std::max({ tuple[0], tuple[1], tuple[2] }) * radiusFactor;
}

void vtkWindowCatalogue3D::updateHighlightSphere(vtkSphereSource *sphere, vtkActor *actor,
                                                  int idx, double radiusFactor)
{
    if (idx < 0 || static_cast<std::size_t>(idx) >= this->mappedPositions.size()) {
        actor->VisibilityOff();
        return;
    }
    const auto &position = this->mappedPositions[static_cast<std::size_t>(idx)];
    sphere->SetCenter(position[0], position[1], position[2]);
    sphere->SetRadius(this->highlightRadius(idx, radiusFactor));
    sphere->Update();
    actor->VisibilityOn();
}

void vtkWindowCatalogue3D::setHoveredSource(int idx)
{
    if (idx == hoveredIndex)
        return;
    hoveredIndex = idx;
    updateHighlightSphere(hoverSphere.Get(), hoverActor.Get(), idx, 1.35);
    renderWindow->Render();
}

void vtkWindowCatalogue3D::setSelectedSource(int idx)
{
    selectedIndex = idx;
    if (hoveredIndex >= 0) {
        hoveredIndex = -1;
        hoverActor->VisibilityOff();
    }
    updateHighlightSphere(selectSphere.Get(), selectActor.Get(), idx, 1.18);
    updateInfoPanel();
    qInfo() << "[catalogue3d] selected source index:" << idx;
    emit this->sourceSelectionChanged(idx);
    renderWindow->Render();
    // A selection the user made is told to the other SAMP tools by the row it
    // has in the original table; one a SAMP message made is not sent back.
    if (idx >= 0 && !this->m_applyingSampSelection) {
        const QString key = this->sampTableKey();
        this->ensureSampRowMap();
        const qint64 row = this->m_sampRowMap.rowFor(idx);
        if (!key.isEmpty() && row >= 0)
            emit this->sampRowActivated(key, row);
        if (this->m_sampBroadcastClicks)
            this->sendSelectedSourcePosition(QString(), /*quiet=*/true);
        // A line about an earlier selection ("TOPCAT highlighted row 12.")
        // would now describe a source that is no longer the selected one.
        if (!this->m_selectionStatus.isEmpty()
            && ui->labelStatus->text() == this->m_selectionStatus) {
            namespace cp = Catalogue3DParser::detail;
            const Catalogue3DEntry &e = this->entries[static_cast<std::size_t>(idx)];
            const bool named =
                    !cp::fieldString(e, this->schema, cp::detectedNameField(this->schema)).isEmpty();
            const QString name = cp::entryDisplayName(e, this->schema);   // "Row N" unnamed
            this->showSelectionStatus(named && row >= 0
                                              ? u"Selected %1 (row %2)."_s.arg(name).arg(row + 1)
                                              : u"Selected %1."_s.arg(name));
        }
    } else if (idx < 0 && !this->m_selectionStatus.isEmpty()
               && ui->labelStatus->text() == this->m_selectionStatus) {
        // Deselected: the line must not keep naming the old source.
        this->showSelectionStatus(u"No source selected."_s);
    }
}

void vtkWindowCatalogue3D::refreshSelectionAfterReplacement()
{
    if (this->selectedIndex >= static_cast<int>(this->entries.size()))
        this->selectedIndex = -1;
    // buildScene() made a new, hidden marker: put it back on the source.
    this->updateHighlightSphere(this->selectSphere.Get(), this->selectActor.Get(),
                                this->selectedIndex, 1.18);
    // The distance lines follow the model and the mode.
    this->updateInfoPanel();
    this->updateDockSelectionDetails();
    // The table was reset under the selection, so it is selected there again.
    // Not through setSelectedSource(): SAMP already knows this row.
    emit this->sourceSelectionChanged(this->selectedIndex);
}

QStringList vtkWindowCatalogue3D::pickDistanceLines(const Catalogue3DEntry &e) const
{
    // The applied model, named as the cosmology line names it.
    const QString model = this->m_appliedCosmologyModel == visivo::cosmology::customName()
            ? visivo::cosmology::describe(this->m_appliedCustomCosmology)
            : this->m_appliedCosmologyModel;
    return CataloguePlacement::pickLines(Catalogue3DParser::detail::entryDistance(e, this->schema),
                                         model, this->schema.hubbleH0);
}

void vtkWindowCatalogue3D::updateInfoPanel()
{
    if (selectedIndex < 0) {
        ui->labelInfo->setText(u"No source selected"_s);
        qInfo() << "[catalogue3d] details panel updated from selection: none";
        return;
    }

    const Catalogue3DEntry &e = entries[selectedIndex];
    const QString displayName = Catalogue3DParser::detail::entryDisplayName(e, this->schema);
    if (this->m_componentMetadata.value(u"catalogue_kind"_s).toString() == u"subfind"_s) {
        const QString kind = this->m_componentMetadata.value(u"object_kind"_s).toString();
        QString html = u"<b>%1 %2</b>"_s.arg(
                kind == u"group"_s ? u"FoF group"_s : u"Subhalo"_s,
                QString::number(e.sourceRow >= 0 ? e.sourceRow : selectedIndex));
        html += u"<br>Position: %1, %2, %3"_s
                        .arg(e.sceneX, 0, 'g', 7).arg(e.sceneY, 0, 'g', 7)
                        .arg(e.sceneZ, 0, 'g', 7);
        const QStringList priority = kind == u"group"_s
                ? QStringList{u"mvir"_s, u"rvir"_s, u"m500"_s, u"r500"_s,
                              u"m2500"_s, u"r2500"_s, u"num_subhalos"_s,
                              u"num_contaminated"_s}
                : QStringList{u"subhalo_mass"_s, u"half_mass_radius"_s, u"vmax"_s,
                              u"rmax"_s, u"group_number"_s};
        const QJsonObject radiusDefinitions =
                this->m_componentMetadata.value(u"radius_definitions"_s).toObject();
        for (const QString &field : priority) {
            const int column = this->schema.indexOf(field);
            if (column < 0 || column >= e.fields.size())
                continue;
            const QString value = e.fields.at(column).toString().trimmed();
            // R_vir, R500, R2500 with what they are defined against.
            const QString label = visivo::framing::radiusWithDefinition(
                    field, radiusDefinitions.value(field).toString());
            if (!value.isEmpty())
                html += u"<br>%1: %2"_s.arg(label.toHtmlEscaped(), value.toHtmlEscaped());
        }
        html += u"<br><br><span style='color:#b0b8c8'>Double-click this target to frame its physical radius.</span>"_s;
        ui->labelInfo->setText(html);
        qInfo() << "[catalogue3d] SubFind target details updated:" << selectedIndex;
        return;
    }
    const QString morphology = Catalogue3DParser::detail::entryMorphology(e, this->schema);
    const QStringList distanceLines = this->pickDistanceLines(e);
    const double redshift =
            Catalogue3DParser::detail::fieldDouble(e, this->schema, Catalogue3DParser::detail::detectedRedshiftField(this->schema));
    const double majorAxisArcmin =
            Catalogue3DParser::detail::entryMajorAxisArcmin(e, this->schema);
    const double minorAxisArcmin =
            Catalogue3DParser::detail::entryMinorAxisArcmin(e, this->schema);
    const double llsMajorKpc =
            Catalogue3DParser::detail::entryLlsMajorKpc(e, this->schema);
    const double llsMinorKpc =
            Catalogue3DParser::detail::entryLlsMinorKpc(e, this->schema);
    const double fluxMJy =
            Catalogue3DParser::detail::entryFluxMJy(e, this->schema);
    QString html;
    html += QStringLiteral("<b>%1</b>").arg(displayName.toHtmlEscaped());
    // Which row of the table it is, as the status line and TOPCAT number it
    // (an unnamed source is already called by it).
    if (e.sourceRow >= 0
        && !Catalogue3DParser::detail::fieldString(
                    e, this->schema, Catalogue3DParser::detail::detectedNameField(this->schema))
                    .isEmpty())
        html += QStringLiteral("<br>Row: %1").arg(e.sourceRow + 1);
    // A table of X/Y/Z positions has no sky position to report.
    if (std::isfinite(e.raDeg) && std::isfinite(e.decDeg)) {
        html += QStringLiteral("<br>RA: %1°").arg(e.raDeg, 0, 'f', 4);
        html += QStringLiteral("<br>Dec: %1°").arg(e.decDeg, 0, 'f', 4);
    }
    if (redshift > 0.0)
        html += QStringLiteral("<br>z: %1").arg(redshift, 0, 'f', 4);
    // Where the distance came from, and the uncertain flag (issue #265).
    for (const QString &line : distanceLines)
        html += u"<br>"_s + line.toHtmlEscaped();
    html += QStringLiteral("<br>Type: <i>%1</i>").arg(morphology.toHtmlEscaped());
    if (majorAxisArcmin > 0.0) {
        if (minorAxisArcmin > 0.0)
            html += QStringLiteral("<br>Size: %1′ × %2′")
                            .arg(majorAxisArcmin, 0, 'f', 1)
                            .arg(minorAxisArcmin, 0, 'f', 1);
        else
            html += QStringLiteral("<br>Size: %1′").arg(majorAxisArcmin, 0, 'f', 1);
    }
    if (llsMajorKpc > 0.0) {
        if (llsMinorKpc > 0.0)
            html += QStringLiteral("<br>LLS: %1 × %2 kpc")
                            .arg(llsMinorKpc, 0, 'f', 1)
                            .arg(llsMajorKpc, 0, 'f', 1);
        else
            html += QStringLiteral("<br>LLS: %1 kpc").arg(llsMajorKpc, 0, 'f', 1);
    }
    if (fluxMJy > 0.0)
        html += QStringLiteral("<br>Flux: %1 mJy").arg(fluxMJy, 0, 'f', 2);
    html += QStringLiteral(
            "<br><br><span style='color:#b0b8c8'>3D depth comes from RA/Dec + redshift or distance. Source shape is parametric.</span>");

    ui->labelInfo->setText(html);
    qInfo() << "[catalogue3d] details panel updated from selection:" << selectedIndex;
}

void vtkWindowCatalogue3D::toggleLabels(bool checked)
{
    if (checked && this->m_labelsSkippedDueToScale && labelActors.empty()) {
        // Labels were not built (too many sources). Tell the user instead of
        // silently doing nothing — the toggle isn't broken.
        const QString msg = u"Per-point labels are unavailable for catalogues over "
                            u"2000 sources (hover a source to see its name)."_s;
        ui->labelStatus->setText(msg);
        if (this->filterStatusLabel)
            this->filterStatusLabel->setText(msg);
        return;
    }
    for (auto &actor : labelActors)
        actor->SetVisibility(checked ? 1 : 0);
    if (!entries.empty())
        renderWindow->Render();
}

void vtkWindowCatalogue3D::toggleMorphColors(bool checked)
{
    glyphMapper->SetScalarVisibility(checked ? 1 : 0);
    pointsMapper->SetScalarVisibility(checked ? 1 : 0);
    gaussianMapper->SetScalarVisibility(checked ? 1 : 0);
    this->m_splatSolidOverride = false;   // the choice is the user's now
    this->keepSplatWeights();
    if (!checked) {
        glyphActor->GetProperty()->SetColor(0.75, 0.75, 0.85);
        pointsActor->GetProperty()->SetColor(0.75, 0.75, 0.85);
        gaussianActor->GetProperty()->SetColor(0.75, 0.75, 0.85);
    }
    if (checked) {
        this->updateColorMapping();
    }
    this->refreshColorbar();
    if (!entries.empty())
        renderWindow->Render();
    this->pushRemoteState();
}

void vtkWindowCatalogue3D::scaleChanged(int value)
{
    // Moved by the user (or a linked view): a change of shape keeps it.
    this->m_sliderAutomatic = false;
    Q_UNUSED(value);
    visivo::remote::SizeSliderTargets targets;
    targets.restyleLocal = [this]() {
        this->updateGlyphScales();
        if (this->geometryMode == GeometryMode::Gaussian)
            this->updateGaussianSplats();
        renderWindow->Render();
    };
    targets.updateServerViews = [this]() { this->pushRemoteState(); };
    visivo::remote::applySizeSlider(!entries.empty(), targets);
}

void vtkWindowCatalogue3D::resetCamera()
{
    RaytraceViewport *const rayView = this->shownRayView();
    {
        // With a ray-traced view on show the hidden VTK camera is not sent to the peers:
        // it may look another way and would override them (as in applyCameraPreset).
        const QScopedValueRollback<bool> applying(
                this->m_applyingComparisonUpdate, this->m_applyingComparisonUpdate || rayView);
        renderer->ResetCamera();
        if (rayView)
            this->m_comparisonCameraTracker.refit(this->comparisonCameraPose());
        renderWindow->Render();
    }
    if (this->m_remoteView)
        this->m_remoteView->send({ { u"type"_s, u"reset"_s } });
    // The ray-traced or components view has its own camera.
    if (rayView)
        rayView->resetCamera();
}

void vtkWindowCatalogue3D::applyCameraPreset(double azimuth, double elevation)
{
    RaytraceViewport *const rayView = this->shownRayView();
    if (rayView) {
        // The hidden VTK camera follows, but is not sent: its pose may be
        // older than the ray-traced one and would override the peers after
        // the preset below. The preset's cameraChanged reaches them.
        {
            const QScopedValueRollback<bool> applying(this->m_applyingComparisonUpdate, true);
            visivo::applyCameraPreset(this->renderer, azimuth, elevation);
            this->m_comparisonCameraTracker.refit(this->comparisonCameraPose());
            if (this->renderWindow)
                this->renderWindow->Render();
        }
        rayView->setCameraPreset(azimuth, elevation);
        return;
    }
    visivo::applyCameraPreset(this->renderer, azimuth, elevation);
    if (this->renderWindow)
        this->renderWindow->Render();
    const bool remote = this->m_remoteView && this->m_renderStack
            && this->m_remoteWidget
            && this->m_renderStack->currentWidget() == this->m_remoteWidget;
    if (remote)
        this->m_remoteView->send(visivo::remote::cameraPresetCommand(azimuth, elevation));
    this->onComparisonCameraFrame();
}

// Match a copilot field name against a comboMapColor item. Its item texts are
// "raw:<HEADER>" for data columns and friendly labels ("Morphology color",
// "Speed |v|") for the built-ins; accept the header with or without the "raw:"
// prefix, case-insensitively.
static int catalogueColorFieldIndex(QComboBox *combo, const QString &field)
{
    if (!combo)
        return -1;
    // Prefer a real data column ("raw:<HEADER>") so a column named like a built-in
    // label (e.g. a column literally called "Speed |v|") wins over the sentinel.
    for (int i = 0; i < combo->count(); ++i) {
        const QString text = combo->itemText(i);
        if (text.startsWith(u"raw:"_s, Qt::CaseInsensitive)
            && text.mid(4).compare(field, Qt::CaseInsensitive) == 0)
            return i;
    }
    // Fall back to a friendly built-in label (or an unprefixed exact match).
    for (int i = 0; i < combo->count(); ++i) {
        if (combo->itemText(i).compare(field, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

void vtkWindowCatalogue3D::applyCopilotActions(const QList<QJsonObject> &actions)
{
    // A point catalogue supports colour scale (Linear/Log/…), colour-by-field and
    // camera control; cube/image-only directives are ignored (harmless no-op).
    bool batchSetsScale = false;
    bool batchSetsColorField = false;
    bool batchResetsCamera = false;
    for (const QJsonObject &a : actions) {
        const QString t = a.value(u"type"_s).toString();
        if (t == u"set_scaling"_s)
            batchSetsScale = true;
        else if (t == u"set_color_field"_s)
            batchSetsColorField = true;
        else if (t == u"reset_camera"_s)
            batchResetsCamera = true;
    }
    if (!batchSetsScale && !batchSetsColorField && !batchResetsCamera)
        return;   // nothing applicable — leave any prior Undo point untouched

    // Fresh snapshot of only what this batch touches (per-batch "Undo latest").
    vtkCamera *camera = this->renderer ? this->renderer->GetActiveCamera() : nullptr;
    this->m_copilotUndo = CopilotUndo{};
    if (batchSetsScale && this->comboColorScale) {
        this->m_copilotUndo.scaleText = this->comboColorScale->currentText();
        this->m_copilotUndo.scaleCaptured = true;
    }
    if (batchSetsColorField && this->comboMapColor) {
        this->m_copilotUndo.colorFieldText = this->comboMapColor->currentText();
        this->m_copilotUndo.colorFieldCaptured = true;
    }
    if (batchResetsCamera && camera) {
        camera->GetPosition(this->m_copilotUndo.position);
        camera->GetFocalPoint(this->m_copilotUndo.focalPoint);
        camera->GetViewUp(this->m_copilotUndo.viewUp);
        this->m_copilotUndo.parallelScale = camera->GetParallelScale();
        this->m_copilotUndo.cameraCaptured = true;
        if (RaytraceViewport *ray = this->shownRayView())
            this->m_copilotUndo.rayCamera = ray->camera();
    }

    for (const QJsonObject &a : actions) {
        const QString type = a.value(u"type"_s).toString();
        if (type == u"set_scaling"_s && this->comboColorScale) {
            const QString scale = a.value(u"scale"_s).toString().trimmed();
            const int idx = this->comboColorScale->findText(scale, Qt::MatchFixedString);
            if (idx >= 0)
                this->comboColorScale->setCurrentIndex(idx);   // triggers recolour
        } else if (type == u"set_color_field"_s && this->comboMapColor) {
            const int idx = catalogueColorFieldIndex(
                    this->comboMapColor, a.value(u"field"_s).toString().trimmed());
            if (idx >= 0)
                this->comboMapColor->setCurrentIndex(idx);     // triggers recolour
        } else if (type == u"reset_camera"_s && camera) {
            this->resetCamera();
        }
    }
}

void vtkWindowCatalogue3D::undoCopilotActions()
{
    if (this->m_copilotUndo.scaleCaptured && this->comboColorScale) {
        const int idx = this->comboColorScale->findText(this->m_copilotUndo.scaleText,
                                                        Qt::MatchFixedString);
        if (idx >= 0)
            this->comboColorScale->setCurrentIndex(idx);
        this->m_copilotUndo.scaleCaptured = false;
    }
    if (this->m_copilotUndo.colorFieldCaptured && this->comboMapColor) {
        const int idx = this->comboMapColor->findText(this->m_copilotUndo.colorFieldText);
        if (idx >= 0)
            this->comboMapColor->setCurrentIndex(idx);
        this->m_copilotUndo.colorFieldCaptured = false;
    }
    vtkCamera *camera = this->renderer ? this->renderer->GetActiveCamera() : nullptr;
    if (camera && this->m_copilotUndo.cameraCaptured) {
        RaytraceViewport *const ray = this->shownRayView();
        {
            // As in resetCamera: a hidden VTK camera is not sent to the peers.
            const QScopedValueRollback<bool> applying(
                    this->m_applyingComparisonUpdate, this->m_applyingComparisonUpdate || ray);
            camera->SetPosition(this->m_copilotUndo.position);
            camera->SetFocalPoint(this->m_copilotUndo.focalPoint);
            camera->SetViewUp(this->m_copilotUndo.viewUp);
            camera->SetParallelScale(this->m_copilotUndo.parallelScale);
            if (this->renderer)
                this->renderer->ResetCameraClippingRange();
            if (ray)
                this->m_comparisonCameraTracker.refit(this->comparisonCameraPose());
            if (this->renderWindow)
                this->renderWindow->Render();
        }
        this->m_copilotUndo.cameraCaptured = false;
        if (ray && !this->m_copilotUndo.rayCamera.isEmpty()) {
            ray->setCamera(this->m_copilotUndo.rayCamera);
            // The reset reached the linked views: so does its Undo.
            this->broadcastComparisonRaytraceCamera(this->m_copilotUndo.rayCamera);
        }
    }
}

void vtkWindowCatalogue3D::updateGeometryMode()
{
    // By the item's text, not its index: "Arrows (velocity)" comes and goes
    // with the velocity columns.
    const QString shape = this->comboGeometry ? this->comboGeometry->currentText() : QString();
    if (shape == u"Sphere"_s)
        this->geometryMode = GeometryMode::Sphere;
    else if (shape == u"Point"_s)
        this->geometryMode = GeometryMode::Point;
    else if (shape == u"Cross"_s)
        this->geometryMode = GeometryMode::Cross;
    else if (shape == u"Gaussian splats"_s)
        this->geometryMode = GeometryMode::Gaussian;
    else if (shape == u"Arrows (velocity)"_s)
        this->geometryMode = GeometryMode::Velocity;
    else
        this->geometryMode = GeometryMode::Ellipsoid;
    // Ray-traced light overrides the shape while it is on; the combo keeps the
    // shape to return to. A table not open on the backend cannot have it: the
    // check goes back off here, before anything is changed for it (a custom
    // cosmology dropped for a view that will not come).
    if (this->m_rtLightCheck && this->m_rtLightCheck->isChecked()) {
        if (this->remoteDatasetId.isEmpty() || !this->m_renderStack) {
            const QSignalBlocker block(this->m_rtLightCheck);
            this->m_rtLightCheck->setChecked(false);
            this->statusBar()->showMessage(
                    u"The ray-traced view is prepared by the backend, and this table is not "
                    u"open there."_s, 6000);
        } else {
            this->geometryMode = GeometryMode::Raytraced;
        }
    }
    // Several components (#394), composed on the backend: the same rules, the two
    // checks being exclusive (a toggle clears the other before it gets here).
    if (this->m_componentsCheck && this->m_componentsCheck->isChecked()
        && this->geometryMode != GeometryMode::Raytraced) {
        if (!this->componentsAvailable()) {
            const QSignalBlocker block(this->m_componentsCheck);
            this->m_componentsCheck->setChecked(false);
            this->statusBar()->showMessage(
                    u"Several components are drawn by the backend, from a snapshot that has "
                    u"them and is open there."_s, 6000);
        } else {
            this->geometryMode = GeometryMode::Components;
        }
    }
    // Ray-traced or components: the view is drawn by the GPU or the backend, the
    // shapes stay as they were.
    if (this->geometryMode == GeometryMode::Raytraced)
        this->dropCustomCosmologyForServerView(u"The ray-traced view"_s);
    else if (this->geometryMode == GeometryMode::Components)
        this->dropCustomCosmologyForServerView(u"The components view"_s);
    else
        this->updateGlyphPipeline();
    // Points and splats are all one size, the slider's: no size column, and
    // the slider called what it sets. By the shape chosen, ray-traced or not:
    // while it is, these rows are only disabled (enablePointOnlyControls).
    const bool points = shape == u"Point"_s;
    const bool splats = shape == u"Gaussian splats"_s;
    if (this->comboSizeMode) {
        visivo::dock::setRowVisible(this->comboSizeMode, !points && !splats);
        visivo::dock::setRowKey(ui->sliderScale, points   ? u"Point size"_s
                                                 : splats ? u"Splat size"_s
                                                          : u"Scale"_s);
    }
    this->setRaytraced(this->geometryMode == GeometryMode::Raytraced);
    this->setComponentsView(this->geometryMode == GeometryMode::Components);
    // The rows that set the shapes do nothing in either backend-drawn view.
    this->enablePointOnlyControls(this->geometryMode != GeometryMode::Raytraced
                                  && this->geometryMode != GeometryMode::Components);
    // The splats' width choice shows for splats only (and may be asked of the
    // backend now), and the colour bar says what the shape is.
    this->updateSplatWidthControls();
    if (this->geometryMode == GeometryMode::Gaussian && !this->entries.empty())
        this->updateGaussianSplats();
    this->refreshColorbar();
    this->pushRemoteState();
    // A pane's header names the shape or "ray-traced": it follows the mode as it changes.
    this->paneHostOrSelf()->refreshPaneHeaders();
}

void vtkWindowCatalogue3D::updateSizeMode()
{
    this->mapSizeKey = this->comboSizeMode ? this->comboSizeMode->currentData().toString()
                                           : QStringLiteral("builtin:fixed");
    if (this->mapSizeKey == QStringLiteral("builtin:major")) {
        this->sizeMode = SizeMode::MajorAxis;
    } else if (this->mapSizeKey == QStringLiteral("builtin:lls")) {
        this->sizeMode = SizeMode::Lls;
    } else if (this->mapSizeKey == QStringLiteral("builtin:flux")) {
        this->sizeMode = SizeMode::Flux;
    } else {
        this->sizeMode = SizeMode::Fixed;
    }
    this->updateGlyphScales();
    this->renderWindow->Render();
}

void vtkWindowCatalogue3D::toggleSceneAxes(bool checked)
{
    this->axesWidget->SetEnabled(checked ? 1 : 0);
    this->renderWindow->Render();
    this->pushRemoteState();
}

void vtkWindowCatalogue3D::toggleBoundingBox(bool checked)
{
    this->cubeAxesActor->SetVisibility(checked ? 1 : 0);
    this->renderWindow->Render();
    this->pushRemoteState();
}

void vtkWindowCatalogue3D::toggleShells(bool checked)
{
    for (const auto &actor : this->shellActors) {
        actor->SetVisibility(checked ? 1 : 0);
    }
    this->renderWindow->Render();
}

void vtkWindowCatalogue3D::updateDockSelectionDetails()
{
    if (!this->catalogueDetailsView) {
        return;
    }
    if (this->selectedIndex < 0 || this->selectedIndex >= static_cast<int>(this->entries.size())) {
        this->catalogueDetailsView->clear();
        qInfo() << "[catalogue3d] catalogue details view cleared";
        return;
    }
    const auto &entry = this->entries[static_cast<std::size_t>(this->selectedIndex)];
    QString details;
    details += QStringLiteral("Name: %1\n")
                       .arg(Catalogue3DParser::detail::entryDisplayName(entry, this->schema));
    if (std::isfinite(entry.raDeg) && std::isfinite(entry.decDeg)) {
        details += QStringLiteral("RA: %1\n").arg(entry.raDeg, 0, 'f', 6);
        details += QStringLiteral("Dec: %1\n").arg(entry.decDeg, 0, 'f', 6);
    }
    for (const QString &line : this->pickDistanceLines(entry))
        details += line + u'\n';
    details += QStringLiteral("Morphology: %1\n")
                       .arg(Catalogue3DParser::detail::entryMorphology(entry, this->schema));
    const QString rawDetails = this->fallbackDetailsText(entry);
    if (!rawDetails.isEmpty()) {
        details += QStringLiteral("\nRaw fields\n%1").arg(rawDetails);
    }
    this->catalogueDetailsView->setPlainText(details);
    qInfo() << "[catalogue3d] catalogue details view updated for selection:" << this->selectedIndex;
}

void vtkWindowCatalogue3D::syncTableSelection(int index)
{
    if (!this->catalogueTableView || !this->catalogueTableView->selectionModel() || !this->catalogueTableModel) {
        return;
    }
    // The table's own click: its selection (several rows, with Shift or
    // Cmd/Ctrl) is the user's, and collapsing it to the current row would
    // undo it. A pick from anywhere else (the 3-D view, a SAMP highlight)
    // replaces it with that one row.
    if (this->tableDrivenSelection)
        return;
    this->syncingTableSelection = true;
    if (index < 0 || index >= this->catalogueTableModel->rowCount()) {
        this->catalogueTableView->clearSelection();
    } else {
        // A column the view shows: QTableView::scrollTo() does nothing for an
        // index in a hidden column, and column 0 (Name) is hidden for a table
        // without names (applyPointTableLayout), so the table never scrolled.
        int column = 0;
        const int columns = this->catalogueTableModel->columnCount();
        while (column < columns && this->catalogueTableView->isColumnHidden(column))
            ++column;
        if (column >= columns)
            column = 0;
        const QModelIndex modelIndex = this->catalogueTableModel->index(index, column);
        this->catalogueTableView->selectionModel()->setCurrentIndex(
                modelIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        this->catalogueTableView->scrollTo(modelIndex, QAbstractItemView::PositionAtCenter);
    }
    this->syncingTableSelection = false;
}

double vtkWindowCatalogue3D::framingRadius(int idx, QString *field) const
{
    if (idx < 0 || idx >= static_cast<int>(this->entries.size())
        || this->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"subfind"_s)
        return 0.0;
    // The column the markers are sized by first, so the frame matches the
    // sphere drawn around the target; then the usual order.
    QString sizedBy;
    if (this->mapSizeKey.startsWith(u"raw:"_s))
        sizedBy = this->rawHeaders.value(this->mapSizeKey.mid(4).toInt()).toLower();
    const Catalogue3DEntry &entry = this->entries[static_cast<std::size_t>(idx)];
    for (const QString &candidate : visivo::framing::radiusFieldOrder(sizedBy)) {
        bool ok = false;
        const double radius =
                Catalogue3DParser::detail::fieldDouble(entry, this->schema, candidate, &ok);
        if (ok && radius > 0.0 && std::isfinite(radius)) {
            if (field)
                *field = candidate;
            return radius;
        }
    }
    return 0.0;
}

/// The x, y, z of one row, as the catalogue lists them; none when a coordinate
/// is missing or not finite.
static std::optional<std::array<double, 3>> entryPosition(const Catalogue3DEntry &entry,
                                                          const Catalogue3DSchema &schema)
{
    std::array<double, 3> position{};
    const QString names[] = { u"x"_s, u"y"_s, u"z"_s };
    for (int axis = 0; axis < 3; ++axis) {
        bool ok = false;
        position[axis] = Catalogue3DParser::detail::fieldDouble(entry, schema, names[axis], &ok);
        if (!ok || !std::isfinite(position[axis]))
            return std::nullopt;
    }
    return position;
}

std::optional<std::array<double, 3>> vtkWindowCatalogue3D::selectedPosition() const
{
    const int idx = this->selectedIndex;
    if (idx < 0 || idx >= static_cast<int>(this->entries.size()))
        return std::nullopt;
    return entryPosition(this->entries[static_cast<std::size_t>(idx)], this->schema);
}

/// A row's position read from the columns the schema calls its x, y, z (SGX, POSX…),
/// with the names of those columns; none when the row lacks one.
static std::optional<visivo::selection::RegionCentre> rowRegionCentre(
        const Catalogue3DEntry &entry, const Catalogue3DSchema &schema, double radius,
        const QString &label)
{
    visivo::selection::RegionCentre centre;
    centre.fields = { schema.xFieldName, schema.yFieldName, schema.zFieldName };
    for (int axis = 0; axis < 3; ++axis) {
        bool ok = false;
        centre.position[axis] =
                Catalogue3DParser::detail::fieldDouble(entry, schema, centre.fields[axis], &ok);
        if (!ok || !std::isfinite(centre.position[axis]))
            return std::nullopt;
    }
    centre.radius = radius;
    centre.label = label;
    return centre;
}

std::optional<visivo::selection::RegionCentre> vtkWindowCatalogue3D::pickedRegionCentre() const
{
    const int idx = this->selectedIndex;
    if (idx < 0 || idx >= static_cast<int>(this->entries.size()))
        return std::nullopt;
    return rowRegionCentre(this->entries[static_cast<std::size_t>(idx)], this->schema, 0.0,
                           u"the selected particle"_s);
}

std::optional<visivo::selection::RegionCentre> vtkWindowCatalogue3D::subfindRegionCentre(
        QString *why) const
{
    const Catalogue3DEntry *entry = nullptr;
    const vtkWindowCatalogue3D *window = this->subfindWindowInSession(&entry, true, why);
    if (!window)
        return std::nullopt;
    return rowRegionCentre(*entry, window->schema, window->framingRadius(window->selectedIndex),
                           window->centreChoiceOf(*entry).label);
}

bool vtkWindowCatalogue3D::isSnapshotOf(const vtkWindowCatalogue3D *catalogue) const
{
    // Only a Gadget particle table has a snapshot the catalogue can be of; any other
    // window (a catalogue itself, a VBT) takes the object it is given, as it always did.
    if (this->m_tableFormat != u"gadget"_s
        || this->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"particles"_s)
        return true;
    return visivo::profiles::catalogueMatchesSnapshot(
            visivo::profiles::snapshotOfCatalogue(catalogue->filepath, this->filepath),
            visivo::profiles::snapshotHeadersAgree(this->m_snapshotMetadata,
                                                   catalogue->m_snapshotMetadata));
}

const vtkWindowCatalogue3D *vtkWindowCatalogue3D::subfindWindowInSession(
        const Catalogue3DEntry **picked, bool ofThisSnapshot, QString *why) const
{
    bool ofAnother = false;
    // The target must be open in the same backend session: the profile
    // route looks its row up there.
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        const auto *window = qobject_cast<const vtkWindowCatalogue3D *>(widget);
        if (!window || window->backendUrl != this->backendUrl
            || window->remoteSessionId != this->remoteSessionId
            || window->remoteDatasetId.isEmpty()
            || window->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"subfind"_s)
            continue;
        const int idx = window->selectedIndex;
        if (idx < 0 || idx >= static_cast<int>(window->entries.size()))
            continue;
        const Catalogue3DEntry &entry = window->entries[static_cast<std::size_t>(idx)];
        if (entry.sourceRow < 0)
            continue;
        if (ofThisSnapshot && !this->isSnapshotOf(window)) {
            ofAnother = true;
            continue;
        }
        if (picked)
            *picked = &entry;
        return window;
    }
    if (why)
        *why = ofAnother
                ? u"The SubFind object selected is of another snapshot than this table's: select "
                  u"one in the catalogue of this snapshot."_s
                : u"Select a group or subhalo in the SubFind catalogue window of this snapshot "
                  u"first."_s;
    return nullptr;
}

visivo::profiles::CentreChoice vtkWindowCatalogue3D::centreChoiceOf(
        const Catalogue3DEntry &entry) const
{
    visivo::profiles::CentreChoice target;
    target.mode = visivo::profiles::CentreMode::Target;
    target.targetDatasetId = this->remoteDatasetId;
    target.targetRow = entry.sourceRow;
    namespace cp = Catalogue3DParser::detail;
    const QString name = cp::fieldString(entry, this->schema, cp::detectedNameField(this->schema));
    target.label = u"%1 (row %2 of %3)"_s.arg(name.isEmpty() ? u"target"_s : name)
                           .arg(entry.sourceRow)
                           .arg(this->shownName());
    // Where it is, for the dialog's Point fields and the smoothed slice's centre.
    if (const auto position = entryPosition(entry, this->schema))
        target.targetPosition = *position;
    // The columns it has: whether a radius in R_200 or R_500 can be read from its row.
    for (const QJsonValue &column : this->m_componentMetadata.value(u"columns"_s).toArray())
        target.targetColumns << column.toString();
    return target;
}

std::optional<visivo::profiles::CentreChoice> vtkWindowCatalogue3D::subfindTargetInSession() const
{
    const Catalogue3DEntry *entry = nullptr;
    const vtkWindowCatalogue3D *window = this->subfindWindowInSession(&entry, true);
    if (!window)
        return std::nullopt;
    return window->centreChoiceOf(*entry);
}

std::optional<visivo::profiles::CentreChoice> vtkWindowCatalogue3D::selectedSubfindObject() const
{
    if (this->remoteDatasetId.isEmpty()
        || this->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"subfind"_s)
        return std::nullopt;
    const int idx = this->selectedIndex;
    if (idx < 0 || idx >= static_cast<int>(this->entries.size()))
        return std::nullopt;
    const Catalogue3DEntry &entry = this->entries[static_cast<std::size_t>(idx)];
    if (entry.sourceRow < 0)
        return std::nullopt;
    return this->centreChoiceOf(entry);
}

visivo::SimulationContext vtkWindowCatalogue3D::simulationContext() const
{
    visivo::SimulationContext context;
    if (this->m_snapshotMetadata.isEmpty())
        return context;   // not a snapshot of a run: nothing to date
    context.valid = true;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    // An isolated run is dated by its time, not by the redshift its header holds.
    context.redshift = visivo::stamp::snapshotRedshift(this->m_snapshotMetadata);
    context.time = this->m_snapshotMetadata.value(u"time"_s).toDouble(nan);
    if (visivo::periodicBoxKnown(this->m_snapshotMetadata))
        context.box = this->m_snapshotMetadata.value(u"box_size"_s).toDouble(0.0);
    // Positions in physical kpc as the snapshot declares them (a/h included).
    const QJsonObject x = this->m_componentMetadata.value(u"physical"_s).toObject()
                                  .value(u"x"_s).toObject();
    if (x.value(u"unit"_s).toString() == u"kpc"_s)
        context.kpcPerUnit = x.value(u"factor"_s).toDouble(0.0);

    const BackendPointSeriesResult &series = this->m_snapshotSeries;
    if (!series.valid || series.paths.size() < 2 || series.index < 0
        || !SnapshotTimelineSteps::timelineApplies(this->m_cataloguePaths.size()))
        return context;
    context.paths = series.paths;
    context.numbers = series.numbers;
    context.openable = this->timelineAvailability();
    context.index = series.index;

    // The object to follow: the SubFind object picked in a catalogue of this
    // session, if that catalogue is one of this run's outputs.
    const Catalogue3DEntry *entry = nullptr;
    const vtkWindowCatalogue3D *catalogue = this->subfindWindowInSession(&entry);
    if (!catalogue || !entry)
        return context;
    const auto position = entryPosition(*entry, catalogue->schema);
    const int number = visivo::profiles::gadgetOutputNumber(
            QFileInfo(visivo::datasetFilePath(catalogue->filepath)).fileName());
    const int objectIndex = context.numbers.indexOf(number);
    if (!position || objectIndex < 0)
        return context;
    namespace cp = Catalogue3DParser::detail;
    const auto column = [&](const QString &name) {
        bool ok = false;
        const double value = cp::fieldDouble(*entry, catalogue->schema, name, &ok);
        return ok && std::isfinite(value) ? value : nan;
    };
    visivo::track::Object object;
    object.position = *position;
    // The ID whole, never through a double: the IDs of a large run pass 2^53.
    const int idColumn = catalogue->schema.indexOf(u"most_bound_id"_s);
    object.id = idColumn >= 0 && idColumn < entry->fields.size()
            ? visivo::track::idFromVariant(entry->fields.at(idColumn)) : 0;
    const double subhaloMass = column(u"subhalo_mass"_s);
    object.mass = std::isfinite(subhaloMass) ? subhaloMass : column(u"group_mass"_s);
    const double radius = catalogue->framingRadius(catalogue->selectedIndex);
    object.radius = radius > 0.0 ? radius : nan;
    object.row = entry->sourceRow;
    // Where the box's coordinates start: the shift the backend states for a
    // snapshot kept centred on the origin, else judged from the extremes of the
    // positions this catalogue lists (a sample of a few thousand rows), so that a
    // target near a face wraps into the snapshot's own range.
    if (context.box > 0.0) {
        const double stated = catalogue->m_snapshotMetadata.value(u"position_shift"_s).toDouble(0.0);
        if (stated < 0.0 && std::abs(stated + 0.5 * context.box) < 1e-6 * context.box) {
            context.boxOrigin = stated;
        } else {
            double lowest = std::numeric_limits<double>::infinity();
            double highest = -lowest;
            const std::size_t stride = std::max<std::size_t>(1, catalogue->entries.size() / 4096);
            for (std::size_t i = 0; i < catalogue->entries.size(); i += stride) {
                const auto at = entryPosition(catalogue->entries[i], catalogue->schema);
                if (!at)
                    continue;
                for (const double c : *at) {
                    lowest = std::min(lowest, c);
                    highest = std::max(highest, c);
                }
            }
            context.boxOrigin = visivo::track::boxOrigin(lowest, highest, context.box);
        }
    }
    context.object = object;
    context.objectIndex = objectIndex;
    context.objectLabel = catalogue->centreChoiceOf(*entry).label;
    context.catalogueDatasetId = catalogue->remoteDatasetId;
    return context;
}

QString vtkWindowCatalogue3D::openParticleDatasetInSession(int type) const
{
    const QString snapshot = visivo::datasetFilePath(this->filepath);
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        const auto *window = qobject_cast<const vtkWindowCatalogue3D *>(widget);
        if (!window || window->backendUrl != this->backendUrl
            || window->remoteSessionId != this->remoteSessionId
            || window->remoteDatasetId.isEmpty()
            || window->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"particles"_s
            || window->m_componentMetadata.value(u"type"_s).toInt(-1) != type
            || visivo::datasetFilePath(window->filepath) != snapshot)
            continue;
        return window->remoteDatasetId;
    }
    return QString();
}

vtkWindowCatalogue3D *vtkWindowCatalogue3D::gasWindowOfSnapshot(QString *why) const
{
    // The snapshot a catalogue belongs to is told by the files first: the gas opened from the
    // snapshot that lies where the backend looks for the one beside the catalogue. Runs
    // sharing every header value cannot be told apart otherwise. Only when the files' places
    // say nothing do the headers decide, and then for a single window.
    QVector<visivo::profiles::GasWindowCandidate> candidates;
    QVector<vtkWindowCatalogue3D *> windows;
    QSet<QString> datasets;
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        auto *window = qobject_cast<vtkWindowCatalogue3D *>(widget);
        if (!window || window == this || window->backendUrl != this->backendUrl
            || window->remoteSessionId != this->remoteSessionId
            || window->remoteDatasetId.isEmpty() || window->m_tableFormat != u"gadget"_s
            || window->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"particles"_s
            || window->m_componentMetadata.value(u"type"_s).toInt(-1) != 0)
            continue;
        // A comparison window of a table shows the same dataset: one candidate, not two.
        if (datasets.contains(window->remoteDatasetId))
            continue;
        datasets.insert(window->remoteDatasetId);
        visivo::profiles::GasWindowCandidate candidate;
        candidate.identity =
                visivo::profiles::snapshotOfCatalogue(this->filepath, window->filepath);
        candidate.header = visivo::profiles::snapshotHeadersAgree(this->m_snapshotMetadata,
                                                                  window->m_snapshotMetadata);
        candidate.redshift = window->m_snapshotMetadata.value(u"redshift"_s).toDouble(
                std::numeric_limits<double>::quiet_NaN());
        candidates.append(candidate);
        windows.append(window);
    }
    const visivo::profiles::GasWindowChoice choice = visivo::profiles::chooseGasWindow(candidates);
    if (choice.index < 0) {
        if (why)
            *why = choice.why;
        return nullptr;
    }
    return windows[choice.index];
}

SimulationDiagnosticsDialog *vtkWindowCatalogue3D::createDiagnosticsDialog(
        std::function<std::optional<visivo::profiles::CentreChoice>()> target)
{
    // The population of the rows on screen: the applied filters, followed as they change,
    // not the list being edited.
    auto *dialog = new SimulationDiagnosticsDialog(
            this->backendUrl, this->backendToken, this->remoteSessionId, this->remoteDatasetId,
            this->numericColumns(), this->m_appliedFilters.filters(), this);
    // It works on this window's dataset: when the window goes, so does the dialog, also once a
    // tool of another window has put it in that window's Results row (#1005).
    QObject::connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    QObject::connect(this, &vtkWindowCatalogue3D::appliedFiltersChanged, dialog,
                     &SimulationDiagnosticsDialog::setFilters);
    const QPointer<vtkWindowCatalogue3D> self(this);
    dialog->setCentreSources(
            [self]() -> std::optional<std::array<double, 3>> {
                return self ? self->selectedPosition() : std::nullopt;
            },
            target ? std::move(target)
                   : std::function<std::optional<visivo::profiles::CentreChoice>()>(
                             [self]() -> std::optional<visivo::profiles::CentreChoice> {
                                 return self ? self->subfindTargetInSession() : std::nullopt;
                             }));
    // The star formation needs the gas and the stars of this snapshot: the other type is a
    // window's open table, or opened by the backend from its reference.
    dialog->setSnapshot(this->filepath, this->m_tableFormat, this->m_componentMetadata,
                        [self](int type) {
                            return self ? self->openParticleDatasetInSession(type) : QString();
                        });
    return dialog;
}

SimulationDiagnosticsDialog *vtkWindowCatalogue3D::openObjectDialog(bool starFormation)
{
    const QString title = starFormation ? u"Star Formation of This Object"_s
                                        : u"Profiles of This Object"_s;
    if (this->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"subfind"_s) {
        QMessageBox::information(this, title,
                                 u"This is for an object of a SubFind catalogue: open one and "
                                 u"select a group or subhalo."_s);
        return nullptr;
    }
    if (!this->selectedSubfindObject()) {
        QMessageBox::information(this, title,
                                 u"Select a group or subhalo of this catalogue first."_s);
        return nullptr;
    }
    QString why;
    vtkWindowCatalogue3D *gas = this->gasWindowOfSnapshot(&why);
    if (!gas) {
        QMessageBox::information(this, title, why);
        return nullptr;
    }
    // The same object of the same table already has its window: used again, not opened
    // twice (it is the one this tool has on show, when its result was left open).
    const std::optional<visivo::profiles::CentreChoice> object = this->selectedSubfindObject();
    const CatalogueToolGate::Tool tool = starFormation
            ? CatalogueToolGate::Tool::ObjectStarFormation
            : CatalogueToolGate::Tool::ObjectProfiles;
    if (SimulationDiagnosticsDialog *open = m_diagnostics[static_cast<std::size_t>(tool)]) {
        if (object && open->canShowObject(gas->remoteDatasetId, *object, starFormation)) {
            open->showObjectAgain(starFormation);
            return open;
        }
    }
    // The object of THIS window, not another SubFind window's selection.
    const QPointer<vtkWindowCatalogue3D> self(this);
    SimulationDiagnosticsDialog *dialog = gas->createDiagnosticsDialog(
            [self]() -> std::optional<visivo::profiles::CentreChoice> {
                return self ? self->selectedSubfindObject() : std::nullopt;
            });
    this->hostDiagnostics(dialog, tool);   // before showObject starts its run
    dialog->detachParameters({ starFormation ? SimulationDiagnosticsDialog::Kind::Star
                                             : SimulationDiagnosticsDialog::Kind::Profile });
    // One step from the object to its plot: the run starts here (Cancel stops it) and
    // opens the result window.
    dialog->showObject(starFormation);
    return dialog;
}

bool vtkWindowCatalogue3D::isBlackHoleTable() const
{
    // Gadget type 5 of a snapshot: the table the black-hole logs belong to.
    return this->m_pointTable && this->m_componentMetadata.value(u"type"_s).toInt(-1) == 5
            && (this->schema.indexOf(u"id"_s) >= 0 || this->schema.indexOf(u"ID"_s) >= 0);
}

void vtkWindowCatalogue3D::openBlackHoleHistory()
{
    const QString title = u"Black-Hole History"_s;
    if (!this->isBlackHoleTable()) {
        QMessageBox::information(this, title,
                                 u"This is for the black-hole particles of a Gadget snapshot "
                                 u"(particle type 5): open that table."_s);
        return;
    }
    // The black hole picked here, by the ID column of its row.
    QVector<qint64> ids;
    const int row = this->selectedIndex;
    if (row >= 0 && row < static_cast<int>(this->entries.size())) {
        int column = this->schema.indexOf(u"id"_s);
        if (column < 0)
            column = this->schema.indexOf(u"ID"_s);
        const QVariantList &fields = this->entries[static_cast<std::size_t>(row)].fields;
        bool ok = false;
        const qint64 id = column >= 0 && column < fields.size() ? fields.at(column).toLongLong(&ok) : 0;
        if (ok)
            ids << id;
    }
    if (this->m_blackHoleHistory) {
        // The same run: the black hole picked now is drawn with the others.
        if (!ids.isEmpty())
            this->m_blackHoleHistory->showBlackHole(ids.first());
        this->showBlackHoleTab(this->m_blackHoleHistory);
        return;
    }
    BlackHoleHistoryDialog::Source source;
    source.backendUrl = this->backendUrl;
    source.backendToken = this->backendToken;
    source.sessionId = this->remoteSessionId;
    source.snapshot = visivo::datasetFilePath(this->filepath);
    auto *dialog = new BlackHoleHistoryDialog(source, ids, this);
    this->m_blackHoleHistory = dialog;
    // A pane window closed while the host lives: its tab in the host's row goes with it.
    QObject::connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    this->showBlackHoleTab(dialog);
}

void vtkWindowCatalogue3D::openObjectProperties()
{
    const QString title = u"Object Properties"_s;
    if (this->m_componentMetadata.value(u"catalogue_kind"_s).toString() != u"subfind"_s) {
        QMessageBox::information(this, title,
                                 u"This is for a SubFind or FoF catalogue: open one of a "
                                 u"snapshot's groups or subhalos."_s);
        return;
    }
    if (this->remoteDatasetId.isEmpty()) {
        QMessageBox::information(this, title, u"The catalogue needs to be open on the backend."_s);
        return;
    }
    if (this->m_objectProperties) {
        this->showObjectPropertiesTab(this->m_objectProperties);
        return;
    }
    // The snapshot's particles come from the gas window of the same snapshot (as for the
    // profiles of an object): it names the files, and its table and the other types' tables
    // are used when they are open, else the backend opens them for the run.
    QString why;
    vtkWindowCatalogue3D *gas = this->gasWindowOfSnapshot(&why);
    if (!gas) {
        QMessageBox::information(this, title, why);
        return;
    }
    ObjectPropertiesDialog::Source source;
    source.backendUrl = this->backendUrl;
    source.backendToken = this->backendToken;
    source.sessionId = this->remoteSessionId;
    source.catalogueDatasetId = this->remoteDatasetId;
    source.catalogueName = this->shownName();
    source.cataloguePath = visivo::datasetFilePath(this->filepath);
    source.objectKind = this->m_componentMetadata.value(u"object_kind"_s).toString();
    source.snapshotReference = gas->filepath;
    source.snapshot = gas->m_snapshotMetadata;
    const QPointer<vtkWindowCatalogue3D> gasWindow(gas);
    auto *dialog = new ObjectPropertiesDialog(
            source,
            [gasWindow](int type) {
                return gasWindow ? gasWindow->openParticleDatasetInSession(type) : QString();
            },
            this);
    this->m_objectProperties = dialog;
    QObject::connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    const QPointer<vtkWindowCatalogue3D> self(this);
    // The black-hole history of one of its objects opens in the same row.
    dialog->setBlackHoleHost([self](QWidget *history) {
        if (self)
            self->showBlackHoleTab(history);
    });
    // A row or a point picked in the dialog selects the object here, and frames it when the
    // dialog says so (a double-click, a point) ...
    QObject::connect(dialog, &ObjectPropertiesDialog::objectActivated, this,
                     [self](qint64 row, bool frame) {
                         if (self)
                             self->selectCatalogueRow(row, frame);
                     });
    // ... and what is selected here is marked in the dialog.
    QObject::connect(this, &vtkWindowCatalogue3D::sourceSelectionChanged, dialog,
                     [self, dialog](int idx) {
                         if (!self || idx < 0 || idx >= static_cast<int>(self->entries.size()))
                             dialog->setSelectedObject(-1);
                         else
                             dialog->setSelectedObject(
                                     self->entries[static_cast<std::size_t>(idx)].sourceRow);
                     });
    if (this->selectedIndex >= 0 && this->selectedIndex < static_cast<int>(this->entries.size()))
        dialog->setSelectedObject(
                this->entries[static_cast<std::size_t>(this->selectedIndex)].sourceRow);
    this->showObjectPropertiesTab(dialog);
}

bool vtkWindowCatalogue3D::selectCatalogueRow(qint64 sourceRow, bool frame)
{
    CatalogueSelection::Key key;
    key.sourceRow = sourceRow;
    const int idx = CatalogueSelection::indexOf(this->entries, this->schema, key);
    if (idx < 0) {
        this->showSelectionStatus(
                u"Object %1 is not among the rows loaded in this window (filtered out, or not "
                u"loaded yet)."_s.arg(sourceRow));
        return false;
    }
    if (idx != this->selectedIndex)
        this->setSelectedSource(idx);
    // As a double-click on a row of the window's own table: centred on the source, and by its
    // radius when it has one (a FoF catalogue has none: the view keeps its distance).
    if (frame)
        this->centerOnSource(idx);
    return true;
}

std::optional<visivo::crop::Object> vtkWindowCatalogue3D::subfindObjectInSession() const
{
    const Catalogue3DEntry *entry = nullptr;
    const vtkWindowCatalogue3D *window = this->subfindWindowInSession(&entry);
    if (!window)
        return std::nullopt;
    visivo::crop::Object object;
    // A group catalogue lists groups and subhaloes in separate components.
    object.kind = window->m_componentMetadata.value(u"object_kind"_s).toString() == u"group"_s
            ? u"group"_s : u"subhalo"_s;
    object.index = static_cast<int>(entry->sourceRow);
    // The catalogue the object is in focus in, not one the backend would guess.
    object.catalogue = visivo::datasetFilePath(window->filepath);
    object.label = u"%1 %2 of %3"_s.arg(object.kind).arg(entry->sourceRow).arg(window->shownName());
    return object;
}

void vtkWindowCatalogue3D::centerOnSource(int idx, double zoomFactor)
{
    if (idx < 0 || idx >= static_cast<int>(this->entries.size())
        || static_cast<std::size_t>(idx) >= this->mappedPositions.size())
        return;
    // The camera of the view on screen: the backend's for a Remote view (it
    // is asked for), so the target is framed from where the user looks. The
    // target by its key: a filter may replace the rows meanwhile.
    const CatalogueSelection::Key key = CatalogueSelection::keyOf(this->entries, this->schema, idx);
    const quint64 request = ++this->m_frameRequest;
    this->viewCamera([self = QPointer<vtkWindowCatalogue3D>(this), request, key,
                      zoomFactor](const QJsonObject &camera, const QString &error) {
        if (!self || request != self->m_frameRequest)
            return;   // closed, turned meanwhile, or another target asked for
        self->frameSourceWithCamera(key, zoomFactor, camera, error);
    });
}

void vtkWindowCatalogue3D::frameSourceWithCamera(const CatalogueSelection::Key &key,
                                                 double zoomFactor, const QJsonObject &camera,
                                                 const QString &error)
{
    // The rows may have been replaced while a backend camera was on its way:
    // the target where it is now, if it is still loaded.
    const int idx = CatalogueSelection::indexOf(this->entries, this->schema, key);
    if (idx < 0 || idx >= static_cast<int>(this->entries.size())
        || static_cast<std::size_t>(idx) >= this->mappedPositions.size())
        return;
    const std::optional<visivo::framing::Camera> current =
            visivo::framing::cameraFromJson(camera);
    if (!current) {
        if (!error.isEmpty())
            this->showSelectionStatus(u"The view was not moved: %1"_s.arg(error));
        return;
    }
    const auto &p = this->mappedPositions[static_cast<std::size_t>(idx)];
    QString radiusField;
    const double radius = this->framingRadius(idx, &radiusField);
    const visivo::framing::Camera framed =
            visivo::framing::frameTarget(*current, { p[0], p[1], p[2] }, radius, zoomFactor);
    // A SubFind target says what it is framed by, after the selection line
    // the gesture's clicks wrote, also when the view was already there (a
    // second double-click): the line then still describes the view.
    const auto reportFraming = [this, idx, radius, &radiusField]() {
        if (!(radius > 0.0))
            return;
        const QString definition = this->m_componentMetadata.value(u"radius_definitions"_s)
                                           .toObject()
                                           .value(radiusField)
                                           .toString();
        const QString name = Catalogue3DParser::detail::entryDisplayName(
                this->entries[static_cast<std::size_t>(idx)], this->schema);
        const visivo::framing::FramingOutputs outputs{
            [this](const QString &text) { this->showSelectionStatus(text); },
            [this](const QString &text, int timeoutMs) {
                this->statusBar()->showMessage(text, timeoutMs);
            }
        };
        visivo::framing::reportFraming(outputs, name, radiusField, definition, radius);
    };
    RaytraceViewport *const rayView = this->shownRayView();
    const bool raytraced = rayView != nullptr;
    const bool remote = !raytraced && this->m_remoteView && this->m_remoteWidget
            && this->m_renderStack
            && this->m_renderStack->currentWidget() == this->m_remoteWidget;
    if (visivo::framing::sameView(*current, framed)) {
        qInfo() << "[catalogue3d] framing: the view is already on source" << idx;
        reportFraming();
        return;
    }
    qInfo() << "[catalogue3d] framing source" << idx << "in the"
            << (raytraced ? "ray-traced" : remote ? "Remote" : "local") << "view";
    const QJsonObject framedJson = visivo::framing::cameraToJson(framed);

    // This window's camera always follows, so the local view shows the same
    // target when it is shown again.
    vtkCamera *local = this->renderer ? this->renderer->GetActiveCamera() : nullptr;
    if (local) {
        local->SetPosition(framed.position.data());
        local->SetFocalPoint(framed.focal.data());
        local->SetViewUp(framed.viewUp.data());
        local->SetViewAngle(framed.viewAngle);
        local->SetParallelProjection(framed.parallel ? 1 : 0);
        if (framed.parallel)
            local->SetParallelScale(framed.parallelScale);
        local->OrthogonalizeViewUp();
        this->renderer->ResetCameraClippingRange();
        if (this->renderWindow)
            this->renderWindow->Render();
    }
    if (raytraced) {
        rayView->setCamera(framedJson);
        rayView->refresh();
        this->broadcastComparisonRaytraceCamera(framedJson);
    } else {
        if (remote) {
            QVariantMap command = framedJson.toVariantMap();
            command.insert(u"type"_s, u"set_camera"_s);
            this->m_remoteView->send(command);
        }
        this->onComparisonCameraFrame();
    }
    reportFraming();
}

void vtkWindowCatalogue3D::recentreLocalView(int idx)
{
    if (idx < 0 || static_cast<std::size_t>(idx) >= this->mappedPositions.size())
        return;
    vtkCamera *camera = this->renderer ? this->renderer->GetActiveCamera() : nullptr;
    if (!camera)
        return;
    // Same distance, same direction: only the focal point moves.
    const auto &target = this->mappedPositions[static_cast<std::size_t>(idx)];
    double focal[3], position[3];
    camera->GetFocalPoint(focal);
    camera->GetPosition(position);
    camera->SetFocalPoint(target[0], target[1], target[2]);
    camera->SetPosition(target[0] + position[0] - focal[0], target[1] + position[1] - focal[1],
                        target[2] + position[2] - focal[2]);
    this->renderer->ResetCameraClippingRange();
    if (this->renderWindow)
        this->renderWindow->Render();
}

void vtkWindowCatalogue3D::frameSourceAtViewPoint(QWidget *view, const QPoint &pos)
{
    if (!view || this->entries.empty())
        return;
    // The picture the camera drew: the backend's frame is fitted into the
    // Remote widget with bars on two sides, at its own aspect.
    QRect picture = view->rect();
    if (view == this->m_remoteWidget)
        picture = this->m_remoteWidget->frameRect();
    if (!picture.contains(pos) || picture.width() <= 0 || picture.height() <= 0)
        return;   // on a bar: no marker there
    const double w = picture.width();
    const double h = picture.height();
    // Qt counts y down from the top, the projection up from the bottom.
    const int x = pos.x() - picture.left();
    const int y = static_cast<int>(h) - 1 - (pos.y() - picture.top());
    // A projected map is drawn without perspective, as wide as the camera's
    // angle at its distance (ParticleGLView::paintGL).
    const bool projected = view->parentWidget() == this->m_rtView && this->m_rtPanel
            && this->m_rtPanel->projected();
    const quint64 request = ++this->m_frameRequest;
    this->viewCamera([self = QPointer<vtkWindowCatalogue3D>(this), request, w, h, x, y,
                      projected](const QJsonObject &json, const QString &error) {
        if (!self || request != self->m_frameRequest)
            return;
        const std::optional<visivo::framing::Camera> cam = visivo::framing::cameraFromJson(json);
        if (!cam) {
            if (!error.isEmpty())
                self->showSelectionStatus(u"Nothing picked: %1"_s.arg(error));
            return;
        }
        vtkNew<vtkCamera> camera;
        camera->SetPosition(cam->position.data());
        camera->SetFocalPoint(cam->focal.data());
        camera->SetViewUp(cam->viewUp.data());
        camera->SetViewAngle(cam->viewAngle);
        camera->SetParallelProjection(cam->parallel ? 1 : 0);
        camera->SetParallelScale(cam->parallelScale);
        if (projected && !cam->parallel) {
            const double dx = cam->position[0] - cam->focal[0];
            const double dy = cam->position[1] - cam->focal[1];
            const double dz = cam->position[2] - cam->focal[2];
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            camera->SetParallelProjection(1);
            camera->SetParallelScale(
                    dist * std::tan(vtkMath::RadiansFromDegrees(cam->viewAngle * 0.5)));
        }
        const int idx = self->pickNearestSource(camera, w, h, x, y);
        qInfo() << "[catalogue3d] double-click on the streamed view, picked source:" << idx;
        if (idx < 0) {
            self->setSelectedSource(-1);
            return;
        }
        if (idx != self->selectedIndex)
            self->setSelectedSource(idx);
        if (self->framingRadius(idx) > 0.0)
            self->frameSourceWithCamera(
                    CatalogueSelection::keyOf(self->entries, self->schema, idx), 3.0, json, error);
    });
}

bool vtkWindowCatalogue3D::eventFilter(QObject *watched, QEvent *event)
{
    if (this->m_renderStack && watched == this->m_renderStack
        && (event->type() == QEvent::Show || event->type() == QEvent::Hide))
        this->onRenderStackVisibility(event->type() == QEvent::Show);
    if (this->m_renderHost && watched == this->m_renderHost && event->type() == QEvent::Resize)
        this->queueRaytraceBarFit();
    // (The streamed picture's camera is read again once the resize has reached the backend:
    // RemoteRenderWidget::resizeSent, wired in RemotePointView.)
    // The local camera keeps a vertical view angle: a tall pane cuts the scene at the sides.
    // Reframe by the change of shape, from the size the event carries (the render window has
    // not adopted it yet); the widget's own handler renders right after.
    if (watched == ui->vtk && event->type() == QEvent::Resize && this->renderer.Get()) {
        const QSize size = static_cast<QResizeEvent *>(event)->size();
        if (CubeGeom::reframeForPaneShape(this->renderer.Get(), this->m_localAspect, size.width(),
                                          size.height()))
            this->m_comparisonCameraTracker.refit(this->comparisonCameraPose());   // not the user's move
    }
    // The Remote view has no VTK interactor for "r": the same key, as in the cube viewer
    // (issue #1075), does what Camera ▸ Reset camera does.
    if (event->type() == QEvent::KeyPress && this->m_remoteWidget
        && watched == this->m_remoteWidget) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (visivo::remote::isCameraResetKeyPress(key->text(), key->modifiers())) {
            ++this->m_frameRequest;   // a framing camera still on its way is older
            this->resetCamera();
            return true;
        }
    }
    // The Remote and ray-traced views draw the markers but have no picker of
    // their own: a double-click there selects (and frames a SubFind target)
    // as one in the local view does. Not consumed, so the views' own mouse
    // handling sees the gesture as before.
    // Turned or zoomed by hand after a framing request went out: the camera
    // that comes back for it is older than the view, so it is dropped.
    if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Wheel)
        && this->m_remoteWidget && watched == this->m_remoteWidget)
        ++this->m_frameRequest;
    if (event->type() == QEvent::MouseButtonDblClick) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        auto *widget = qobject_cast<QWidget *>(watched);
        const bool streamed = widget && this->m_renderStack
                && ((this->m_remoteWidget && widget == this->m_remoteWidget
                     && this->m_renderStack->currentWidget() == this->m_remoteWidget)
                    || (this->m_rtView && widget->parentWidget() == this->m_rtView
                        && this->m_renderStack->currentWidget() == this->m_rtView));
        if (streamed && mouse->button() == Qt::LeftButton)
            this->frameSourceAtViewPoint(widget, mouse->position().toPoint());
    }
    return QMainWindow::eventFilter(watched, event);
}
