#include "vtkWindowCatalogue3D.h"
#include "app/ProductRegistry.h"
#include "app/PaneDebug.h"
#include "ParticleSplatDefaults.h"
#include "ParticleSplatVtk.h"
#include "SnapshotTimelineSteps.h"
#include "app/PointTableDisplay.h"
#include "app/DatasetRelease.h"
#include "app/DatasetUsers.h"
#include "app/TaskQuitDrain.h"
#include "ui_vtkWindowCatalogue3D.h"

#include "LutScale.h"
#include "app/DiagnosticsManager.h"
#include "DiagnosticsWindow.h"
#include "Catalogue3DTableModel.h"
#include "Catalogue3DParser.h"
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
#include <vtkMaskPoints.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPiecewiseFunction.h>
#include <vtkPointGaussianMapper.h>
#include "RemotePointView.h"
#include "ColorMaps.h"
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkArrowSource.h>
#include <vtkSphereSource.h>
#include <vtkTextProperty.h>

// ── Qt ───────────────────────────────────────────────────────────────────────
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QEventLoop>
#include <QTimer>
#include <QCheckBox>
#include <QKeySequence>
#include <QMetaObject>
#include <QComboBox>
#include <QDoubleSpinBox>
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
#include <QSignalBlocker>
#include <QSlider>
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

using namespace Qt::StringLiterals;

// ── Scene ──
// Extracted verbatim from vtkWindowCatalogue3D.cpp.

namespace {
const std::array<std::array<double, 3>, 10> kPalette = { {
        { 0.58, 0.18, 0.92 }, // 0 – halo        – purple
        { 1.00, 0.50, 0.00 }, // 1 – relic        – orange
        { 0.00, 0.82, 0.90 }, // 2 – mini-halo    – cyan
        { 0.70, 0.90, 0.10 }, // 3 – double relic – lime
        { 0.90, 0.25, 0.25 }, // 4 – phoenix      – red
        { 0.20, 0.75, 0.35 }, // 5 – extended     – green
        { 0.95, 0.80, 0.00 }, // 6 – diffuse      – gold
        { 0.30, 0.55, 0.95 }, // 7 – candidate    – blue
        { 0.80, 0.45, 0.80 }, // 8 – unclear      – pink
        { 0.70, 0.70, 0.70 }, // 9 – other/fallback – gray
} };

const QMap<QString, int> kKnownMorphologies = {
        { QStringLiteral("halo"),         0 },
        { QStringLiteral("relic"),        1 },
        { QStringLiteral("mini-halo"),    2 },
        { QStringLiteral("minihalo"),     2 },
        { QStringLiteral("mini halo"),    2 },
        { QStringLiteral("double relic"), 3 },
        { QStringLiteral("doublerelic"),  3 },
        { QStringLiteral("phoenix"),      4 },
        { QStringLiteral("extended"),     5 },
        { QStringLiteral("diffuse"),      6 },
        { QStringLiteral("candidate"),    7 },
        { QStringLiteral("unclear"),      8 },
        { QStringLiteral("other"),        9 },
};
}  // namespace


std::array<double, 3> vtkWindowCatalogue3D::morphologyColor(const QString &morph,
                                                             int fallbackIndex)
{
    if (kKnownMorphologies.contains(morph))
        return kPalette[kKnownMorphologies[morph]];
    return kPalette[fallbackIndex % static_cast<int>(kPalette.size())];
}

void vtkWindowCatalogue3D::buildMorphologyLut()
{
    // Collect ordered unique morphologies preserving first-seen order.
    const QString morphField = Catalogue3DParser::detail::detectedMorphologyField(this->schema);
    for (const auto &e : entries) {
        const QString morph = Catalogue3DParser::detail::entryMorphology(e, this->schema, morphField);
        if (!morphologyIndexOf.contains(morph)) {
            morphologyIndexOf[morph] = morphologyNames.size();
            morphologyNames.append(morph);
        }
    }

    const int n = morphologyNames.size();
    morphologyLut->SetNumberOfTableValues(n);
    // Range: use [-0.5, n-0.5] so each integer index falls in its own bin.
    morphologyLut->SetTableRange(-0.5, n - 0.5);

    for (int i = 0; i < n; ++i) {
        const auto [r, g, b] = morphologyColor(morphologyNames.at(i), i);
        morphologyLut->SetTableValue(i, r, g, b, 1.0);
    }
    morphologyLut->Build();

    this->valueLut->SetNumberOfTableValues(256);
    this->valueLut->SetHueRange(0.67, 0.0);
    this->valueLut->SetSaturationRange(0.85, 0.95);
    this->valueLut->SetValueRange(0.9, 1.0);
    this->valueLut->Build();
}

namespace {
constexpr int kAsyncBuildThreshold = 250000;   // build chunked+pumped above this
constexpr int kBuildPumpChunk = 200000;         // pump the event loop every N points
}  // namespace

void vtkWindowCatalogue3D::closeEvent(QCloseEvent *event)
{
    if (this->m_sceneBuilding) {
        event->ignore();   // closing now would delete the window mid-buildScene()
        return;
    }
    for (int i = 0; i < 4; ++i) {
        const vtkWindowCatalogue3D *pane = this->m_paneWindows[i];
        if (pane && pane != this && pane->m_sceneBuilding) {
            event->ignore();   // a pane ignores its close mid-build: the host waits for it
            return;
        }
    }
    // A second close (a step closes every window it replaced, and a host closes its
    // panes) must not release the dataset again.
    if (this->m_closed) {
        QMainWindow::closeEvent(event);
        return;
    }
    this->m_closed = true;
    // A pane gives its view back and leaves the host's grid; a host closes its panes first.
    if (this->m_paneHost)
        this->m_paneHost->forgetPane(this);
    if (this->m_paneGrid) {
        this->m_closingPanes = true;
        for (int i = 0; i < 4; ++i)
            this->m_paneGrid->dock(i);
        for (int i = 0; i < 4; ++i) {
            vtkWindowCatalogue3D *pane = this->m_paneWindows[i];
            if (pane && pane != this)
                pane->close();   // forgetPane (above) hands its view back
        }
        this->m_paneWindows = {};
    }
    // Its rows in Session Data go with it.
    for (const QString &id : std::as_const(this->m_paneProductIds))
        ProductRegistry::instance().removeProduct(id);
    this->m_paneProductIds.clear();
    this->releaseDataset();
    // Out of the comparison now, not when deleted: the views left must not
    // count this one (the last one leaves the group).
    this->teardownComparisonLink();
    QMainWindow::closeEvent(event);
}

void vtkWindowCatalogue3D::releaseDataset()
{
    if (this->remoteDatasetId.isEmpty())
        return;
    // Comparison views waiting for the columns this window's query (or the
    // one it waits on) is bringing could wait for ever: they ask themselves.
    if (this->m_hydratingAttributes || this->m_awaitingHydration)
        this->shareHydratedRows(HydrationShare::LoadOwn);
    // The last window on the dataset closes it on the backend: its table (a
    // VBT's memory map) is not kept for a window that is gone. Fire and
    // forget, and never once the application quits (TaskQuitDrain.h).
    if (visivo::DatasetUsers::instance().release(this->backendUrl, this->remoteSessionId,
                                                 this->remoteDatasetId))
        visivo::closeDatasetInBackground(this->backendUrl, this->backendToken,
                                         this->remoteSessionId, this->remoteDatasetId);
    this->remoteDatasetId.clear();
}

void vtkWindowCatalogue3D::pumpSceneBuild(int processed)
{
    if (!this->m_sceneBuilding || (processed % kBuildPumpChunk) != 0)
        return;
    if (this->filterStatusLabel)
        this->filterStatusLabel->setText(QStringLiteral("Building scene… %1 / %2 points")
                                                 .arg(processed)
                                                 .arg(entries.size()));
    // ExcludeUserInputEvents: pump paint/status only — NO clicks, combos, mouse
    // picking or window-close are dispatched mid-build, so no slot can re-enter
    // buildScene, mutate the half-built arrays, or delete the window under us.
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

struct vtkWindowCatalogue3D::DonorGeometry
{
    vtkSmartPointer<vtkCellArray> verts;
    vtkSmartPointer<vtkFloatArray> velocity;
};

void vtkWindowCatalogue3D::buildScene(SnapshotTimelineSteps::Rebuild why)
{
    visivo::panedebug::Laps laps(this->m_debugName);
    // For very large catalogues, build with the glyph/points actors hidden and
    // pump the event loop in the O(N) loops, so the multi-second construction
    // stays responsive and a stray repaint never shows a half-built cloud.
    this->m_sceneBuilding = entries.size() > static_cast<std::size_t>(kAsyncBuildThreshold);
    if (this->m_sceneBuilding) {
        this->glyphActor->VisibilityOff();
        this->pointsActor->VisibilityOff();
        this->gaussianActor->VisibilityOff();
        QApplication::setOverrideCursor(Qt::WaitCursor);
    }

    buildMorphologyLut();
    laps.lap(u"scene: morphology palette"_s);

    // ── Populate point cloud ──────────────────────────────────────────────────
    // A pane of the same rows takes the positions, vertex cells and velocities of the view
    // it was made from: only its colour (and size) arrays are its own (#604).
    // Everything shared is taken in this one call, before the loops below pump the event
    // loop: a donor that finishes a filter meanwhile cannot leave this pane with the points
    // of one revision and the vertex cells or velocities of another.
    DonorGeometry donor;
    const bool adopted = this->adoptDonorGeometry(donor);
    if (!adopted) {
        // Fresh points, never the previous ones rewritten: another pane may hold those.
        this->sourcePoints = vtkSmartPointer<vtkPoints>::New();
        this->sourcePoints->SetNumberOfPoints(static_cast<vtkIdType>(entries.size()));
        this->m_pointsPrivate = true;
        this->m_positionKey.clear();
    }

    morphScalars->SetName("Morphology");
    morphScalars->SetNumberOfValues(static_cast<vtkIdType>(entries.size()));

    // Compute bounding box to derive a sensible default glyph radius.
    double xMin = std::numeric_limits<double>::max();
    double yMin = xMin, zMin = xMin;
    double xMax = std::numeric_limits<double>::lowest();
    double yMax = xMax, zMax = xMax;

    maxDistanceMpc = 1.0;
    // The columns are found once, not per row (each detection maps every header).
    const QString morphField = Catalogue3DParser::detail::detectedMorphologyField(this->schema);
    const Catalogue3DParser::detail::DistanceFields distanceFields(this->schema);
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        this->pumpSceneBuild(i);
        const auto &e = entries[i];
        morphScalars->SetValue(i, morphologyIndexOf.value(
                                          Catalogue3DParser::detail::entryMorphology(
                                                  e, this->schema, morphField), 0));

        xMin = std::min(xMin, e.sceneX); xMax = std::max(xMax, e.sceneX);
        yMin = std::min(yMin, e.sceneY); yMax = std::max(yMax, e.sceneY);
        zMin = std::min(zMin, e.sceneZ); zMax = std::max(zMax, e.sceneZ);
        maxDistanceMpc = std::max(maxDistanceMpc,
                                  Catalogue3DParser::detail::entryDistance(
                                          e, this->schema, distanceFields).mpc);
    }

    laps.lap(u"scene: row loop (bounds, morphology)"_s);
    const double diag = std::sqrt((xMax - xMin) * (xMax - xMin)
                                  + (yMax - yMin) * (yMax - yMin)
                                  + (zMax - zMin) * (zMax - zMin));
    // Default glyph radius ≈ 1.2 % of diagonal so fields remain readable.
    defaultGlyphRadius = std::max(0.5, diag * 0.012);
    sizeNormalizationValue = 1.0;

    // Vertices cell array so vtkGlyph3D recognises each point.
    vtkSmartPointer<vtkCellArray> verts;
    if (adopted && donor.verts) {
        verts = donor.verts;
    } else {
        verts = vtkSmartPointer<vtkCellArray>::New();
        for (vtkIdType i = 0; i < static_cast<vtkIdType>(entries.size()); ++i) {
            this->pumpSceneBuild(static_cast<int>(i));
            verts->InsertNextCell(1, &i);
        }
    }

    sourcesPolyData->SetPoints(sourcePoints);
    sourcesPolyData->SetVerts(verts);
    sourcesPolyData->GetPointData()->SetScalars(morphScalars);
    this->glyphScaleVectors->SetName("ScaleVector");
    this->glyphScaleVectors->SetNumberOfComponents(3);
    this->glyphScaleVectors->SetNumberOfTuples(static_cast<vtkIdType>(entries.size()));
    sourcesPolyData->GetPointData()->SetVectors(this->glyphScaleVectors);

    // Velocity vectors (vx/vy/vz) for the arrow glyph mode, when present. Stored
    // as a NAMED array (not the active vectors) so the glyph mapper can orient +
    // scale arrows by it in Velocity mode while ScaleVector stays the ellipsoid
    // size driver for the other modes.
    this->detectVelocityColumns();
    const bool hasVelocity = this->m_velocityColIdx[0] >= 0 && this->m_velocityColIdx[1] >= 0
            && this->m_velocityColIdx[2] >= 0;
    if (hasVelocity && adopted && donor.velocity
        && donor.velocity->GetNumberOfTuples() == static_cast<vtkIdType>(entries.size())) {
        this->velocityVectors = donor.velocity;
        sourcesPolyData->GetPointData()->AddArray(this->velocityVectors);
    } else if (hasVelocity) {
        // New array: the donor (or a pane) may still hold the previous one.
        this->velocityVectors = vtkSmartPointer<vtkFloatArray>::New();
        this->velocityVectors->SetName("VelocityVector");
        this->velocityVectors->SetNumberOfComponents(3);
        this->velocityVectors->SetNumberOfTuples(static_cast<vtkIdType>(entries.size()));
        for (vtkIdType i = 0; i < static_cast<vtkIdType>(entries.size()); ++i) {
            this->pumpSceneBuild(static_cast<int>(i));
            double vx = 0.0, vy = 0.0, vz = 0.0;
            this->rawFieldValue(entries[static_cast<std::size_t>(i)], this->m_velocityColIdx[0], vx);
            this->rawFieldValue(entries[static_cast<std::size_t>(i)], this->m_velocityColIdx[1], vy);
            this->rawFieldValue(entries[static_cast<std::size_t>(i)], this->m_velocityColIdx[2], vz);
            this->velocityVectors->SetTuple3(i, vx, vy, vz);
        }
        sourcesPolyData->GetPointData()->AddArray(this->velocityVectors);
    } else {
        sourcesPolyData->GetPointData()->RemoveArray("VelocityVector");
    }

    laps.lap(u"scene: rows to arrays (bounds, morphology, verts)"_s);
    // ── Glyph pipeline ────────────────────────────────────────────────────────
    sphereSource->SetRadius(0.5); // unit sphere; scaled by SetScaleFactor
    sphereSource->SetPhiResolution(10);
    sphereSource->SetThetaResolution(10);
    pointCubeSource->SetXLength(1.0);
    pointCubeSource->SetYLength(1.0);
    pointCubeSource->SetZLength(1.0);
    vtkNew<vtkPoints> crossPoints;
    vtkNew<vtkCellArray> crossCells;
    const std::array<std::array<double, 3>, 6> crossVertices{ { { -0.5, 0.0, 0.0 },
                                                                 { 0.5, 0.0, 0.0 },
                                                                 { 0.0, -0.5, 0.0 },
                                                                 { 0.0, 0.5, 0.0 },
                                                                 { 0.0, 0.0, -0.5 },
                                                                 { 0.0, 0.0, 0.5 } } };
    for (const auto &v : crossVertices) {
        crossPoints->InsertNextPoint(v[0], v[1], v[2]);
    }
    const std::array<std::array<vtkIdType, 2>, 3> crossLines{ { { 0, 1 }, { 2, 3 }, { 4, 5 } } };
    for (const auto &line : crossLines) {
        crossCells->InsertNextCell(2);
        crossCells->InsertCellPoint(line[0]);
        crossCells->InsertCellPoint(line[1]);
    }
    vtkNew<vtkPolyData> crossData;
    crossData->SetPoints(crossPoints);
    crossData->SetLines(crossCells);
    this->crossSource->RemoveAllInputs();
    this->crossSource->AddInputData(crossData);

    // GPU-instanced glyphs: the mapper consumes the point cloud directly and
    // replicates the sphere per point on the GPU — no CPU geometry explosion,
    // so large catalogues stay interactive. (Picking is independent — it is a
    // CPU nearest-source search over the entry list, see pickNearestSource.)
    const int nMorph = morphologyNames.size();
    glyphMapper->SetInputData(sourcesPolyData);
    glyphMapper->SetSourceConnection(sphereSource->GetOutputPort());
    glyphMapper->SetScaleArray("ScaleVector");
    glyphMapper->SetScaleModeToScaleByVectorComponents();  // per-axis → ellipsoid
    glyphMapper->OrientOff();
    glyphMapper->SetScaleFactor(1.0);
    glyphMapper->SetLookupTable(morphologyLut);
    glyphMapper->SetScalarRange(-0.5, nMorph - 0.5);
    glyphMapper->SetColorModeToMapScalars();
    glyphMapper->SetScalarModeToUsePointData();   // colour by the active point scalars
    glyphMapper->ScalarVisibilityOn();

    glyphActor->SetMapper(glyphMapper);
    renderer->AddActor(glyphActor);
    this->pointsMapper->SetInputData(sourcesPolyData);
    // The splats draw the same arrays and VTK shares their vertex buffer:
    // stored shifted and scaled by this mapper (it does from about a million
    // points), it drew every splat at one spot.
    this->pointsMapper->SetVBOShiftScaleMethod(vtkPolyDataMapper::DISABLE_SHIFT_SCALE);
    this->pointsMapper->SetLookupTable(this->morphologyLut);
    this->pointsMapper->SetScalarRange(-0.5, nMorph - 0.5);
    this->pointsMapper->ScalarVisibilityOn();
    this->pointsActor->SetMapper(this->pointsMapper);
    this->pointsActor->GetProperty()->SetPointSize(4.0);
    this->pointsActor->GetProperty()->SetColor(0.78, 0.82, 0.95);
    this->pointsActor->VisibilityOff();
    renderer->AddActor(this->pointsActor);
    // Emissive splats: every particle adds to the brightness of its pixels
    // whatever its depth, so dense regions glow and sparse filaments stay
    // visible; out to 3σ (opacity 1 % at the edge). As the former VBT viewer.
    this->gaussianMapper->SetEmissive(true);
    this->gaussianMapper->SetBoundScale(3.0f);
    this->gaussianMapper->SetOpacityArray(this->morphScalars->GetName());
    ParticleSplatVtk::setUnitOpacity(this->gaussianOpacity);
    this->gaussianMapper->SetScalarOpacityFunction(this->gaussianOpacity);
    this->gaussianMapper->SetLookupTable(this->morphologyLut);
    this->gaussianMapper->SetScalarRange(-0.5, nMorph - 0.5);
    this->gaussianActor->SetMapper(this->gaussianMapper);
    this->gaussianActor->VisibilityOff();
    renderer->AddActor(this->gaussianActor);

    // Route the mappers through the render-budget decimator (no-op under budget).
    this->applyRenderBudget();

    // ── Hover highlight (yellow wireframe) ────────────────────────────────────
    hoverSphere->SetRadius(defaultGlyphRadius * 1.35);
    hoverSphere->SetPhiResolution(12);
    hoverSphere->SetThetaResolution(12);

    hoverMapper->SetInputConnection(hoverSphere->GetOutputPort());
    hoverActor->SetMapper(hoverMapper);
    hoverActor->GetProperty()->SetRepresentationToWireframe();
    hoverActor->GetProperty()->SetColor(1.0, 0.95, 0.0); // yellow
    hoverActor->GetProperty()->SetLineWidth(1.8);
    hoverActor->VisibilityOff();
    renderer->AddActor(hoverActor);

    // ── Selection highlight (bright white wireframe) ───────────────────────────
    selectSphere->SetRadius(defaultGlyphRadius * 1.18);
    selectSphere->SetPhiResolution(12);
    selectSphere->SetThetaResolution(12);

    selectMapper->SetInputConnection(selectSphere->GetOutputPort());
    selectActor->SetMapper(selectMapper);
    selectActor->GetProperty()->SetRepresentationToWireframe();
    selectActor->GetProperty()->SetColor(1.0, 1.0, 1.0); // white
    selectActor->GetProperty()->SetLineWidth(2.2);
    selectActor->VisibilityOff();
    renderer->AddActor(selectActor);

    // ── SAMP selection marks (orange wireframe, table.select.rowList) ─────────
    // The entries may be new (a filter, another page): the original-row map is
    // rebuilt, and the last selection a SAMP tool sent is marked again on them.
    this->m_sampRowMapDirty = true;
    this->m_sampSubsetSphere->SetRadius(1.0);
    this->m_sampSubsetSphere->SetPhiResolution(10);
    this->m_sampSubsetSphere->SetThetaResolution(10);
    this->m_sampSubsetMapper->SetSourceConnection(this->m_sampSubsetSphere->GetOutputPort());
    this->m_sampSubsetMapper->SetInputData(this->m_sampSubsetData);
    this->m_sampSubsetMapper->SetScaleArray("SampMarkRadius");
    this->m_sampSubsetMapper->SetScaleModeToScaleByMagnitude();
    this->m_sampSubsetMapper->ScalarVisibilityOff();
    this->m_sampSubsetActor->SetMapper(this->m_sampSubsetMapper);
    this->m_sampSubsetActor->GetProperty()->SetRepresentationToWireframe();
    this->m_sampSubsetActor->GetProperty()->SetColor(1.0, 0.55, 0.0);   // orange
    this->m_sampSubsetActor->GetProperty()->SetLineWidth(1.6);
    this->m_sampSubsetActor->SetPickable(false);
    renderer->AddActor(this->m_sampSubsetActor);
    this->updateSampSubset(false);

    // ── Bounding-box coordinate axes ──────────────────────────────────────────
    const double bounds[6] = { xMin, xMax, yMin, yMax, zMin, zMax };
    cubeAxesActor->SetBounds(bounds);
    cubeAxesActor->SetCamera(renderer->GetActiveCamera());
    this->updateAxisTitles(validatedAxisKey(this->mapXKey, QStringLiteral("computed:x")),
                           validatedAxisKey(this->mapYKey, QStringLiteral("computed:y")),
                           validatedAxisKey(this->mapZKey, QStringLiteral("computed:z")));
    cubeAxesActor->SetXUnits("");
    cubeAxesActor->SetYUnits("");
    cubeAxesActor->SetZUnits("");
    // Axis colours: red / green / blue
    for (int axis = 0; axis < 3; ++axis) {
        cubeAxesActor->GetTitleTextProperty(axis)->SetColor(
                axis == 0 ? 1.0 : 0.5, axis == 1 ? 1.0 : 0.5, axis == 2 ? 1.0 : 0.5);
        cubeAxesActor->GetLabelTextProperty(axis)->SetColor(0.8, 0.8, 0.8);
    }
    cubeAxesActor->SetFlyModeToOuterEdges();
    cubeAxesActor->DrawXGridlinesOff();
    cubeAxesActor->DrawYGridlinesOff();
    cubeAxesActor->DrawZGridlinesOff();
    renderer->AddActor(cubeAxesActor);
    cubeAxesActor->SetVisibility(this->chkShowBoundingBox && this->chkShowBoundingBox->isChecked() ? 1 : 0);

    this->buildShells();
    laps.lap(u"scene: arrays, glyph pipeline, axes"_s);
    // Other rows from a filter or Load more keep the splats of the table
    // with no filter, as the same rows with more columns do.
    this->updatePointPositions(why == SnapshotTimelineSteps::Rebuild::Placement);
    laps.lap(u"scene: point positions"_s);
    this->updateColorMapping();
    laps.lap(u"scene: colour mapping"_s);
    this->updateGlyphPipeline();   // re-shows the glyph/points actor + renders
    laps.lap(u"scene: glyph pipeline + render"_s);

    // Framed once; then kept while the same rows gain their other columns and
    // in a linked comparison, where one view's reframe moved every view and
    // undid the camera a timeline step had given back (issue #446).
    if (SnapshotTimelineSteps::rebuildKeepsCamera(this->m_sceneFramed, why,
                                                  this->linkedWithPeers())) {
        renderer->ResetCameraClippingRange();
        renderWindow->Render();
    } else {
        // The view's own reframe, not a user's move: never sent to peers.
        const QScopedValueRollback<bool> applying(this->m_applyingComparisonUpdate, true);
        renderer->ResetCamera();
        this->m_comparisonCameraTracker.refit(this->comparisonCameraPose());
        renderWindow->Render();
    }
    this->m_sceneFramed = true;
    laps.lap(u"scene: camera + render"_s);

    if (this->m_sceneBuilding) {
        this->m_sceneBuilding = false;
        QApplication::restoreOverrideCursor();
        if (this->filterStatusLabel)
            this->filterStatusLabel->setText(this->renderBudgetStatusText());
        // Apply a cosmology result that arrived (and was deferred) during the
        // build — now exactly once, with m_sceneBuilding cleared.
        if (this->m_cosmologyFinishDeferred) {
            this->m_cosmologyFinishDeferred = false;
            QTimer::singleShot(0, this, &vtkWindowCatalogue3D::onCosmologyFinished);
        }
    }
}

void vtkWindowCatalogue3D::buildLabels()
{
    // Per-point billboard text actors do NOT scale: creating tens of thousands
    // of them (and adding each to the renderer) hangs the GUI thread for minutes,
    // and that many on-screen labels are visually useless anyway. Skip building
    // them above a cap — labels stay available for normal-sized catalogues, and
    // hover/selection still show the source name on demand.
    constexpr std::size_t kMaxLabelEntries = 2000;
    this->m_labelsSkippedDueToScale = (entries.size() > kMaxLabelEntries);
    if (this->m_labelsSkippedDueToScale) {
        qInfo() << "[catalogue3d] per-point labels skipped for" << entries.size()
                << "sources (cap" << kMaxLabelEntries << "), not built at this scale";
        return;
    }
    for (const auto &e : entries) {
        auto actor = vtkSmartPointer<vtkBillboardTextActor3D>::New();
        actor->SetInput(Catalogue3DParser::detail::entryDisplayName(e, this->schema).toUtf8().constData());
        actor->SetPosition(e.sceneX, e.sceneY, e.sceneZ);
        actor->GetTextProperty()->SetFontSize(11);
        actor->GetTextProperty()->SetColor(1.0, 1.0, 1.0);
        actor->GetTextProperty()->ShadowOn();
        actor->GetTextProperty()->SetShadowOffset(1, -1);
        actor->SetVisibility(0); // hidden until user enables
        labelActors.push_back(actor);
        renderer->AddActor(actor);
    }
}

void vtkWindowCatalogue3D::buildShells()
{
    for (const auto &actor : this->shellActors) {
        this->renderer->RemoveActor(actor);
    }
    this->shellActors.clear();
    if (entries.empty()) {
        return;
    }

    const std::array<double, 3> shellFractions{ { 0.33, 0.66, 1.0 } };
    for (double fraction : shellFractions) {
        vtkNew<vtkSphereSource> shellSource;
        shellSource->SetRadius(std::max(1.0, this->maxDistanceMpc * fraction));
        shellSource->SetPhiResolution(48);
        shellSource->SetThetaResolution(48);
        vtkNew<vtkPolyDataMapper> shellMapper;
        shellMapper->SetInputConnection(shellSource->GetOutputPort());
        auto shellActor = vtkSmartPointer<vtkActor>::New();
        shellActor->SetMapper(shellMapper);
        shellActor->GetProperty()->SetRepresentationToWireframe();
        shellActor->GetProperty()->SetColor(0.42, 0.5, 0.66);
        shellActor->GetProperty()->SetOpacity(0.2);
        shellActor->VisibilityOff();
        this->renderer->AddActor(shellActor);
        this->shellActors.push_back(shellActor);
    }
}

QStringList vtkWindowCatalogue3D::numericRawFieldNames() const
{
    QStringList items;
    for (const int index : this->numericRawFieldIndices) {
        if (index >= 0 && index < this->rawHeaders.size()) {
            items.append(this->rawHeaders.at(index));
        }
    }
    return items;
}

bool vtkWindowCatalogue3D::rawFieldValue(const Catalogue3DEntry &entry, int fieldIndex,
                                         double &value) const
{
    if (fieldIndex < 0 || fieldIndex >= entry.fields.size()) {
        return false;
    }
    // -9999 is "no value" in a value column, a coordinate in a position one.
    const bool sentinel = fieldIndex >= this->schema.headers.size()
            || !Catalogue3DParser::detail::isPositionField(this->schema,
                                                           this->schema.headers.at(fieldIndex));
    return Catalogue3DParser::detail::maybeNumeric(entry.fields.at(fieldIndex), value, sentinel);
}

double vtkWindowCatalogue3D::mappedAxisValue(const Catalogue3DEntry &entry, const QString &mappingKey) const
{
    if (mappingKey == QStringLiteral("computed:x")) {
        return entry.sceneX;
    }
    if (mappingKey == QStringLiteral("computed:y")) {
        return entry.sceneY;
    }
    if (mappingKey == QStringLiteral("computed:z")) {
        return entry.sceneZ;
    }
    if (mappingKey.startsWith(QStringLiteral("raw:"))) {
        bool okIndex = false;
        const int index = mappingKey.mid(4).toInt(&okIndex);
        double value = 0.0;
        if (okIndex && this->rawFieldValue(entry, index, value)) {
            return value;
        }
    }
    return 0.0;
}

double vtkWindowCatalogue3D::mappedSizeValue(const Catalogue3DEntry &entry, bool &ok) const
{
    ok = true;
    if (this->mapSizeKey == QStringLiteral("builtin:fixed")) {
        return 1.0;
    }
    if (this->mapSizeKey == QStringLiteral("builtin:major")) {
        const double value = Catalogue3DParser::detail::entryMajorAxisArcmin(entry, this->schema);
        if (value > 0.0) {
            return value;
        }
        ok = false;
        return 1.0;
    }
    if (this->mapSizeKey == QStringLiteral("builtin:lls")) {
        const double value = Catalogue3DParser::detail::entryLlsMajorKpc(entry, this->schema);
        if (value > 0.0) {
            return value;
        }
        ok = false;
        return 1.0;
    }
    if (this->mapSizeKey == QStringLiteral("builtin:flux")) {
        const double value = Catalogue3DParser::detail::entryFluxMJy(entry, this->schema);
        if (value > 0.0) {
            return value;
        }
        ok = false;
        return 1.0;
    }
    if (this->mapSizeKey.startsWith(QStringLiteral("raw:"))) {
        bool okIndex = false;
        const int index = this->mapSizeKey.mid(4).toInt(&okIndex);
        double value = 0.0;
        if (okIndex && this->rawFieldValue(entry, index, value) && value > 0.0) {
            return value;
        }
        ok = false;
        return 1.0;
    }
    ok = false;
    return 1.0;
}

double vtkWindowCatalogue3D::mappedColorValue(const Catalogue3DEntry &entry, bool &ok) const
{
    ok = true;
    if (this->mapColorKey.startsWith(QStringLiteral("raw:"))) {
        bool okIndex = false;
        const int index = this->mapColorKey.mid(4).toInt(&okIndex);
        double value = 0.0;
        if (okIndex && this->rawFieldValue(entry, index, value)) {
            return value;
        }
        ok = false;
        return 0.0;
    }
    if (this->mapColorKey == QStringLiteral("builtin:speed")) {
        double vx = 0.0, vy = 0.0, vz = 0.0;
        if (this->m_velocityColIdx[0] >= 0 && this->m_velocityColIdx[1] >= 0
            && this->m_velocityColIdx[2] >= 0
            && this->rawFieldValue(entry, this->m_velocityColIdx[0], vx)
            && this->rawFieldValue(entry, this->m_velocityColIdx[1], vy)
            && this->rawFieldValue(entry, this->m_velocityColIdx[2], vz)) {
            return std::sqrt(vx * vx + vy * vy + vz * vz);
        }
        ok = false;
        return 0.0;
    }
    ok = false;
    return 0.0;
}

QString vtkWindowCatalogue3D::fallbackDetailsText(const Catalogue3DEntry &entry) const
{
    QString text;
    for (int i = 0; i < this->rawHeaders.size() && i < entry.fields.size(); ++i) {
        const QString value = entry.fields.at(i).toString().trimmed();
        if (value.isEmpty()) {
            continue;
        }
        text += QStringLiteral("%1: %2\n").arg(this->rawHeaders.at(i), value);
    }
    return text.trimmed();
}

QStringList vtkWindowCatalogue3D::axisTitles(const QString &xKey, const QString &yKey,
                                             const QString &zKey) const
{
    // The numbers on an axis are the column's as stored (this window has no
    // physical-units switch), so the title names the unit the table states for
    // it. A RAMSES output's positions are box units, not the Mpc this window
    // labelled every axis with (#563).
    const QJsonObject units = this->m_componentMetadata.value(u"units"_s).toObject();
    const QStringList positions{ this->schema.xFieldName, this->schema.yFieldName,
                                 this->schema.zFieldName };
    const QStringList keys{ xKey, yKey, zKey };
    QStringList titles;
    for (int axis = 0; axis < 3; ++axis) {
        const QString &key = keys.at(axis);
        QString column;
        const bool computed = !key.startsWith(u"raw:"_s);
        if (!computed)
            column = this->rawHeaders.value(key.mid(4).toInt());
        else if (this->m_pointTable)
            column = positions.at(axis);
        // A computed position of a table that states no unit is in Mpc, as
        // ever (a sky catalogue's distance, a VBT); a mapped column without one
        // has no unit to name.
        titles << visivo::pointtable::axisTitle(
                QString(QChar(u'X' + axis)),
                column.isEmpty() ? QString() : units.value(column).toString(),
                computed ? u"Mpc"_s : QString());
    }
    return titles;
}

void vtkWindowCatalogue3D::updateAxisTitles(const QString &xKey, const QString &yKey,
                                            const QString &zKey)
{
    const QStringList titles = this->axisTitles(xKey, yKey, zKey);
    for (int axis = 0; axis < 3; ++axis)
        this->m_cubeAxisTitle[std::size_t(axis)] = titles.at(axis).toStdString();
    this->applyCubeAxesFaces();
}

QString vtkWindowCatalogue3D::validatedAxisKey(const QString &requestedKey,
                                               const QString &fallbackKey) const
{
    if (!requestedKey.startsWith(QStringLiteral("raw:"))) {
        return requestedKey;
    }
    int validCount = 0;
    double minValue = std::numeric_limits<double>::max();
    double maxValue = std::numeric_limits<double>::lowest();
    for (const auto &entry : this->entries) {
        const double value = this->mappedAxisValue(entry, requestedKey);
        if (!std::isfinite(value)) {
            continue;
        }
        ++validCount;
        minValue = std::min(minValue, value);
        maxValue = std::max(maxValue, value);
    }
    if (validCount < 3 || !(minValue < maxValue)) {
        qWarning() << "[catalogue3d] invalid axis mapping" << requestedKey
                   << "-> fallback to" << fallbackKey;
        return fallbackKey;
    }
    return requestedKey;
}

QString vtkWindowCatalogue3D::currentPositionKey() const
{
    return this->mapXKey + u'|' + this->mapYKey + u'|' + this->mapZKey;
}

bool vtkWindowCatalogue3D::adoptDonorGeometry(DonorGeometry &out)
{
    vtkWindowCatalogue3D *donor = this->m_geometryDonor;
    if (!donor || donor == this || this->entries.empty() || donor->m_sceneBuilding
        || !donor->entries.sharesWith(this->entries)
        || donor->m_positionKey != this->currentPositionKey()
        || donor->sourcePoints->GetNumberOfPoints() != static_cast<vtkIdType>(this->entries.size())
        || donor->mappedPositions.size() != this->entries.size())
        return false;
    // Smart pointers, all taken together: the donor may rebuild later, this pane keeps
    // the revision it took.
    out.verts = donor->sourcesPolyData->GetVerts();
    out.velocity = donor->velocityVectors;
    this->sourcePoints = donor->sourcePoints;
    this->mappedPositions = donor->mappedPositions;
    this->m_positionKey = donor->m_positionKey;
    // Both views hold the points now: neither may fill them in place again.
    this->m_pointsPrivate = false;
    donor->m_pointsPrivate = false;
    return true;
}

void vtkWindowCatalogue3D::updatePointPositions(bool newSplatBasis)
{
    if (this->entries.empty()) {
        return;
    }

    const QString resolvedXKey = validatedAxisKey(this->mapXKey, QStringLiteral("computed:x"));
    const QString resolvedYKey = validatedAxisKey(this->mapYKey, QStringLiteral("computed:y"));
    const QString resolvedZKey = validatedAxisKey(this->mapZKey, QStringLiteral("computed:z"));

    double xMin = std::numeric_limits<double>::max();
    double yMin = xMin;
    double zMin = xMin;
    double xMax = std::numeric_limits<double>::lowest();
    double yMax = xMax;
    double zMax = xMax;

    // The points of a pane that adopted them (same rows, same axes) are already right:
    // only the extent is read. Otherwise they are computed into points nobody else holds.
    const QString positionKey = this->currentPositionKey();
    const bool adoptedPoints = !this->m_pointsPrivate && this->m_positionKey == positionKey
            && this->sourcePoints->GetNumberOfPoints()
                       == static_cast<vtkIdType>(this->entries.size())
            && this->mappedPositions.size() == this->entries.size();
    if (adoptedPoints) {
        double b[6];
        this->sourcePoints->GetBounds(b);
        xMin = b[0]; xMax = b[1]; yMin = b[2]; yMax = b[3]; zMin = b[4]; zMax = b[5];
        for (std::size_t i = 0; i < this->labelActors.size() && i < this->mappedPositions.size();
             ++i) {
            const auto &p = this->mappedPositions[i];
            this->labelActors[i]->SetPosition(p[0], p[1], p[2]);
        }
    } else {
        this->m_positionKey.clear();
        if (!this->m_pointsPrivate) {
            this->sourcePoints = vtkSmartPointer<vtkPoints>::New();
            this->sourcePoints->SetNumberOfPoints(static_cast<vtkIdType>(this->entries.size()));
            this->sourcesPolyData->SetPoints(this->sourcePoints);
            this->m_pointsPrivate = true;
        }
        this->mappedPositions.reset();   // not copied: every position is written below
        auto &mapped = this->mappedPositions.mut();
        mapped.resize(this->entries.size());
        for (vtkIdType i = 0; i < static_cast<vtkIdType>(this->entries.size()); ++i) {
            this->pumpSceneBuild(static_cast<int>(i));
            const auto &entry = this->entries[static_cast<std::size_t>(i)];
            const double x = this->mappedAxisValue(entry, resolvedXKey);
            const double y = this->mappedAxisValue(entry, resolvedYKey);
            const double z = this->mappedAxisValue(entry, resolvedZKey);
            mapped[static_cast<std::size_t>(i)] = { x, y, z };
            this->sourcePoints->SetPoint(i, x, y, z);
            xMin = std::min(xMin, x); xMax = std::max(xMax, x);
            yMin = std::min(yMin, y); yMax = std::max(yMax, y);
            zMin = std::min(zMin, z); zMax = std::max(zMax, z);
            if (i < static_cast<vtkIdType>(this->labelActors.size())) {
                this->labelActors[static_cast<std::size_t>(i)]->SetPosition(x, y, z);
            }
        }
        this->sourcePoints->Modified();
        this->m_positionKey = positionKey;
    }
    this->sourcesPolyData->Modified();
    const double bounds[6] = { xMin, xMax, yMin, yMax, zMin, zMax };
    this->cubeAxesActor->SetBounds(bounds);
    this->updateAxisTitles(resolvedXKey, resolvedYKey, resolvedZKey);
    this->renderer->ResetCameraClippingRange();
    this->updateHighlightSphere(this->hoverSphere.Get(), this->hoverActor.Get(), this->hoveredIndex, 1.35);
    this->updateHighlightSphere(this->selectSphere.Get(), this->selectActor.Get(), this->selectedIndex, 1.18);
    this->updateSampSubset(false);
    qInfo() << "[catalogue3d] axis mapping updated"
            << "X=" << this->mapXKey << "resolved=" << resolvedXKey
            << "Y=" << this->mapYKey << "resolved=" << resolvedYKey
            << "Z=" << this->mapZKey << "resolved=" << resolvedZKey;
    if (newSplatBasis)
        this->m_splatCount = 0;
    this->captureSplatBasis();
    if (this->geometryMode == GeometryMode::Gaussian)
        this->updateGaussianSplats();   // sized to the new extent
    this->pushRemoteState();
}

void vtkWindowCatalogue3D::updateColorMapping()
{
    if (this->entries.empty()) {
        return;
    }

    // Gamma only applies to the continuous Power stretch; keep the spinbox state
    // correct regardless of which branch (incl. the morphology early-return) runs.
    const LutScale::Mode colorScale = this->comboColorScale
            ? static_cast<LutScale::Mode>(std::clamp(this->comboColorScale->currentIndex(), 0, 4))
            : LutScale::Mode::Linear;
    const double colorGamma = this->spinColorGamma ? this->spinColorGamma->value() : 2.0;
    if (this->spinColorGamma) {
        this->spinColorGamma->setEnabled(colorScale == LutScale::Mode::Power);
    }

    if (this->mapColorKey == QStringLiteral("builtin:morphology")) {
        const QString morphField = Catalogue3DParser::detail::detectedMorphologyField(this->schema);
        for (vtkIdType i = 0; i < static_cast<vtkIdType>(this->entries.size()); ++i) {
            this->pumpSceneBuild(static_cast<int>(i));
            const auto &entry = this->entries[static_cast<std::size_t>(i)];
            this->morphScalars->SetValue(
                    i, this->morphologyIndexOf.value(
                               Catalogue3DParser::detail::entryMorphology(
                                       entry, this->schema, morphField), 0));
        }
        this->morphScalars->Modified();
        this->sourcesPolyData->GetPointData()->SetScalars(this->morphScalars);
        this->glyphMapper->SetLookupTable(this->morphologyLut);
        this->glyphMapper->SetScalarRange(-0.5, this->morphologyNames.size() - 0.5);
        this->pointsMapper->SetLookupTable(this->morphologyLut);
        this->pointsMapper->SetScalarRange(-0.5, this->morphologyNames.size() - 0.5);
        this->gaussianMapper->SetLookupTable(this->morphologyLut);
        this->gaussianMapper->SetScalarRange(-0.5, this->morphologyNames.size() - 0.5);
        // A table of points has no morphology: one colour for all.
        if (this->m_noMorphology) {
            this->glyphMapper->SetScalarVisibility(0);
            this->pointsMapper->SetScalarVisibility(0);
            this->gaussianMapper->SetScalarVisibility(0);
            this->m_splatSolidOverride = false;
            this->keepSplatWeights();
        }
        this->refreshColorbar();
        this->pushRemoteState();
        qInfo() << "[catalogue3d] color mapping: morphology";
        return;
    }

    double minValue = std::numeric_limits<double>::max();
    double maxValue = std::numeric_limits<double>::lowest();
    bool anyValid = false;
    for (vtkIdType i = 0; i < static_cast<vtkIdType>(this->entries.size()); ++i) {
        this->pumpSceneBuild(static_cast<int>(i));
        bool ok = false;
        const double value = this->mappedColorValue(this->entries[static_cast<std::size_t>(i)], ok);
        if (!ok || !std::isfinite(value)) {
            this->morphScalars->SetValue(i, 0.0);
            continue;
        }
        this->morphScalars->SetValue(i, value);
        minValue = std::min(minValue, value);
        maxValue = std::max(maxValue, value);
        anyValid = true;
    }

    // A column constant over the rows loaded (a sorted table's first page)
    // keeps its colour, over a range around its value; only a column with no
    // value falls back. The range is made up: the colour bar is told the value
    // is constant and shows that one (#563).
    std::optional<double> constantValue;
    if (anyValid) {
        const visivo::pointtable::ColourSpan span =
                visivo::pointtable::colourSpan(minValue, maxValue);
        minValue = span.lo;
        maxValue = span.hi;
        constantValue = span.constant;
    }
    if (!anyValid || !(minValue < maxValue)) {
        qWarning() << "[catalogue3d] invalid color mapping" << this->mapColorKey
                   << "-> fallback to morphology";
        this->mapColorKey = QStringLiteral("builtin:morphology");
        if (this->comboMapColor) {
            QSignalBlocker blocker(this->comboMapColor);
            this->comboMapColor->setCurrentIndex(0);
        }
        this->updateColorMapping();
        return;
    }

    this->morphScalars->Modified();
    this->sourcesPolyData->GetPointData()->SetScalars(this->morphScalars);
    // Apply the chosen colour-scale stretch to the HSV value ramp. applyGenerated
    // uses ForceBuild(), so it stays idempotent across repeated mapping updates.
    // Min..Max set in the LUT editor, else the column's range: over the whole
    // table when it is drawn on the backend, else over the rows loaded.
    // The bar shows the single value only while its range is a made-up one:
    // the backend's range is held with the same rule, so it says so itself.
    if (this->m_colorUserRange[1] > this->m_colorUserRange[0]) {
        minValue = this->m_colorUserRange[0];
        maxValue = this->m_colorUserRange[1];
        constantValue.reset();
    } else if (this->m_remoteView && this->m_colorRemoteRange[1] > this->m_colorRemoteRange[0]) {
        minValue = this->m_colorRemoteRange[0];
        maxValue = this->m_colorRemoteRange[1];
        constantValue = this->m_colorRemoteConstant;
    }
    this->m_colourConstant = constantValue;
    // A table of points coloured by a quantity spanning three decades or more,
    // all positive (a density, a mass), opens in Log, as a cube does.
    if (this->m_cartesian && !this->m_defaultScaleChosen && this->comboColorScale) {
        this->m_defaultScaleChosen = true;
        // (float32 columns: 0.1 is 0.10000000149, so 0.1..100 is 999.99998)
        if (minValue > 0.0 && maxValue / minValue >= 1e3 * (1.0 - 1e-6)
            && this->comboColorScale->currentIndex() == static_cast<int>(LutScale::Mode::Linear)) {
            const QSignalBlocker block(this->comboColorScale);
            this->comboColorScale->setCurrentIndex(static_cast<int>(LutScale::Mode::Log));
        }
    }
    const LutScale::Mode chosenScale = this->comboColorScale
            ? static_cast<LutScale::Mode>(std::clamp(this->comboColorScale->currentIndex(), 0, 4))
            : colorScale;
    if (this->m_noMorphology) {
        this->glyphMapper->SetScalarVisibility(1);
        this->pointsMapper->SetScalarVisibility(1);
        this->gaussianMapper->SetScalarVisibility(1);
    }
    // The generated ramp, or the named map chosen.
    const QString colormap =
            this->comboColormap ? this->comboColormap->currentData().toString() : QString();
    LutScale::build(this->valueLut,
                    colormap.isEmpty() ? std::string("Rainbow") : colormap.toStdString(),
                    chosenScale, minValue, maxValue, colorGamma);
    // Drive the mappers from the LUT's (possibly Log-floored) range — otherwise a
    // raw minValue<=0 would override the positive floor at render time.
    double mapperRange[2];
    this->valueLut->GetTableRange(mapperRange);
    this->glyphMapper->SetLookupTable(this->valueLut);
    this->glyphMapper->SetScalarRange(mapperRange[0], mapperRange[1]);
    this->pointsMapper->SetLookupTable(this->valueLut);
    this->pointsMapper->SetScalarRange(mapperRange[0], mapperRange[1]);
    this->gaussianMapper->SetLookupTable(this->valueLut);
    this->gaussianMapper->SetScalarRange(mapperRange[0], mapperRange[1]);
    this->refreshColorbar();
    this->pushRemoteState();
    qInfo() << "[catalogue3d] color mapping:" << this->mapColorKey
            << "range:" << mapperRange[0] << mapperRange[1];
}

QString vtkWindowCatalogue3D::renderBudgetStatusText() const
{
    if (!this->m_renderDecimated)
        return {};
    return QStringLiteral(
                   "Render budget: drawing ≤%L1 of %L2 points (LOD), picking and stats use all")
            .arg(this->m_renderBudget)
            .arg(static_cast<qulonglong>(this->entries.size()));
}

void vtkWindowCatalogue3D::applyRenderBudget()
{
    // Above the budget, render a deterministic density-preserving stride
    // subsample so glyph modes (real sphere/arrow geometry) stay smooth to
    // rotate at millions of points. The full entry list is untouched — picking,
    // region stats and
    // ResetCamera framing all use the complete data, only the GPU-fed polydata
    // is thinned. Under budget (or budget == 0) the mappers read the cloud
    // directly with no extra pipeline pass.
    const vtkIdType n = static_cast<vtkIdType>(this->entries.size());
    this->m_renderStride = ParticleSplatDefaults::renderStride(n, this->m_renderBudget);
    const bool decimate = this->m_renderStride > 1;
    this->m_renderDecimated = decimate;

    if (decimate) {
        // Deterministic stride (keep every k-th point), NOT vtkMaskPoints'
        // RandomMode: every random distribution — RANDOM_SAMPLING,
        // RANDOMIZED_ID_STRIDES, SPATIALLY_STRATIFIED — reseeds on each Update(),
        // so it re-picks a *different* subset every time colour/size/position
        // edits bump the input MTime, making the cloud shimmer (verified against
        // VTK 9.6.2). OnRatio is stable and, for ID-ordered catalogues, samples
        // all spatial regions proportionally so density still reads correctly.
        this->renderDecimator->SetInputData(this->sourcesPolyData);
        this->renderDecimator->RandomModeOff();
        this->renderDecimator->SetOnRatio(static_cast<int>(this->m_renderStride));
        this->renderDecimator->GenerateVerticesOn();   // Point mode needs vert cells
        this->renderDecimator->SingleVertexPerCellOn();
        this->glyphMapper->SetInputConnection(this->renderDecimator->GetOutputPort());
        this->pointsMapper->SetInputConnection(this->renderDecimator->GetOutputPort());
        this->gaussianMapper->SetInputConnection(this->renderDecimator->GetOutputPort());
    } else {
        this->glyphMapper->SetInputData(this->sourcesPolyData);
        this->pointsMapper->SetInputData(this->sourcesPolyData);
        this->gaussianMapper->SetInputData(this->sourcesPolyData);
    }
}

void vtkWindowCatalogue3D::updateSplatPass()
{
    if (this->geometryMode == GeometryMode::Gaussian) {
        if (!this->m_splatPass)
            this->m_splatPass = ParticleSplatVtk::floatTargetPass();
        this->renderer->SetPass(this->m_splatPass);
    } else if (this->m_splatPass && this->renderer->GetPass() == this->m_splatPass) {
        // Its float framebuffer stays on the GPU unless released here, with
        // the window's context current.
        this->renderWindow->MakeCurrent();
        this->m_splatPass->ReleaseGraphicsResources(this->renderWindow);
        this->renderer->SetPass(nullptr);
    }
}

void vtkWindowCatalogue3D::updateGlyphPipeline()
{
    visivo::panedebug::Laps laps(this->m_debugName);
    this->updateSplatPass();
    laps.lap(u"glyphs: splat pass"_s);
    if (entries.empty()) {
        return;
    }

    this->pointsActor->VisibilityOff();
    this->gaussianActor->VisibilityOff();
    this->glyphActor->VisibilityOn();

    // Restore the per-axis (ellipsoid) scaling config for the shape modes; the
    // Velocity mode overrides it below.
    const auto restoreShapeScaling = [this]() {
        this->glyphMapper->SetScaleArray("ScaleVector");
        this->glyphMapper->SetScaleModeToScaleByVectorComponents();
        this->glyphMapper->OrientOff();
        this->glyphMapper->SetScaleFactor(1.0);
    };

    switch (this->geometryMode) {
    case GeometryMode::Ellipsoid:
    case GeometryMode::Sphere:
        this->glyphMapper->SetSourceConnection(this->sphereSource->GetOutputPort());
        restoreShapeScaling();
        break;
    case GeometryMode::Cross:
        this->glyphMapper->SetSourceConnection(this->crossSource->GetOutputPort());
        restoreShapeScaling();
        break;
    case GeometryMode::Velocity: {
        // Defensive: if velocity columns are unavailable (e.g. a catalogue
        // without vx/vy/vz was loaded while Velocity mode lingered), fall back to
        // the ellipsoid shape rather than orienting by a missing array.
        const bool hasVel = this->m_velocityColIdx[0] >= 0 && this->m_velocityColIdx[1] >= 0
                && this->m_velocityColIdx[2] >= 0;
        if (!hasVel) {
            this->geometryMode = GeometryMode::Ellipsoid;
            this->glyphMapper->SetSourceConnection(this->sphereSource->GetOutputPort());
            restoreShapeScaling();
            break;
        }
        // Arrows oriented by the velocity vector, scaled by speed.
        this->glyphMapper->SetSourceConnection(this->arrowSource->GetOutputPort());
        this->glyphMapper->SetOrientationArray("VelocityVector");
        this->glyphMapper->SetOrientationModeToDirection();
        this->glyphMapper->OrientOn();
        this->glyphMapper->SetScaleArray("VelocityVector");
        this->glyphMapper->SetScaleModeToScaleByMagnitude();
        // Scale so the fastest arrow spans ~6% of the data diagonal.
        double maxSpeed = 0.0;
        for (const auto &e : this->entries) {
            double vx = 0.0, vy = 0.0, vz = 0.0;
            this->rawFieldValue(e, this->m_velocityColIdx[0], vx);
            this->rawFieldValue(e, this->m_velocityColIdx[1], vy);
            this->rawFieldValue(e, this->m_velocityColIdx[2], vz);
            maxSpeed = std::max(maxSpeed, std::sqrt(vx * vx + vy * vy + vz * vz));
        }
        double b[6];
        this->sourcePoints->GetBounds(b);
        const double diag = std::sqrt((b[1] - b[0]) * (b[1] - b[0]) + (b[3] - b[2]) * (b[3] - b[2])
                                      + (b[5] - b[4]) * (b[5] - b[4]));
        this->glyphMapper->SetScaleFactor(
                (maxSpeed > 1e-12 && diag > 0.0) ? 0.06 * diag / maxSpeed : 1.0);
        break;
    }
    case GeometryMode::Point:
        this->glyphActor->VisibilityOff();
        this->pointsActor->VisibilityOn();
        restoreShapeScaling();
        break;
    case GeometryMode::Gaussian:
        this->glyphActor->VisibilityOff();
        this->gaussianActor->VisibilityOn();
        restoreShapeScaling();
        this->updateGaussianSplats();
        break;
    }

    // updateGlyphScales drives the ScaleVector (ellipsoid) sizing — irrelevant in
    // Velocity mode, which scales by the velocity magnitude instead.
    laps.lap(u"glyphs: shape"_s);
    if (this->geometryMode != GeometryMode::Velocity)
        this->updateGlyphScales();
    laps.lap(u"glyphs: sizes"_s);
    this->renderWindow->Render();
    laps.lap(u"glyphs: Render() call"_s);
}

void vtkWindowCatalogue3D::updateGlyphScales()
{
    if (entries.empty()) {
        return;
    }

    sizeNormalizationValue = 1.0;
    bool anyValid = false;
    int normIdx = 0;
    for (const auto &entry : entries) {
        this->pumpSceneBuild(normIdx++);
        bool ok = false;
        const double value = this->mappedSizeValue(entry, ok);
        if (!ok || !std::isfinite(value) || value <= 0.0) {
            continue;
        }
        sizeNormalizationValue = std::max(sizeNormalizationValue, value);
        anyValid = true;
    }
    if (!anyValid) {
        qWarning() << "[catalogue3d] invalid size mapping" << this->mapSizeKey
                   << "-> fallback to fixed size";
        this->mapSizeKey = QStringLiteral("builtin:fixed");
        if (this->comboMapSize) {
            QSignalBlocker blocker(this->comboMapSize);
            this->comboMapSize->setCurrentIndex(0);
        }
        this->sizeMode = SizeMode::Fixed;
        sizeNormalizationValue = 1.0;
    }

    const double sliderScale = ui->sliderScale->value() / 100.0;
    double minVisual = std::numeric_limits<double>::max();
    double maxVisual = 0.0;
    const bool ellipsoid = this->geometryMode == GeometryMode::Ellipsoid;
    const bool sizedByMajor = ellipsoid && this->mapSizeKey == QStringLiteral("builtin:major");
    const bool sizedByLls = ellipsoid && this->mapSizeKey == QStringLiteral("builtin:lls");
    // The columns, found once for the loop (each detection maps every header).
    const QString majorAxisField = sizedByMajor
            ? Catalogue3DParser::detail::detectedMajorAxisField(this->schema) : QString();
    const QString minorAxisField = sizedByMajor
            ? Catalogue3DParser::detail::detectedMinorAxisField(this->schema) : QString();
    const QString llsField = sizedByLls
            ? Catalogue3DParser::detail::detectedLlsField(this->schema) : QString();
    for (vtkIdType i = 0; i < static_cast<vtkIdType>(entries.size()); ++i) {
        this->pumpSceneBuild(static_cast<int>(i));
        const Catalogue3DEntry &entry = entries[static_cast<std::size_t>(i)];
        bool ok = false;
        const double sourceValue = this->mappedSizeValue(entry, ok);
        const double normalized = ok && sourceValue > 0.0
                ? std::clamp(sourceValue / sizeNormalizationValue, 0.15, 1.6)
                : 0.35;
        double major = defaultGlyphRadius * sliderScale * normalized;
        double minor = major;
        double depth = major;

        if (this->geometryMode == GeometryMode::Ellipsoid) {
            // Only the axes the size key asks for are read (a table of particles sized by
            // a column reads none).
            if (sizedByMajor) {
                const double majorAxisArcmin = Catalogue3DParser::detail::entryMajorAxisArcmin(
                        entry, this->schema, majorAxisField);
                if (majorAxisArcmin > 0.0) {
                    const double minorAxisArcmin = Catalogue3DParser::detail::entryMinorAxisArcmin(
                            entry, this->schema, minorAxisField);
                    major = defaultGlyphRadius * sliderScale * std::max(0.15, majorAxisArcmin / sizeNormalizationValue);
                    const double minorNorm = minorAxisArcmin > 0.0
                            ? std::max(0.12, minorAxisArcmin / sizeNormalizationValue)
                            : std::max(0.12, majorAxisArcmin / sizeNormalizationValue * 0.65);
                    minor = defaultGlyphRadius * sliderScale * minorNorm;
                    depth = minor;
                }
            } else if (sizedByLls) {
                const double llsMajorKpc = Catalogue3DParser::detail::entryLlsMajorKpc(
                        entry, this->schema, llsField);
                if (llsMajorKpc > 0.0) {
                    const double llsMinorKpc = Catalogue3DParser::detail::entryLlsMinorKpc(
                            entry, this->schema, llsField);
                    major = defaultGlyphRadius * sliderScale * std::max(0.15, llsMajorKpc / sizeNormalizationValue);
                    const double minorNorm = llsMinorKpc > 0.0
                            ? std::max(0.12, llsMinorKpc / sizeNormalizationValue)
                            : std::max(0.12, llsMajorKpc / sizeNormalizationValue * 0.7);
                    minor = defaultGlyphRadius * sliderScale * minorNorm;
                    depth = minor;
                }
            }
        }

        if (this->geometryMode == GeometryMode::Sphere || this->geometryMode == GeometryMode::Point
            || this->geometryMode == GeometryMode::Cross) {
            major = minor = depth = defaultGlyphRadius * sliderScale * normalized;
        }

        this->glyphScaleVectors->SetTuple3(i, minor, major, depth);
        minVisual = std::min(minVisual, std::min({ minor, major, depth }));
        maxVisual = std::max(maxVisual, std::max({ minor, major, depth }));
    }
    this->glyphScaleVectors->Modified();
    this->sourcesPolyData->Modified();   // bump so the glyph mapper re-reads the scale vectors
    this->glyphMapper->Modified();
    this->pointsActor->GetProperty()->SetPointSize(this->pointSizeFromScale());

    updateHighlightSphere(hoverSphere.Get(), hoverActor.Get(), hoveredIndex, 1.45);
    updateHighlightSphere(selectSphere.Get(), selectActor.Get(), selectedIndex, 1.28);
    this->updateSampSubset(false);
    qInfo() << "[catalogue3d] size mapping:" << this->mapSizeKey
            << "visual range:" << minVisual << maxVisual;
}

double vtkWindowCatalogue3D::pointSizeFromScale() const
{
    return ParticleSplatDefaults::pointSizeForSlider(ui->sliderScale->value());
}

void vtkWindowCatalogue3D::captureSplatBasis()
{
    // Taken in every shape, so that splats chosen after a filter still have
    // the table with no filter; another table or snapshot starts again.
    const QString key = this->filepath + u'|' + this->m_cataloguePaths.join(u'|') + u'|'
            + QString::number(this->m_tableRows);
    if (key != this->m_splatBasisKey)
        this->m_splatCount = 0;
    if (this->m_appliedFilters.filters().empty() || this->m_splatCount <= 0) {
        this->sourcePoints->GetBounds(this->m_splatBounds);
        this->m_splatCount = static_cast<vtkIdType>(this->entries.size());
        // The share of the box the points occupy sizes the splats with it
        // (issue #690), of the same points as the backend's estimate.
        this->m_splatOccupied = ParticleSplatVtk::occupiedFraction(this->sourcePoints, this->m_splatBounds);
        this->m_splatBasisKey = key;
    }
}

void vtkWindowCatalogue3D::updateGaussianSplats()
{
    // Sized to the mean spacing of the points drawn and faded by their number,
    // as the former VBT point viewer and the backend's point session do
    // (ParticleSplatDefaults::splatStyle). The box and the number of points
    // are those with no filter: a filter that cuts a slab keeps the density.
    // The render budget's level of detail draws every stride-th point, so it
    // is sized as table / stride points over the same box: larger splats,
    // each carrying the light of the points it stands for.
    this->captureSplatBasis();
    const double rows = static_cast<double>(this->m_splatCount)
            / static_cast<double>(std::max<long long>(1, this->m_renderStride));
    const ParticleSplatDefaults::SplatStyle style = ParticleSplatDefaults::splatStyle(
            this->m_splatBounds, rows,
            ParticleSplatDefaults::splatSizeForSlider(ui->sliderScale->value()),
            ParticleSplatDefaults::kIntensity, this->m_splatOccupied);
    // A width per particle (issue #603), once the backend has given them: each
    // splat carries the light a uniform one does. Until then, one for all.
    if (this->m_splatWidth != ParticleSplatDefaults::SplatWidth::Uniform) {
        this->ensureSplatLengths();
        if (!this->m_splatLengths.empty() && this->m_splatLengthsKey == this->splatLengthsKeyNow()) {
            this->applyAdaptiveSplats(style);
            return;
        }
    }
    this->clearAdaptiveSplats();
    this->gaussianMapper->SetScaleFactor(style.radius);
    ParticleSplatVtk::setSplatGain(this->gaussianMapper, style.gain);
}
