// vtkWindowCube_Lasso.cpp
// ── Kinematic Lasso ──────────────────────────────────────────────────────────
// Interactive kinematics-aware 3-D selection: the user clicks a source they can
// SEE in the volume render; a vtkVolumePicker ray-casts the click to a seed
// voxel; the backend grows a geodesic, velocity-weighted region from that seed
// (/v1/cube/kinematic_select_bin); the returned bounding-box mask is contoured as
// a green isosurface overlay showing the selected object. No coordinates, no box.

#include "vtkWindowCube.h"
#include "CubeLodVolumes.h"

#include "theme/ToolDialogStyle.h"
#include "theme/VisivoTheme.h"
#include "qcustomplot/qcustomplot.h"
#include "ui_vtkWindowCube.h"

#include "CubeRegionGeom.h"
#include "InspectorPanel.h"
#include "KinematicLevelField.h"
#include "WorkspaceChrome.h"
#include "app/BackendClient.h"

#include <vtkActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCommand.h>
#include <vtkContourFilter.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkFloatArray.h>
#include <vtkFlyingEdges3D.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkInteractorStyleImage.h>
#include <vtkInteractorStyleUser.h>
#include <vtkPointData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkSmartPointer.h>
#include <vtkSphereSource.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkTrivialProducer.h>
#include <vtkMatrix4x4.h>
#include <vtkVolumePicker.h>

#include "app/DatasetRelease.h"
#include <QApplication>
#include <QScopeGuard>
#include <QComboBox>
#include <QDockWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QtConcurrentRun>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

using namespace Qt::StringLiterals;

namespace {

// What to tell the user when the node cap cut a grow's domain: the selection
// is exact within the box(es) only. Appended to the completion message that
// follows a presentation rather than posted on its own, which that message
// would overwrite before the event loop ever showed it.
QString trimNote(int trimBox)
{
    return trimBox > 0
            ? u" The source exceeded the graph budget: one or more grows were cut to a "
              u"seed-centred box (largest half-width %1 voxels), each restricted to its own "
              u"box; recorded in the product's provenance."_s.arg(trimBox)
            : QString();
}

// Network-only worker (value copies; never touches `this`). Returns a GUI-side
// result; the VTK isosurface is built on the GUI thread (the ROI is small).
RemoteKinematicSelectResult fetchKinematicSelect(
        QString url, QString token, QString session, QString datasetId,
        int seedZ, int seedY, int seedX, double reach, double lambdaV, int roiRadius,
        QVector<std::array<int, 3>> addSeeds, QVector<std::array<int, 3>> subSeeds,
        double sigma, double nsigma, double smoothV, double smoothXy, QString noiseWhere)
{
    BackendClient client(url, token);
    client.setSessionId(session);
    // sigma 0: the backend measures its own robust σ over the cube.
    const BackendKinematicSelectResult b = client.kinematicSelect(
            datasetId, seedZ, seedY, seedX, reach, lambdaV, sigma,
            nsigma, roiRadius, addSeeds, subSeeds, smoothV, smoothXy);
    RemoteKinematicSelectResult out;
    out.valid = b.valid;
    out.errorMessage = b.error;
    out.roiWidth = b.roiWidth; out.roiHeight = b.roiHeight; out.roiDepth = b.roiDepth;
    out.originX = b.originX; out.originY = b.originY; out.originZ = b.originZ;
    out.fullWidth = b.fullWidth; out.fullHeight = b.fullHeight; out.fullDepth = b.fullDepth;
    out.count = b.count;
    for (int i = 0; i < 6; ++i) out.bbox[i] = b.bbox[i];
    out.data = b.data;
    // A single-budget grow: the shell is sized by the reach, so that is the
    // budget a replay passes as reach_max.
    out.grow = visivo::LassoGrowRequest{ { seedZ, seedY, seedX }, addSeeds, subSeeds,
                                         reach, lambdaV, sigma, nsigma, roiRadius,
                                         /*reachMax=*/reach, smoothV, smoothXy };
    out.noiseWhere = noiseWhere;
    out.trimBox = b.trimBox;
    return out;
}

// Network-only worker for the geodesic level field (value copies; never touches
// `this`). Fetched once per seed/λv so the Reach slider can be scrubbed locally.
BackendKinematicLevelsResult fetchKinematicLevels(
        QString url, QString token, QString session, QString datasetId,
        int seedZ, int seedY, int seedX, double reachMax, double lambdaV, int roiRadius,
        QVector<std::array<int, 3>> addSeeds, QVector<std::array<int, 3>> subSeeds,
        double sigma, double nsigma, double smoothV, double smoothXy)
{
    BackendClient client(url, token);
    client.setSessionId(session);
    return client.kinematicLevels(datasetId, seedZ, seedY, seedX, reachMax, lambdaV,
                                  sigma, nsigma, roiRadius,
                                  addSeeds, subSeeds, smoothV, smoothXy);
}

// (De-duplicated in E-04: the per-channel mask refinement below now uses the
// shared CubeRegionGeom::pointInPolygon — proven behaviour-equivalent to the old
// local copy: the +0.5 pixel-centre shift is a uniform translation of point and
// vertices together, the ≥3-vertex guard is already enforced by the caller, and
// the horizontal-edge divide is short-circuited by the (yi>py)!=(yj>py) test.)

}  // namespace

void vtkWindowCube::setKinematicLassoActive(bool active)
{
    this->m_lassoActive = active;
    auto *iren = ui->vtkCube && ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetInteractor() : nullptr;
    if (!iren) {
        return;
    }
    if (active) {
        // Selection is bound to the DOUBLE-click: single left-drag stays free for
        // rotating the volume to line up the source, then a double-click picks it.
        // This is unambiguous (the OS position-locks a double-click) — no fragile
        // click-vs-drag pixel heuristic that a firm tap or a HiDPI display defeats.
        if (!this->m_lassoReleaseTag) {
            this->m_lassoReleaseTag = iren->AddObserver(
                    vtkCommand::LeftButtonDoubleClickEvent, this, &vtkWindowCube::onLassoRelease, 1.0);
        }
        ui->vtkCube->setCursor(Qt::CrossCursor);
        // 0 = object-bounded: the backend grows the whole connected source from one
        // click (component of the ≥nσ emission), so a single double-click grabs the
        // entire galaxy/clump — no fixed ROI box to clip large extended objects.
        this->m_lassoRoiRadius = 0;
        // Open the panel right away so the controls are discoverable before the
        // first click, and paint an in-viewport prompt telling the user what to do.
        this->ensureLassoPanel();
        this->showLassoPanel();
        // Keep the mouse/keyboard focus on the 3-D view so the very first click
        // selects instead of being spent re-focusing the widget.
        ui->vtkCube->setFocus(Qt::OtherFocusReason);
        if (!this->m_lassoHasSeed) this->showLassoHint(true);
        this->statusBar()->showMessage(
                u"Kinematic Lasso: drag to rotate, then double-click a source to select it."_s, 0);
    } else {
        if (this->m_lassoReleaseTag) { iren->RemoveObserver(this->m_lassoReleaseTag); this->m_lassoReleaseTag = 0; }
        ui->vtkCube->setCursor(Qt::ArrowCursor);
        this->showLassoHint(false);
        // Un-checking the tool CLOSES it: the selection it drew goes with it, along
        // with any 2-D refinement, and the Parameters tab is handed back. Leaving
        // the green surface behind with no controls to Apply or Clear it is the
        // one state the user cannot get out of. Clearing without closing is what
        // the panel's own "Clear selection" is for.
        if (this->m_lassoDisarmIsSuspend) {
            // The 3-D view left the layout: keep the selection and its controls so
            // they are still there when the pane comes back.
            this->updateLassoSeedMarkerVisibility();
        } else {
            this->clearKinematicLassoSelection();   // releases the Parameters tab: m_lassoActive is already false
        }
        this->statusBar()->clearMessage();
    }
}

void vtkWindowCube::showLassoHint(bool on)
{
    auto *renderer = ui->vtkCube && ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!on && !renderer) {
        this->m_lassoHintActor = nullptr;   // renderer already gone (teardown) → just release
        return;
    }
    if (!renderer) {
        return;
    }
    if (on) {
        if (!this->m_lassoHintActor) {
            this->m_lassoHintActor = vtkSmartPointer<vtkTextActor>::New();
            this->m_lassoHintActor->SetInput(
                    "Drag to rotate.  Double-click a source to select it.   "
                    "(Shift = add,  Alt = subtract)");
            auto *tp = this->m_lassoHintActor->GetTextProperty();
            tp->SetFontSize(13);
            tp->SetJustificationToCentered();
            tp->SetVerticalJustificationToTop();
            tp->SetColor(0.62, 0.78, 0.68);      // muted green — informative, not shouting
            tp->SetOpacity(0.75);
            tp->SetShadow(0);
            this->m_lassoHintActor->GetPositionCoordinate()
                    ->SetCoordinateSystemToNormalizedViewport();
            this->m_lassoHintActor->SetPosition(0.5, 0.985);
            renderer->AddActor2D(this->m_lassoHintActor);
        }
    } else if (this->m_lassoHintActor) {
        renderer->RemoveActor2D(this->m_lassoHintActor);
        this->m_lassoHintActor = nullptr;
    }
    if (ui->vtkCube->renderWindow()) ui->vtkCube->renderWindow()->Render();
}

// Selection handler — bound to the LEFT DOUBLE-click (single drag rotates freely).
void vtkWindowCube::onLassoRelease()
{
    if (!this->m_lassoActive
        || this->m_lassoSelectWatcher.isRunning() || this->m_lassoLevelsWatcher.isRunning()) {
        return;
    }
    auto *iren = ui->vtkCube && ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetInteractor() : nullptr;
    auto *renderer = ui->vtkCube && ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!iren || !renderer) {
        return;
    }
    int pos[2];
    iren->GetEventPosition(pos);

    // Ray-cast the click into the VOLUME: the picker stops at the visible surface
    // of the source (where the transfer function accumulates opacity) → the seed
    // voxel of whatever you clicked on.
    // Only the data can be picked: the cutting plane, a kinematic-model wireframe
    // or a catalogue in front of the source would otherwise stop the ray first
    // and seed the selection at their own voxel (0,0,0) or at nothing.
    auto picker = vtkSmartPointer<vtkVolumePicker>::New();
    picker->SetVolumeOpacityIsovalue(0.05);
    picker->PickFromListOn();
    // Shown = in the renderer AND visible: isosurface mode takes the volume out of
    // the renderer without touching its visibility flag.
    const bool volumeShown = this->volumeLayerShown(renderer);
    vtkActor *iso = this->currentIsosurfaceActor;
    const bool isoShown = !volumeShown && iso && renderer->HasViewProp(iso) && iso->GetVisibility() != 0;
    // Several surfaces (issue #526): the click may land on any of them.
    const QVector<vtkActor *> surfaces = this->isoSurfaceActors();
    if (volumeShown) {
        // The blocks of a refined box stand in for the volume while shown.
        if (this->m_lod && this->m_lod->active())
            this->m_lod->addToPickList(picker);
        else
            picker->AddPickList(this->volume);
    } else if (isoShown) {
        for (vtkActor *surface : surfaces)
            picker->AddPickList(surface);
    }
    if ((!volumeShown && !isoShown) || picker->Pick(pos[0], pos[1], 0.0, renderer) == 0) {
        qDebug().noquote() << u"[lasso] no pick at (%1,%2) volume=%3 iso=%4"_s
                                      .arg(pos[0]).arg(pos[1]).arg(volumeShown).arg(isoShown);
        this->statusBar()->showMessage(u"Kinematic Lasso: click on visible emission."_s, 2000);
        return;
    }
    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!cubeImage) {
        return;
    }
    int ijk[3];
    // The blocks of a refined box are images of their own: GetPointIJK would
    // index the block that was hit, so the hit's world position is used, on
    // the finest data drawn there.
    const bool lodPick = volumeShown && this->m_lod && this->m_lod->active();
    double hitWorld[3] = { 0., 0., 0. };
    if (lodPick) {
        picker->GetPickPosition(hitWorld);
        double org[3], sp[3];
        int dims[3];
        cubeImage->GetOrigin(org);
        cubeImage->GetSpacing(sp);
        cubeImage->GetDimensions(dims);
        for (int a = 0; a < 3; ++a)
            ijk[a] = std::clamp(static_cast<int>(std::lround((hitWorld[a] - org[a]) / (sp[a] != 0. ? sp[a] : 1.))),
                                0, std::max(0, dims[a] - 1));
    } else if (volumeShown) {
        picker->GetPointIJK(ijk);   // voxel index in the DISPLAYED cube
    } else {
        // The isosurface is a mesh, not voxels: take the picked point back
        // through the actor's transform into the image it was contoured from.
        double world[4] = { 0., 0., 0., 1. };
        picker->GetPickPosition(world);
        vtkNew<vtkMatrix4x4> inv;
        vtkMatrix4x4::Invert(iso->GetMatrix(), inv);
        double local[4];
        inv->MultiplyPoint(world, local);
        int dims[3];
        double org[3], sp[3];
        cubeImage->GetDimensions(dims);
        cubeImage->GetOrigin(org);
        cubeImage->GetSpacing(sp);
        for (int a = 0; a < 3; ++a)
            ijk[a] = std::clamp(static_cast<int>(std::lround((local[a] - org[a]) / (sp[a] != 0. ? sp[a] : 1.))),
                                0, std::max(0, dims[a] - 1));
    }

    // Map the displayed-cube voxel → full-resolution cube voxel (the backend
    // selection runs on the full cube), through the display's world: a
    // high-res ROI subvolume is spacing-1 with its origin at the ROI corner,
    // so its world IS the cube's voxels; a preview's world is its own sample
    // index, which displayToCube turns into the cube voxel it stands for
    // (strided or block means, #320).
    double dorg[3], dspc[3];
    cubeImage->GetOrigin(dorg);
    cubeImage->GetSpacing(dspc);
    const auto toFull = [&](int axis, int full1) -> int {
        const double w = lodPick ? hitWorld[axis] : dorg[axis] + ijk[axis] * dspc[axis];
        return std::clamp(static_cast<int>(std::lround(this->displayToCube(w))), 0, std::max(0, full1 - 1));
    };
    const int seedX = toFull(0, this->remoteDatasetWidth);
    const int seedY = toFull(1, this->remoteDatasetHeight);
    const int seedZ = toFull(2, this->remoteDatasetDepth);

    qDebug().noquote()
            << QStringLiteral("[lasso] pick display ijk=(%1,%2,%3) → full seed=(%4,%5,%6) "
                              "reach=%7 lambda_v=%8")
                       .arg(ijk[0]).arg(ijk[1]).arg(ijk[2])
                       .arg(seedX).arg(seedY).arg(seedZ)
                       .arg(this->m_lassoReach).arg(this->m_lassoLambdaV);

    // Instant feedback: drop a marker exactly where you clicked so it is obvious
    // the click registered while the grow computes.
    double world[3];
    picker->GetPickPosition(world);
    this->placeLassoSeedMarker(world);

    // The marker shows where the LAST click landed, which for a ⇧/⌥ click is not
    // the primary seed — so it is tracked separately from m_lassoLastSeed, which
    // is the grow's origin and must not move.
    this->m_lassoMarkerSeed = { seedZ, seedY, seedX };

    // ⇧-click ADDs another source (union); ⌥-click CARVEs a region out; a plain
    // click starts a fresh selection.
    const bool shift = iren->GetShiftKey();
    const bool alt = iren->GetAltKey();
    if (shift && this->m_lassoHasSeed) {
        this->m_lassoAddSeeds.push_back({ seedZ, seedY, seedX });
    } else if (alt && this->m_lassoHasSeed) {
        this->m_lassoSubSeeds.push_back({ seedZ, seedY, seedX });
    } else {
        this->m_lassoLastSeed[0] = seedZ;
        this->m_lassoLastSeed[1] = seedY;
        this->m_lassoLastSeed[2] = seedX;
        this->m_lassoAddSeeds.clear();
        this->m_lassoSubSeeds.clear();
        this->m_lassoHasSeed = true;
    }
    this->requestLassoSelection();
}

void vtkWindowCube::requestLassoSelection()
{
    if (!this->m_lassoHasSeed) {
        return;
    }
    if (this->m_lassoSelectWatcher.isRunning() || this->m_lassoLevelsWatcher.isRunning()) {
        this->m_lassoPendingRegrow = true;   // honour the latest params once the current grow ends
        return;
    }
    this->m_lassoDiscardResult = false;
    this->m_lassoLevels = {};   // the seeds changed → the cached field is stale
    this->m_lassoMaskHandEdited = false;
    // The mask is about to be recomputed → any in-progress 2-D refinement is against
    // a stale mask; tear it down so its observers don't edit the wrong array.
    if (this->m_lassoEditActive) this->setLassoEditActive(false);
    if (this->m_lassoEditToggle) {
        QSignalBlocker b(this->m_lassoEditToggle);
        this->m_lassoEditToggle->setChecked(false);
    }
    this->setLassoApplyEnabled(false);   // block Apply on a soon-to-be-superseded surface
    // Busy feedback scoped to the 3-D widget (not a global override cursor, which
    // could stick if the window closes mid-grow) + a prominent status.
    if (ui->vtkCube) ui->vtkCube->setCursor(Qt::BusyCursor);
    this->statusBar()->showMessage(u"Kinematic Lasso: growing selection…"_s, 0);
    // A grow is starting (from a click, or from a slider release): bring the marker
    // back over whatever surface is still on screen.
    this->updateLassoSeedMarkerVisibility();

    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
    const double reach = this->m_lassoReach, lambdaV = this->m_lassoLambdaV;
    const int roiRadius = this->m_lassoRoiRadius;
    const int seedZ = this->m_lassoLastSeed[0];
    const int seedY = this->m_lassoLastSeed[1];
    const int seedX = this->m_lassoLastSeed[2];
    const QVector<std::array<int, 3>> addSeeds = this->m_lassoAddSeeds;
    const QVector<std::array<int, 3>> subSeeds = this->m_lassoSubSeeds;
    // One grow covering every budget the slider can reach, so dragging Reach
    // afterwards is a local threshold instead of a round trip. Falls back to the
    // single-budget grow if the backend does not serve level fields.
    const double reachMax = this->m_lassoReachSlider
            ? double(this->m_lassoReachSlider->maximum())
            : reach;
    // Snapshot the identity this fetch is for; the handler tags the cache with
    // it rather than with whatever the sliders hold by the time it lands.
    this->m_lassoLevelsReqLambdaV = lambdaV;
    this->m_lassoLevelsReqNSigma = this->m_lassoNSigma;
    this->m_lassoLevelsReqSigma = this->m_noiseSigma;
    this->m_lassoLevelsReqNoiseWhere = this->m_noiseWhere;
    this->m_lassoLevelsReqSmooth = this->m_lassoSmoothPreset;
    const auto smoothing = this->lassoSmoothing();
    this->m_lassoLevelsReqSeeds = addSeeds;
    this->m_lassoLevelsReqSubSeeds = subSeeds;
    this->m_lassoLevelsReqSeed[0] = seedZ;
    this->m_lassoLevelsReqSeed[1] = seedY;
    this->m_lassoLevelsReqSeed[2] = seedX;
    this->m_lassoLevelsWatcher.setFuture(QtConcurrent::run(
            &fetchKinematicLevels, url, token, session, dataset,
            seedZ, seedY, seedX, reachMax, lambdaV, roiRadius, addSeeds, subSeeds,
            this->noiseSigmaInFileUnits(), this->m_lassoNSigma, smoothing[0], smoothing[1]));
    this->refreshKinematicFitAvailability();   // no fit of a selection being regrown
}

void vtkWindowCube::requestLassoGrow()
{
    if (this->m_lassoSelectWatcher.isRunning()) {
        this->m_lassoPendingRegrow = true;
        return;
    }
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
    this->m_lassoSelectWatcher.setFuture(QtConcurrent::run(
            &fetchKinematicSelect, url, token, session, dataset,
            this->m_lassoLastSeed[0], this->m_lassoLastSeed[1], this->m_lassoLastSeed[2],
            this->m_lassoReach, this->m_lassoLambdaV, this->m_lassoRoiRadius,
            this->m_lassoAddSeeds, this->m_lassoSubSeeds, this->noiseSigmaInFileUnits(),
            this->m_lassoNSigma, this->lassoSmoothing()[0], this->lassoSmoothing()[1],
            this->m_noiseWhere));
    this->refreshKinematicFitAvailability();
}

std::array<double, 2> vtkWindowCube::lassoSmoothingFor(int preset)
{
    // (velocity, spatial) Gaussian σ in voxels — the three settings the paper's
    // validation used: (1,3,3) on compact HCG 44 sources, (2,4,4) on WALLABY's
    // faint sources, (2,6,6) on the extended disc of NGC 3137.
    switch (preset) {
    case 1: return { 1.0, 3.0 };
    case 2: return { 2.0, 4.0 };
    case 3: return { 2.0, 6.0 };
    default: return { 0.0, 0.0 };
    }
}

std::array<double, 2> vtkWindowCube::lassoSmoothing() const
{
    return lassoSmoothingFor(this->m_lassoSmoothPreset);
}

void vtkWindowCube::placeLassoSeedMarker(const double world[3], bool render)
{
    auto *renderer = ui->vtkCube && ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!renderer) {
        return;
    }
    const auto diagOf = [](const double b[6]) {
        return std::sqrt((b[1] - b[0]) * (b[1] - b[0]) + (b[3] - b[2]) * (b[3] - b[2])
                         + (b[5] - b[4]) * (b[5] - b[4]));
    };
    double b[6];
    renderer->ComputeVisiblePropBounds(b);
    const double sceneDiag = diagOf(b);
    // Before a selection exists the marker is the only feedback that the click
    // landed, so it is sized against the scene. Once the green surface is there
    // the marker must not hide it: a compact source (a few thousand voxels) is
    // smaller than 1.2% of a 1046x952x398 scene diagonal, which is exactly how a
    // selection ended up completely covered by the seed.
    double radius = std::max(0.4, 0.012 * (sceneDiag > 0 ? sceneDiag : 64.0));
    if (this->m_lassoActor && this->m_lassoActor->GetMapper()) {
        double sb[6];
        this->m_lassoActor->GetBounds(sb);
        const double selDiag = diagOf(sb);
        if (selDiag > 0) {
            radius = std::clamp(0.10 * selDiag, 0.4, radius);
        }
    }
    auto sphere = vtkSmartPointer<vtkSphereSource>::New();
    sphere->SetCenter(world[0], world[1], world[2]);
    sphere->SetRadius(radius);
    sphere->SetThetaResolution(16);
    sphere->SetPhiResolution(16);
    sphere->Update();
    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputConnection(sphere->GetOutputPort());
    if (!this->m_lassoSeedActor) {
        this->m_lassoSeedActor = vtkSmartPointer<vtkActor>::New();
        renderer->AddActor(this->m_lassoSeedActor);
    }
    this->m_lassoSeedActor->SetMapper(mapper);
    this->m_lassoSeedActor->GetProperty()->SetColor(1.0, 0.9, 0.1);   // yellow seed
    this->m_lassoSeedActor->GetProperty()->LightingOff();
    this->m_lassoSeedActor->PickableOff();
    this->updateLassoSeedMarkerVisibility(/*render=*/false);
    if (render) {
        ui->vtkCube->renderWindow()->Render();
    }
}

void vtkWindowCube::updateLassoSeedMarkerVisibility(bool render)
{
    if (!this->m_lassoSeedActor) {
        return;
    }
    // The marker exists to say "your click landed" while the grow runs — which is
    // the only moment there is nothing else to look at. Once the green surface is
    // up it IS the answer, and a dot sitting inside it only hides the middle of
    // the source, so the marker steps aside. It comes back on the next click, and
    // stays whenever there is no surface: an empty result, a failed grow, or a
    // 2-D subtraction that erased the last selected voxel. The test is on the
    // surface actually having geometry — a mask can be non-empty and still
    // contour to nothing.
    const bool growing = this->m_lassoSelectWatcher.isRunning()
            || this->m_lassoLevelsWatcher.isRunning();
    const int want = (growing || !this->m_lassoSurfaceShown) ? 1 : 0;
    if (this->m_lassoSeedActor->GetVisibility() == want) {
        return;
    }
    this->m_lassoSeedActor->SetVisibility(want);
    if (render && ui->vtkCube && ui->vtkCube->renderWindow()) {
        ui->vtkCube->renderWindow()->Render();
    }
}

void vtkWindowCube::onLassoSelectReady()
{
    // Whatever this handler does — present, fail, discard, re-request — the marker
    // must end up agreeing with what is on screen.
    const auto markerSync = qScopeGuard([this] {
        this->updateLassoSeedMarkerVisibility();
        this->refreshKinematicFitAvailability();   // a grow ended: the fit may be offered
    });
    if (ui->vtkCube) ui->vtkCube->setCursor(this->m_lassoActive ? Qt::CrossCursor : Qt::ArrowCursor);
    const RemoteKinematicSelectResult r = this->m_lassoSelectWatcher.result();
    this->statusBar()->clearMessage();
    // The selection was cleared while this grow was in flight → drop the result.
    if (this->m_lassoDiscardResult) {
        this->m_lassoDiscardResult = false;
        this->m_lassoPendingRegrow = false;
        return;
    }
    // A slider moved during the grow → honour the newest params after handling this.
    const bool pending = this->m_lassoPendingRegrow;
    this->m_lassoPendingRegrow = false;
    if (!r.valid) {
        this->statusBar()->showMessage(u"Kinematic Lasso failed: %1"_s.arg(r.errorMessage), 4000);
        if (pending) this->requestLassoSelection();
        return;
    }
    if (r.count <= 0) {
        this->clearPresentedLassoSelection(true);
        this->statusBar()->showMessage(
                u"Kinematic Lasso: nothing selected. Click brighter emission."_s, 3000);
        if (pending) this->requestLassoSelection();
        return;
    }
    this->showLassoHint(false);   // a source is selected → the prompt has done its job
    this->presentLassoSelection(r);
    if (!(ui->vtkCube && ui->vtkCube->renderWindow()
          && ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer())) {
        return;
    }

    this->ensureLassoPanel();
    // The first selection mounts the controls (they are built lazily, so arming
    // had nothing to show). A later result — a slider re-grow — must not reorder
    // the Parameters tab over a tool switched on since, and one arriving after the
    // tool was disarmed must not mount anything.
    if (this->m_lassoActive && !this->toolSettingsClaimed(u"Kinematic Lasso"_s))
        this->showLassoPanel(true);
    if (this->m_lassoCountLabel) {
        this->m_lassoCountLabel->setText(u"%1 voxels selected"_s.arg(r.count));
    }
    this->statusBar()->showMessage(
            u"Kinematic Lasso: %1 voxels selected, tune reach / velocity coupling to refine."_s
                            .arg(r.count)
                    + trimNote(r.trimBox),
            r.trimBox > 0 ? 10000 : 4000);

    if (pending)
        this->requestLassoSelection();            // a slider moved mid-grow → re-grow now
    else
        this->setLassoApplyEnabled(true);         // the displayed surface is now current
}

void vtkWindowCube::clearPresentedLassoSelection(bool render)
{
    // "Nothing selected" must leave nothing on screen. Both the local threshold
    // and the backend grow route here so an empty answer cannot leave the previous
    // surface, its 2-D contour and a non-zero count behind, which would contradict
    // the status message the user just read.
    this->m_lassoMaskBytes.clear();
    this->m_lassoMaskDims[0] = this->m_lassoMaskDims[1] = this->m_lassoMaskDims[2] = 0;
    this->m_lassoMaskHandEdited = false;
    this->m_lassoMaskGrow = {};
    this->m_lassoMaskNoiseWhere.clear();
    this->m_lassoMaskTrimBox = 0;
    this->m_lassoMaskShared = {};
    this->noteLocalShareSelection();   // issue #188: what the hub holds is no longer shown
    this->refreshShowInHeadset();
    this->refreshKinematicFitAvailability();
    // Leave 2-D refinement properly, not just by greying its button: the mode
    // installs interactor observers, and disabling the toggle would leave them
    // live with no mask under them. Reachable without any edit having been
    // committed (edit mode on, then drag Reach to an empty level set), so it
    // cannot be left to the hand-edited teardown.
    if (this->m_lassoEditActive) this->setLassoEditActive(false);
    if (this->m_lassoEditToggle) {
        QSignalBlocker b(this->m_lassoEditToggle);
        this->m_lassoEditToggle->setChecked(false);
    }
    this->updateLassoMaskOverlay(render);
    this->rebuildLassoIsosurface(false);
    this->setLassoApplyEnabled(false);
    this->refreshLassoChannelProfile();   // empty profile, no extent
    if (this->m_lassoCountLabel) this->m_lassoCountLabel->setText(u"0 voxels selected"_s);
    if (render && ui->vtkCube && ui->vtkCube->renderWindow()) {
        ui->vtkCube->renderWindow()->Render();
    }
}

bool vtkWindowCube::lassoLevelsUsable() const
{
    // lambda_v is part of the COST function, so changing it invalidates the field;
    // Reach only selects a level set of it, so it does not. Seeds obviously do.
    return this->m_lassoLevels.valid
            && qFuzzyCompare(this->m_lassoLevelsLambdaV, this->m_lassoLambdaV)
            // The threshold and the smoothing define the component itself.
            && qFuzzyCompare(this->m_lassoLevelsNSigma, this->m_lassoNSigma)
            && this->m_lassoLevelsSigma == this->m_noiseSigma   // σ scales the cost
            && this->m_lassoLevelsSmooth == this->m_lassoSmoothPreset
            && this->m_lassoLevelsSeed[0] == this->m_lassoLastSeed[0]
            && this->m_lassoLevelsSeed[1] == this->m_lassoLastSeed[1]
            && this->m_lassoLevelsSeed[2] == this->m_lassoLastSeed[2]
            && this->m_lassoLevelsSeeds == this->m_lassoAddSeeds
            && this->m_lassoLevelsSubSeeds == this->m_lassoSubSeeds;
}

vtkWindowCube::LassoLevels vtkWindowCube::showLassoSelectionFromLevels(int reach, bool render)
{
    if (!this->lassoLevelsUsable()) {
        return LassoLevels::NoCache;
    }
    const BackendKinematicLevelsResult &lv = this->m_lassoLevels;
    if (reach > lv.reachMax) {
        return LassoLevels::NoCache;   // past what this field answers for → bigger grow
    }
    // The threshold itself lives in KinematicLevelField so it can be unit-tested
    // without VTK/QtWidgets; a malformed field is reported as NoCache so the
    // caller falls back to a backend grow rather than showing nothing.
    const KinematicLevelField::Input in{
        lv.addLevels, lv.subLevels, lv.roiWidth, lv.roiHeight, lv.roiDepth,
        lv.originX, lv.originY, lv.originZ,
        lv.fullWidth, lv.fullHeight, lv.fullDepth };
    const KinematicLevelField::Result sel = KinematicLevelField::thresholdAt(in, reach);
    if (!sel.valid) {
        return LassoLevels::NoCache;
    }
    // A Reach change recomputes the mask from the geodesic field, so any 2-D
    // hand-refinement on top of it is discarded — the same rule a backend re-grow
    // already followed. Say so instead of losing the work silently.
    // Said once, at the end, together with the trim note when there is one: two
    // messages in a row would leave only the second on screen.
    const bool discarded = this->m_lassoMaskHandEdited;
    const QString discardedNote =
            discarded ? u" 2-D refinements discarded, Reach regrows the mask."_s : QString();
    if (discarded) {
        this->m_lassoMaskHandEdited = false;
        if (this->m_lassoEditActive) this->setLassoEditActive(false);
        if (this->m_lassoEditToggle) {
            QSignalBlocker b(this->m_lassoEditToggle);
            this->m_lassoEditToggle->setChecked(false);
        }
    }
    if (sel.count <= 0) {
        // Legitimate with a carve seed: the budget can exclude everything the add
        // seeds reached. Clear rather than leave a stale surface the user could
        // still Apply.
        this->clearPresentedLassoSelection(render);
        if (discarded)
            this->statusBar()->showMessage(u"Kinematic Lasso:"_s + discardedNote, 4000);
        return LassoLevels::Empty;
    }

    RemoteKinematicSelectResult r;
    r.valid = true;
    r.roiWidth = lv.roiWidth; r.roiHeight = lv.roiHeight; r.roiDepth = lv.roiDepth;
    r.originX = lv.originX; r.originY = lv.originY; r.originZ = lv.originZ;
    r.fullWidth = lv.fullWidth; r.fullHeight = lv.fullHeight; r.fullDepth = lv.fullDepth;
    r.count = sel.count;
    std::copy(sel.bbox.begin(), sel.bbox.end(), r.bbox);
    r.data = sel.mask;
    // A level set of the cached field: the mask's request is the field's
    // identity — not the live controls — at this reach, with the field's budget.
    const auto smooth = lassoSmoothingFor(this->m_lassoLevelsSmooth);
    r.grow = visivo::LassoGrowRequest{
        { this->m_lassoLevelsSeed[0], this->m_lassoLevelsSeed[1], this->m_lassoLevelsSeed[2] },
        this->m_lassoLevelsSeeds, this->m_lassoLevelsSubSeeds,
        double(reach), this->m_lassoLevelsLambdaV, this->m_lassoLevelsSigma,
        this->m_lassoLevelsNSigma, this->m_lassoRoiRadius, double(lv.reachMax),
        smooth[0], smooth[1] };
    r.noiseWhere = this->m_lassoLevelsNoiseWhere;
    r.trimBox = lv.trimBox;

    this->showLassoHint(false);
    this->presentLassoSelection(r);
    if (this->m_lassoCountLabel) {
        this->m_lassoCountLabel->setText(u"%1 voxels selected"_s.arg(sel.count));
    }
    // The trim note once per field: the slider's release re-thresholds the same
    // field and must not repost it over the discard notice, or over itself.
    const bool noteTrim = r.trimBox > 0 && !this->m_lassoLevelsTrimNoted;
    if (noteTrim || discarded)
        this->statusBar()->showMessage(
                u"Kinematic Lasso:"_s + discardedNote + (noteTrim ? trimNote(r.trimBox) : QString()),
                noteTrim ? 10000 : 4000);
    if (r.trimBox > 0)
        this->m_lassoLevelsTrimNoted = true;
    this->setLassoApplyEnabled(true);
    if (render && ui->vtkCube && ui->vtkCube->renderWindow()) {
        ui->vtkCube->renderWindow()->Render();
    }
    return LassoLevels::Shown;
}

void vtkWindowCube::onLassoLevelsReady()
{
    // Whatever this handler does — present, fail, discard, re-request — the marker
    // must end up agreeing with what is on screen.
    const auto markerSync = qScopeGuard([this] {
        this->updateLassoSeedMarkerVisibility();
        this->refreshKinematicFitAvailability();   // a grow ended: the fit may be offered
    });
    const BackendKinematicLevelsResult lv = this->m_lassoLevelsWatcher.result();
    if (ui->vtkCube) ui->vtkCube->setCursor(this->m_lassoActive ? Qt::CrossCursor : Qt::ArrowCursor);
    this->statusBar()->clearMessage();
    // Read the queued-regrow flag BEFORE anything clears it: dropping it here
    // would silently lose work the user asked for while the fetch was in flight.
    const bool pending = this->m_lassoPendingRegrow;
    this->m_lassoPendingRegrow = false;
    if (this->m_lassoDiscardResult) {
        this->m_lassoDiscardResult = false;
        // Cleared mid-fetch. If the user then re-clicked, that click only managed
        // to queue itself (a fetch was running), so it is on us to honour it —
        // otherwise the new seed never gets a selection at all.
        if (pending) this->requestLassoSelection();
        return;
    }
    if (!lv.valid) {
        // Not fatal: fall back to the per-step grow, which every backend has.
        this->m_lassoLevels = {};
        this->requestLassoGrow();
        return;
    }
    // Tag with the request's identity, not the live one.
    this->m_lassoLevels = lv;
    this->m_lassoLevelsLambdaV = this->m_lassoLevelsReqLambdaV;
    this->m_lassoLevelsNSigma = this->m_lassoLevelsReqNSigma;
    this->m_lassoLevelsSigma = this->m_lassoLevelsReqSigma;
    this->m_lassoLevelsNoiseWhere = this->m_lassoLevelsReqNoiseWhere;
    this->m_lassoLevelsTrimNoted = false;   // a new field: say it once if it was cut
    this->m_lassoLevelsSmooth = this->m_lassoLevelsReqSmooth;
    this->m_lassoLevelsSeeds = this->m_lassoLevelsReqSeeds;
    this->m_lassoLevelsSubSeeds = this->m_lassoLevelsReqSubSeeds;
    std::copy_n(this->m_lassoLevelsReqSeed, 3, this->m_lassoLevelsSeed);
    if (!this->lassoLevelsUsable()) {
        // The seeds or λv moved on while we waited — this field describes a state
        // the user has left behind. Fetch the current one instead of showing it.
        // Note this is deliberately NOT gated on `pending`: a queued Reach change
        // is answered by thresholding the field we just received, and refetching
        // for it would throw away the whole point of caching the field.
        this->requestLassoSelection();
        return;
    }
    if (this->showLassoSelectionFromLevels(int(std::lround(this->m_lassoReach))) == LassoLevels::NoCache) {
        this->statusBar()->showMessage(
                u"Kinematic Lasso: nothing selected. Click brighter emission."_s, 3000);
    }
}

void vtkWindowCube::refreshLassoChannelProfile()
{
    const int w = this->m_lassoMaskDims[0], h = this->m_lassoMaskDims[1], d = this->m_lassoMaskDims[2];
    const qsizetype plane = qsizetype(w) * h;
    const bool have = w > 0 && h > 0 && d > 0
            && this->m_lassoMaskBytes.size() == plane * d * qsizetype(sizeof(float));
    QVector<double> channel, pixels;
    long long total = 0;
    int first = -1, last = -1;
    if (have) {
        const auto *m = reinterpret_cast<const float *>(this->m_lassoMaskBytes.constData());
        for (int z = 0; z < d; ++z) {
            long long n = 0;
            const float *p = m + qsizetype(z) * plane;
            for (qsizetype k = 0; k < plane; ++k)
                n += p[k] > 0.5f ? 1 : 0;
            const int cube = this->m_lassoMaskOrigin[2] + z;   // 0-based channel of the cube
            channel.append(cube + 1);                          // shown from 1
            pixels.append(double(n));
            total += n;
            if (n > 0) {
                if (first < 0)
                    first = cube;
                last = cube;
            }
        }
    }
    if (this->m_lassoCountLabel)
        this->m_lassoCountLabel->setText(have ? u"%1 voxels selected"_s.arg(total) : u"-"_s);
    if (this->m_lassoProfilePlot) {
        this->m_lassoProfilePlot->graph(0)->setData(channel, pixels, /*alreadySorted=*/true);
        this->m_lassoProfilePlot->rescaleAxes();
        this->m_lassoProfilePlot->yAxis->setRangeLower(0.0);
        this->m_lassoProfilePlot->replot();
    }
    if (this->m_lassoExtentLabel) {
        QString text;
        if (first >= 0) {
            text = u"Channels %1–%2"_s.arg(first + 1).arg(last + 1);
            // The physical extent only where the axis has one: otherwise the
            // formatter falls back to the 0-based index, a second numbering.
            const auto descriptor = this->spectralAxisDescriptor();
            if (descriptor.kind != SpectralAxisKind::Channel && descriptor.physical)
                text += u" (%1 … %2)"_s.arg(this->formatSpectralAxisValue(first),
                                             this->formatSpectralAxisValue(last));
        }
        this->m_lassoExtentLabel->setText(text);
    }
}

void vtkWindowCube::presentLassoSelection(const RemoteKinematicSelectResult &r)
{
    // Keep the EXACT ROI mask (full-res voxel coords) so Apply sends what's shown
    // and the 2-D channel overlay can slice it per channel.
    this->m_lassoMaskBytes = r.data;
    this->m_lassoMaskGrow = r.grow;
    this->m_lassoMaskNoiseWhere = r.noiseWhere;
    this->m_lassoMaskTrimBox = r.trimBox;   // said by the caller's completion message
    this->m_lassoMaskShared = r.shared;     // made here, or received from the headset (#188)
    if (!r.shared.received)
        this->noteLocalShareSelection();    // a local selection replaced what the hub's link showed
    this->refreshShowInHeadset();
    this->refreshKinematicFitAvailability();
    this->m_lassoMaskOrigin[0] = r.originX;
    this->m_lassoMaskOrigin[1] = r.originY;
    this->m_lassoMaskOrigin[2] = r.originZ;
    this->m_lassoMaskDims[0] = r.roiWidth;
    this->m_lassoMaskDims[1] = r.roiHeight;
    this->m_lassoMaskDims[2] = r.roiDepth;
    this->updateLassoMaskOverlay(true);
    this->refreshLassoChannelProfile();

    // Store the DISPLAY geometry for the ROI mask so the isosurface can be rebuilt
    // after 2-D edits. ROI display: world == full-res voxels → origin = selection
    // voxel, spacing 1. Preview/full: world == display voxels → origin = selection·s,
    // spacing s = (displayDim-1)/(fullDim-1) (same convention as the kinematic model).
    if (!this->updateLassoDisplayPlacement()) {
        qWarning().noquote()
                << "[lasso] no cube display image - selection kept, 3-D surface deferred";
        return;
    }
    this->rebuildLassoIsosurface(true);
}

bool vtkWindowCube::updateLassoDisplayPlacement()
{
    // Place the full-res mask against the display that is on screen NOW. Any swap
    // — preview→full-res, or a new ROI load — changes the mapping, so this is
    // recomputed both when a selection is presented and when the display changes
    // underneath one that is already shown. Without a current display image there
    // is no authoritative placement: report that rather than reusing the last
    // geometry, which would draw the surface in the wrong place.
    auto *dispImg = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!dispImg) {
        return false;
    }
    // ROI display: world == full-res voxels → origin = selection voxel, spacing 1.
    // Preview: world == its own samples → cube voxel c sits at
    // cubeToDisplay(c) = (c - offset) / stride, so the mask's voxels are
    // 1 / stride apart from cubeToDisplay(its origin) (#320).
    const double spacing = 1.0 / this->m_displaySampling.scale;
    for (int a = 0; a < 3; ++a) {
        this->m_lassoDispOrigin[a] = this->cubeToDisplay(this->m_lassoMaskOrigin[a]);
        this->m_lassoDispSpacing[a] = spacing;
    }
    return true;
}

void vtkWindowCube::refreshLassoAfterDisplaySwap()
{
    // The cube on screen was replaced. The mask bytes are in full-res voxels and
    // stay valid (2-D hand refinements included, which is why this re-places the
    // EXISTING mask instead of re-thresholding the level field), but the mapping
    // from those voxels to world coordinates has changed.
    if (this->m_lassoMaskBytes.isEmpty()) {
        return;
    }
    if (!this->updateLassoDisplayPlacement()) {
        return;
    }
    // render=false throughout: the caller swaps the cube and then defers the first
    // Render() by a tick precisely because that render carries the GPU volume
    // upload. Painting here would pull that stall forward and undo the deferral;
    // the corrected placement is picked up by the deferred render instead.
    this->rebuildLassoIsosurface(false);
    this->updateLassoMaskOverlay(false);
    // The yellow seed marker was placed in the OLD display's world coordinates.
    // The seed itself is a full-res voxel, so re-derive its world position with
    // the mapping we just recomputed (spacing 1 on a ROI display, the preview
    // scale otherwise) rather than leaving it behind where the click landed.
    if (this->m_lassoHasSeed && this->m_lassoSeedActor) {
        double world[3];
        this->lassoSeedWorld(world);
        this->placeLassoSeedMarker(world, /*render=*/false);
    }
}

void vtkWindowCube::setLassoApplyEnabled(bool on)
{
    if (this->m_lassoIsolateBtn) this->m_lassoIsolateBtn->setEnabled(on);
    if (this->m_lassoRemoveBtn)  this->m_lassoRemoveBtn->setEnabled(on);
    if (this->m_lassoEditToggle) this->m_lassoEditToggle->setEnabled(on);
}

void vtkWindowCube::ensureLassoPanel()
{
    if (this->m_lassoSettings) {
        return;
    }
    // The body is parented to the window, not to its host: the Inspector parks and
    // re-adopts tool settings as the user switches tools, so the window has to be
    // the thing that keeps it alive.
    auto *body = new QWidget(this);
    auto *outer = new QVBoxLayout(body);
    outer->setContentsMargins(12, 10, 12, 10);
    outer->setSpacing(8);

    auto *intro = new QLabel(
            u"Refine the selection: <b>Reach</b> grows it into the faint outskirts; "
            u"<b>Velocity coupling</b> follows the source further along velocity "
            u"(the kinematic knob). Double-click a source to select a different one."_s, body);
    intro->setWordWrap(true);
    outer->addWidget(intro);

    auto *form = new QFormLayout();
    form->setSpacing(6);
    // macOS defaults to FieldsStayAtSizeHint, which pins each field to its hint
    // and clips the slider row (and its value label) in the narrow Parameters tab.
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::DontWrapRows);

    // Reach: slider 1..64 → reach value. The upper bound comes from the two-cube
    // validation: on a large, low-surface-brightness source the best Dice sat at
    // 32 and useful budgets ran past 40, which the old cap could not express.
    // It doubles as the level field's reach_max, so the whole range is scrubbable
    // from one grow.
    m_lassoReachSlider = new QSlider(Qt::Horizontal, body);
    m_lassoReachSlider->setRange(1, 64);
    m_lassoReachSlider->setValue(std::clamp(int(std::lround(m_lassoReach)), 1, 64));
    m_lassoReachValue = new QLabel(QString::number(m_lassoReach, 'f', 0), body);
    // Reserve the widest value the slider can show, so the number is never clipped
    // by the slider taking the whole row.
    m_lassoReachValue->setMinimumWidth(m_lassoReachValue->fontMetrics().horizontalAdvance(u"000"_s));
    m_lassoReachValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_lassoReachSlider->setMinimumWidth(70);
    auto *reachRow = new QWidget(body);
    auto *reachLay = new QHBoxLayout(reachRow);
    reachLay->setContentsMargins(0, 0, 0, 0);
    reachLay->addWidget(m_lassoReachSlider, 1);
    reachLay->addWidget(m_lassoReachValue);
    form->addRow(u"Reach"_s, reachRow);

    // Velocity coupling λ_v: slider 10..500 → λ_v = value/100 (0.1 .. 5.0).
    m_lassoLambdaSlider = new QSlider(Qt::Horizontal, body);
    m_lassoLambdaSlider->setRange(10, 500);
    m_lassoLambdaSlider->setValue(std::clamp(int(std::lround(m_lassoLambdaV * 100.0)), 10, 500));
    m_lassoLambdaValue = new QLabel(QString::number(m_lassoLambdaV, 'f', 2), body);
    m_lassoLambdaValue->setMinimumWidth(m_lassoLambdaValue->fontMetrics().horizontalAdvance(u"0.00"_s));
    m_lassoLambdaValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_lassoLambdaSlider->setMinimumWidth(70);
    auto *lamRow = new QWidget(body);
    auto *lamLay = new QHBoxLayout(lamRow);
    lamLay->setContentsMargins(0, 0, 0, 0);
    lamLay->addWidget(m_lassoLambdaSlider, 1);
    lamLay->addWidget(m_lassoLambdaValue);
    form->addRow(u"Velocity coupling"_s, lamRow);

    // Threshold nσ: slider 10..50 → 1.0σ .. 5.0σ. The component the selection grows
    // in is the emission above it; lowering it reaches a source's faint envelope.
    m_lassoSigmaSlider = new QSlider(Qt::Horizontal, body);
    m_lassoSigmaSlider->setRange(10, 50);
    m_lassoSigmaSlider->setValue(std::clamp(int(std::lround(m_lassoNSigma * 10.0)), 10, 50));
    m_lassoSigmaSlider->setMinimumWidth(70);
    m_lassoSigmaSlider->setToolTip(
            u"Detection threshold: the selection grows inside the emission above this many σ "
            u"(noise from the cube). Lower it to reach the faint envelope of a source; the "
            u"default 2.5σ keeps the selection on the object."_s);
    m_lassoSigmaValue = new QLabel(u"%1σ"_s.arg(m_lassoNSigma, 0, 'f', 1), body);
    m_lassoSigmaValue->setMinimumWidth(m_lassoSigmaValue->fontMetrics().horizontalAdvance(u"0.0σ"_s));
    m_lassoSigmaValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto *sigRow = new QWidget(body);
    auto *sigLay = new QHBoxLayout(sigRow);
    sigLay->setContentsMargins(0, 0, 0, 0);
    sigLay->addWidget(m_lassoSigmaSlider, 1);
    sigLay->addWidget(m_lassoSigmaValue);
    form->addRow(u"Threshold"_s, sigRow);

    // Smooth-before-threshold: per object, off by default.
    m_lassoSmoothCombo = new QComboBox(body);
    m_lassoSmoothCombo->addItem(u"Off"_s);
    m_lassoSmoothCombo->addItem(u"Light (1, 3, 3)"_s);
    m_lassoSmoothCombo->addItem(u"Medium (2, 4, 4)"_s);
    m_lassoSmoothCombo->addItem(u"Strong (2, 6, 6)"_s);
    m_lassoSmoothCombo->setCurrentIndex(std::clamp(m_lassoSmoothPreset, 0, 3));
    m_lassoSmoothCombo->setToolTip(
            u"Smooth the data before thresholding (Gaussian σ in voxels: velocity, y, x). "
            u"The selection reaches a large source's faint envelope, as a source finder "
            u"does; measurements stay on the raw cube. Off by default: on compact, crowded "
            u"sources it bleeds into the neighbours."_s);
    form->addRow(u"Smoothing"_s, m_lassoSmoothCombo);
    // Which σ the threshold counts in: the session's noise estimate when there is
    // one (Tools › Estimate Noise), else the cube's own robust σ.
    m_lassoNoiseLabel = new QLabel(body);
    m_lassoNoiseLabel->setWordWrap(true);
    m_lassoNoiseLabel->setStyleSheet(ToolDialogStyle::helperCss());
    // A full-width row: in the field column a wrapped label is given one line's
    // height by the form and its text is cut.
    form->addRow(m_lassoNoiseLabel);
    outer->addLayout(form);
    this->refreshLassoNoiseLabel();

    m_lassoCountLabel = new QLabel(u"-"_s, body);
    // The result of the click — the number Figure 3 of the paper quotes — so it must
    // be readable: palette(mid) put it at near-white on white.
    m_lassoCountLabel->setStyleSheet(
            QStringLiteral("color: %1; font-weight: 600;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurface())));
    outer->addWidget(m_lassoCountLabel);

    m_lassoProfilePlot = new QCustomPlot(body);
    m_lassoProfilePlot->setMinimumHeight(110);
    m_lassoProfilePlot->setMaximumHeight(140);
    m_lassoProfilePlot->setBackground(QColor(QString::fromLatin1(VisivoTheme::kSurface())));
    m_lassoProfilePlot->addGraph();
    m_lassoProfilePlot->graph(0)->setPen(QPen(QColor(QString::fromLatin1(VisivoTheme::kPrimary())), 1.5));
    m_lassoProfilePlot->graph(0)->setLineStyle(QCPGraph::lsStepCenter);
    m_lassoProfilePlot->xAxis->setLabel(u"channel"_s);
    m_lassoProfilePlot->yAxis->setLabel(u"pixels"_s);
    for (QCPAxis *axis : { m_lassoProfilePlot->xAxis, m_lassoProfilePlot->yAxis }) {
        QFont f = axis->labelFont();
        f.setPointSizeF(f.pointSizeF() * 0.85);
        axis->setLabelFont(f);
        axis->setTickLabelFont(f);
    }
    m_lassoProfilePlot->setToolTip(u"Selected pixels in each channel: how far in velocity the "
                                   u"selection reaches (Velocity coupling changes this)."_s);
    outer->addWidget(m_lassoProfilePlot);
    m_lassoExtentLabel = new QLabel(body);
    m_lassoExtentLabel->setWordWrap(true);
    m_lassoExtentLabel->setStyleSheet(ToolDialogStyle::helperCss());
    outer->addWidget(m_lassoExtentLabel);

    auto *hint = new QLabel(
            u"<i>One double-click grabs the whole connected source. "
            u"⇧-double-click adds a separate source, ⌥-double-click carves a region out.</i>"_s, body);
    hint->setWordWrap(true);
    outer->addWidget(hint);

    // Apply: turn the selection into a new masked cube.
    auto *applyRow = new QWidget(body);
    auto *applyLay = new QVBoxLayout(applyRow);
    applyLay->setContentsMargins(0, 0, 0, 0);
    auto *isolateBtn = new QPushButton(u"Isolate → new cube"_s, applyRow);
    isolateBtn->setToolTip(u"Blank everything OUTSIDE the selection."_s);
    auto *removeBtn = new QPushButton(u"Remove → new cube"_s, applyRow);
    removeBtn->setToolTip(u"Blank everything INSIDE the selection."_s);
    applyLay->addWidget(isolateBtn);
    applyLay->addWidget(removeBtn);
    outer->addWidget(applyRow);
    this->m_lassoIsolateBtn = isolateBtn;
    this->m_lassoRemoveBtn = removeBtn;
    this->addLassoShareControls(body, outer);   // Show in VR Headset (issue #188)
    // Only meaningful once a selection is on screen; a running grow disables them
    // so Apply can never act on a stale (superseded) isosurface.
    const bool ready = this->m_lassoHasSeed && !this->m_lassoSelectWatcher.isRunning();
    isolateBtn->setEnabled(ready);
    removeBtn->setEnabled(ready);

    // Phase 2 — refine the mask by drawing polygons on the 2-D channel map.
    auto *editToggle = new QPushButton(u"Refine on 2-D map…"_s, body);
    editToggle->setCheckable(true);
    editToggle->setToolTip(u"Draw a polygon on the 2-D channel map to add/subtract "
                           u"selection pixels on the current channel."_s);
    outer->addWidget(editToggle);
    auto *modeRow = new QWidget(body);
    auto *modeLay = new QHBoxLayout(modeRow);   // Add/Subtract are short enough to pair
    modeLay->setContentsMargins(0, 0, 0, 0);
    auto *addBtn = new QPushButton(u"Add"_s, modeRow);
    addBtn->setCheckable(true);
    addBtn->setChecked(true);
    auto *subBtn = new QPushButton(u"Subtract"_s, modeRow);
    subBtn->setCheckable(true);
    modeLay->addWidget(addBtn);
    modeLay->addWidget(subBtn);
    outer->addWidget(modeRow);
    modeRow->setEnabled(false);
    editToggle->setEnabled(this->m_lassoHasSeed);
    this->m_lassoEditToggle = editToggle;
    this->m_lassoEditAddBtn = addBtn;
    this->m_lassoEditSubBtn = subBtn;
    QObject::connect(editToggle, &QPushButton::toggled, this, [this, modeRow](bool on) {
        modeRow->setEnabled(on);
        this->setLassoEditActive(on);
    });
    const auto setEditMode = [this](bool add) {
        this->m_lassoEditAdd = add;
        if (this->m_lassoEditAddBtn) this->m_lassoEditAddBtn->setChecked(add);
        if (this->m_lassoEditSubBtn) this->m_lassoEditSubBtn->setChecked(!add);
        if (this->m_lassoEditActive) this->setLassoEditActive(true);   // refresh the status hint
    };
    QObject::connect(addBtn, &QPushButton::clicked, this, [setEditMode]() { setEditMode(true); });
    QObject::connect(subBtn, &QPushButton::clicked, this, [setEditMode]() { setEditMode(false); });

    auto *clearBtn = new QPushButton(u"Clear selection"_s, body);
    outer->addWidget(clearBtn);
    outer->addStretch(1);

    QObject::connect(isolateBtn, &QPushButton::clicked, this,
                     [this]() { this->applyLassoMask(u"blank_outside"_s); });
    QObject::connect(removeBtn, &QPushButton::clicked, this,
                     [this]() { this->applyLassoMask(u"blank_inside"_s); });

    // Live re-grow on slider release (label updates live on move).
    QObject::connect(m_lassoReachSlider, &QSlider::valueChanged, this, [this](int v) {
        this->m_lassoReach = double(v);
        if (this->m_lassoReachValue) this->m_lassoReachValue->setText(QString::number(v));
        // Instant: Reach only picks a level set of the cached geodesic field, so
        // the surface follows the drag with no backend call. When there is no
        // usable field yet the release handler below does a grow instead.
        this->showLassoSelectionFromLevels(v);
    });
    QObject::connect(m_lassoReachSlider, &QSlider::sliderReleased, this, [this]() {
        // Only a MISSING field falls back to the network; an empty selection is a
        // real answer and has already been shown.
        if (this->showLassoSelectionFromLevels(int(std::lround(this->m_lassoReach)))
            == LassoLevels::NoCache) {
            this->requestLassoSelection();
        }
    });
    QObject::connect(m_lassoLambdaSlider, &QSlider::valueChanged, this, [this](int v) {
        this->m_lassoLambdaV = double(v) / 100.0;
        this->m_lassoLevels = {};   // λv changes the cost function → field is stale
        if (this->m_lassoLambdaValue)
            this->m_lassoLambdaValue->setText(QString::number(this->m_lassoLambdaV, 'f', 2));
    });
    QObject::connect(m_lassoLambdaSlider, &QSlider::sliderReleased, this,
                     [this]() { this->requestLassoSelection(); });
    QObject::connect(m_lassoSigmaSlider, &QSlider::valueChanged, this, [this](int v) {
        this->m_lassoNSigma = double(v) / 10.0;
        this->m_lassoLevels = {};   // the threshold defines the component → field is stale
        if (this->m_lassoSigmaValue)
            this->m_lassoSigmaValue->setText(u"%1σ"_s.arg(this->m_lassoNSigma, 0, 'f', 1));
    });
    QObject::connect(m_lassoSigmaSlider, &QSlider::sliderReleased, this,
                     [this]() { this->requestLassoSelection(); });
    QObject::connect(m_lassoSmoothCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        this->m_lassoSmoothPreset = std::clamp(i, 0, 3);
        this->m_lassoLevels = {};
        this->requestLassoSelection();
    });
    QObject::connect(clearBtn, &QPushButton::clicked, this,
                     [this]() { this->clearKinematicLassoSelection(); });

    this->m_lassoSettings = body;
    if (!this->lassoInspectorPanel()) {
        // No workspace chrome (a bare cube window): keep the old dock so the tool
        // is still usable rather than silently losing its controls.
        auto *dock = new QDockWidget(u"Kinematic Lasso"_s, this);
        dock->setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);
        dock->setWidget(body);
        this->addDockWidget(Qt::RightDockWidgetArea, dock);
        this->m_lassoPanel = dock;
    }
}

void vtkWindowCube::refreshLassoNoiseLabel()
{
    if (!m_lassoNoiseLabel)
        return;
    m_lassoNoiseLabel->setText(
            m_noiseSigma > 0.0
                    ? u"Noise σ %1, from Estimate Noise (%2)"_s.arg(m_noiseSigma, 0, 'g', 4).arg(m_noiseWhere)
                    : u"Noise σ: robust, over the whole cube - Tools › Estimate Noise sets it "
                      u"from a line-free region"_s);
}

InspectorPanel *vtkWindowCube::lassoInspectorPanel() const
{
    return this->m_workspaceChrome ? this->m_workspaceChrome->inspectorPanel() : nullptr;
}

void vtkWindowCube::claimToolSettings(const QString &toolName, QWidget *settings, bool reveal)
{
    if (!settings)
        return;
    releaseToolSettings(toolName);   // no duplicate entries
    m_activeToolSettings.append({ toolName, QPointer<QWidget>(settings) });
    refreshToolSettingsPanel(reveal);
}

bool vtkWindowCube::toolSettingsClaimed(const QString &toolName) const
{
    for (const auto &entry : m_activeToolSettings)
        if (entry.first == toolName && entry.second)
            return true;
    return false;
}

void vtkWindowCube::releaseToolSettings(const QString &toolName)
{
    for (int i = m_activeToolSettings.size() - 1; i >= 0; --i)
        if (m_activeToolSettings.at(i).first == toolName)
            m_activeToolSettings.removeAt(i);
}

void vtkWindowCube::refreshToolSettingsPanel(bool reveal)
{
    auto *panel = this->lassoInspectorPanel();
    if (!panel)
        return;
    while (!m_activeToolSettings.isEmpty() && !m_activeToolSettings.last().second)
        m_activeToolSettings.removeLast();
    if (m_activeToolSettings.isEmpty()) {
        panel->clearToolSettings();
        return;
    }
    const auto &entry = m_activeToolSettings.last();
    // Re-mounting the block already shown would park and re-show it, which can
    // cost a slider its keyboard focus mid-drag — so only mount when it changes.
    if (panel->activeToolSettings() != entry.first)
        panel->setToolSettings(entry.first, entry.second);
    if (reveal)
        this->m_workspaceChrome->revealParametersTab();
}

void vtkWindowCube::showLassoPanel(bool reveal)
{
    if (!this->m_lassoSettings) {
        return;
    }
    // Live tool controls belong in the Inspector's Parameters tab (the convention
    // Contours and the image tools already follow) — not in a dock of their own
    // stacked under the Inspector, where they only look like part of Analysis.
    if (auto *panel = this->lassoInspectorPanel()) {
        // A background grow finishing must not yank the tab away from a tool
        // the user has since switched to: only an explicit arm/select does.
        if (!reveal)
            return;
        this->claimToolSettings(u"Kinematic Lasso"_s, this->m_lassoSettings);
        return;
    }
    if (this->m_lassoPanel) {
        this->m_lassoPanel->show();
        if (reveal) this->m_lassoPanel->raise();
    }
}

void vtkWindowCube::hideLassoPanel()
{
    if (this->lassoInspectorPanel()) {
        // Off the stack; whatever tool is still on underneath comes back.
        this->releaseToolSettings(u"Kinematic Lasso"_s);
        this->refreshToolSettingsPanel(/*reveal=*/false);
        return;
    }
    if (this->m_lassoPanel) {
        this->m_lassoPanel->hide();
    }
}

void vtkWindowCube::updateLassoMaskOverlay(bool render)
{
    // Draw the selection's outline on the 2-D channel map for the CURRENT channel,
    // so you can see (and, in phase 2, refine) which pixels are selected slice by
    // slice. Mirrors the kinematic 2-D contour: extract the ROI mask's XY plane for
    // this channel at full-res slice geometry (origin 0, spacing 1), placed at the
    // mask's (ox,oy) offset, contour at 0.5.
    auto *ren = this->sliceWin ? this->sliceWin->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!ren)
        return;
    if (this->m_lassoMask2dActor) {
        ren->RemoveActor(this->m_lassoMask2dActor);
        this->m_lassoMask2dActor = nullptr;
    }
    const int mw = this->m_lassoMaskDims[0], mh = this->m_lassoMaskDims[1], md = this->m_lassoMaskDims[2];
    if (!this->m_lassoMaskBytes.isEmpty() && mw > 0 && mh > 0 && md > 0) {
        const int ox = this->m_lassoMaskOrigin[0], oy = this->m_lassoMaskOrigin[1];
        const int oz = this->m_lassoMaskOrigin[2];
        const int ch = ui->spinSlice ? ui->spinSlice->value() - 1 : 0;   // 1-based UI → full-res z
        const int localZ = ch - oz;
        const qint64 planeCount = qint64(mw) * mh;
        const qint64 need = planeCount * md;
        if (localZ >= 0 && localZ < md
            && this->m_lassoMaskBytes.size() >= need * qint64(sizeof(float))) {
            auto plane = vtkSmartPointer<vtkImageData>::New();
            plane->SetExtent(ox, ox + mw - 1, oy, oy + mh - 1, 0, 0);
            plane->SetOrigin(0., 0., 0.);
            plane->SetSpacing(1., 1., 1.);
            auto ps = vtkSmartPointer<vtkFloatArray>::New();
            ps->SetNumberOfComponents(1);
            ps->SetNumberOfTuples(planeCount);
            const float *src = reinterpret_cast<const float *>(this->m_lassoMaskBytes.constData())
                    + qint64(localZ) * planeCount;
            std::memcpy(ps->GetVoidPointer(0), src,
                        sizeof(float) * static_cast<std::size_t>(planeCount));
            plane->GetPointData()->SetScalars(ps);

            auto contour = vtkSmartPointer<vtkContourFilter>::New();
            contour->SetInputData(plane);
            contour->SetValue(0, 0.5);           // boundary of the binary mask
            contour->Update();

            auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            mapper->SetInputConnection(contour->GetOutputPort());
            mapper->ScalarVisibilityOff();
            auto actor = vtkSmartPointer<vtkActor>::New();
            actor->SetMapper(mapper);
            actor->GetProperty()->SetColor(0.35, 1.0, 0.55);   // green — matches the 3-D isosurface
            actor->GetProperty()->SetLineWidth(2.0);
            actor->GetProperty()->LightingOff();
            actor->SetPosition(0., 0., 0.5);     // nudge in front of the image slice
            actor->PickableOff();
            ren->AddActor(actor);
            this->m_lassoMask2dActor = actor;
            ren->ResetCameraClippingRange();
        }
    }
    if (render && this->sliceWin)
        this->sliceWin->Render();
}

void vtkWindowCube::rebuildLassoIsosurface(bool render)
{
    auto *renderer = ui->vtkCube && ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!renderer)
        return;
    const int mw = this->m_lassoMaskDims[0], mh = this->m_lassoMaskDims[1], md = this->m_lassoMaskDims[2];
    if (this->m_lassoMaskBytes.isEmpty() || mw <= 0 || mh <= 0 || md <= 0) {
        if (this->m_lassoActor) { renderer->RemoveActor(this->m_lassoActor); this->m_lassoActor = nullptr; }
        this->m_lassoImage = nullptr;
        this->m_lassoSurfaceShown = false;
        this->updateLassoSeedMarkerVisibility(/*render=*/false);   // nothing selected → the marker is the only feedback
        if (render && ui->vtkCube->renderWindow()) ui->vtkCube->renderWindow()->Render();
        return;
    }
    auto img = vtkSmartPointer<vtkImageData>::New();
    img->SetDimensions(mw, mh, md);
    img->SetOrigin(this->m_lassoDispOrigin);
    img->SetSpacing(this->m_lassoDispSpacing);
    auto scalars = vtkSmartPointer<vtkFloatArray>::New();
    scalars->SetNumberOfComponents(1);
    scalars->SetNumberOfTuples(qint64(mw) * mh * md);
    std::memcpy(scalars->GetVoidPointer(0), this->m_lassoMaskBytes.constData(),
                static_cast<std::size_t>(this->m_lassoMaskBytes.size()));
    img->GetPointData()->SetScalars(scalars);

    auto contour = vtkSmartPointer<vtkFlyingEdges3D>::New();
    contour->SetInputData(img);
    contour->SetValue(0, 0.5);          // binary 0/1 mask → surface at 0.5
    contour->ComputeNormalsOn();
    contour->Update();
    this->m_lassoSurfaceShown = contour->GetOutput() && contour->GetOutput()->GetNumberOfCells() > 0;
    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputConnection(contour->GetOutputPort());
    mapper->ScalarVisibilityOff();
    auto actor = vtkSmartPointer<vtkActor>::New();
    actor->SetMapper(mapper);
    actor->GetProperty()->SetColor(0.20, 0.95, 0.35);   // green — the selection
    actor->GetProperty()->SetOpacity(0.55);
    actor->PickableOff();
    if (this->m_lassoActor)
        renderer->RemoveActor(this->m_lassoActor);
    this->m_lassoActor = actor;
    this->m_lassoImage = img;
    renderer->AddActor(actor);
    // The surface just changed size (first grow, or a Reach scrub): re-place the
    // seed marker so it is re-scaled against the selection it now sits in — and
    // so it hides itself now that there is a surface to look at instead.
    if (this->m_lassoHasSeed && this->m_lassoSeedActor) {
        double world[3];
        this->lassoSeedWorld(world);
        this->placeLassoSeedMarker(world, /*render=*/false);
    } else {
        this->updateLassoSeedMarkerVisibility(/*render=*/false);
    }
    if (render && ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

void vtkWindowCube::lassoSeedWorld(double out[3]) const
{
    // The marked seed is a full-res voxel (z,y,x); the display it is drawn on may
    // be a preview, so it maps through the display's sampling, as the mask does.
    out[0] = this->cubeToDisplay(this->m_lassoMarkerSeed[2]);
    out[1] = this->cubeToDisplay(this->m_lassoMarkerSeed[1]);
    out[2] = this->cubeToDisplay(this->m_lassoMarkerSeed[0]);
}

// ── Phase 2: draw a polygon on the 2-D channel map to add/subtract mask pixels ──
void vtkWindowCube::setLassoEditActive(bool on)
{
    if (on) {
        // Editing is slice-only (the mapping + overlay are the channel map). Refuse
        // if the 2-D view is showing a moment map, so observers never land on the
        // wrong (moment) interactor.
        if (!this->viewingSlice()) {
            this->statusBar()->showMessage(
                    u"Mask edit: switch the 2-D view to the channel map first."_s, 3500);
            if (this->m_lassoEditToggle) {
                QSignalBlocker b(this->m_lassoEditToggle);
                this->m_lassoEditToggle->setChecked(false);
            }
            this->m_lassoEditActive = false;
            return;
        }
        auto *iren = ui->vtkImage && this->active2dWin()
                ? this->active2dWin()->GetInteractor() : nullptr;
        if (!iren) {
            this->m_lassoEditActive = false;
            return;
        }
        this->m_lassoEditActive = true;
        this->m_lassoEditIren = iren;
        // Peer 2-D tools share this interactor's permanent observers; those callbacks
        // early-return while m_lassoEditActive so a click doesn't also toggle the probe
        // or drop a PV / region vertex.
        // Neutralise the default window/level image style while drawing (a tiny
        // press-drag would otherwise change brightness) — set it on THIS interactor
        // directly so the restore later hits the same one regardless of view swaps.
        {
            vtkNew<vtkInteractorStyleUser> userStyle;
            iren->SetInteractorStyle(userStyle);
        }
        if (!this->m_lassoEditClickTag)
            this->m_lassoEditClickTag = iren->AddObserver(
                    vtkCommand::LeftButtonPressEvent, this, &vtkWindowCube::onLassoEditClick, 2.0);
        if (!this->m_lassoEditMoveTag)
            this->m_lassoEditMoveTag = iren->AddObserver(
                    vtkCommand::MouseMoveEvent, this, &vtkWindowCube::onLassoEditMove, 2.0);
        if (!this->m_lassoEditRightTag)
            this->m_lassoEditRightTag = iren->AddObserver(
                    vtkCommand::RightButtonPressEvent, this, &vtkWindowCube::commitLassoEditPolygon, 2.0);
        if (ui->vtkImage) if (auto *w2d = this->active2dWidget()) w2d->setCursor(Qt::CrossCursor);
        this->statusBar()->showMessage(
                u"Mask edit: click points on the channel map; right-click (or click the first point) "
                u"to close and %1."_s.arg(this->m_lassoEditAdd ? u"ADD"_s : u"SUBTRACT"_s), 0);
    } else {
        this->m_lassoEditActive = false;
        // Remove observers from the EXACT interactor we added them to (ui->vtkImage
        // may since have swapped to the moment window).
        auto *iren = this->m_lassoEditIren.GetPointer();
        if (iren) {
            if (this->m_lassoEditClickTag) { iren->RemoveObserver(this->m_lassoEditClickTag); this->m_lassoEditClickTag = 0; }
            if (this->m_lassoEditMoveTag)  { iren->RemoveObserver(this->m_lassoEditMoveTag);  this->m_lassoEditMoveTag = 0; }
            if (this->m_lassoEditRightTag) { iren->RemoveObserver(this->m_lassoEditRightTag); this->m_lassoEditRightTag = 0; }
            // Restore the default window/level style on the SAME interactor, even if
            // the 2-D view has since swapped to the moment window.
            vtkNew<vtkInteractorStyleImage> imgStyle;
            iren->SetInteractorStyle(imgStyle);
        }
        this->m_lassoEditClickTag = this->m_lassoEditMoveTag = this->m_lassoEditRightTag = 0;
        this->m_lassoEditIren = nullptr;
        if (ui->vtkImage) if (auto *w2d = this->active2dWidget()) w2d->setCursor(Qt::ArrowCursor);
        this->m_lassoEditVerts.clear();
        this->refreshLassoEditPreview();
        this->statusBar()->clearMessage();
    }
}

bool vtkWindowCube::mapDisplayToFullVoxel(int dx, int dy, int &outX, int &outY) const
{
    auto *renderer = ui->vtkImage && this->active2dWin()
            ? this->active2dWin()->GetRenderers()->GetFirstRenderer() : nullptr;
    auto *imageData = vtkImageData::SafeDownCast(
            this->remoteSliceDisplaySource->GetOutputDataObject(0));
    if (!renderer || !imageData)
        return false;
    this->coordinate->SetValue(dx, dy);
    const double *w = this->coordinate->GetComputedWorldValue(renderer);
    if (!w)
        return false;
    // The slice's samples keep the plane's frame, a wide channel every stride pixels (issue
    // #381): the world point is the full-resolution voxel, not a sample index.
    outX = int(std::lround(w[0]));
    outY = int(std::lround(w[1]));
    return true;
}

void vtkWindowCube::onLassoEditClick()
{
    if (!this->m_lassoEditActive)
        return;
    auto *iren = ui->vtkImage && this->active2dWin()
            ? this->active2dWin()->GetInteractor() : nullptr;
    if (!iren)
        return;
    int pos[2];
    iren->GetEventPosition(pos);
    int vx = 0, vy = 0;
    if (!this->mapDisplayToFullVoxel(pos[0], pos[1], vx, vy))
        return;
    // Click near the first point → close and commit.
    if (this->m_lassoEditVerts.size() >= 3) {
        const std::array<int, 2> &f = this->m_lassoEditVerts.front();
        if (std::abs(vx - f[0]) <= 3 && std::abs(vy - f[1]) <= 3) {
            this->commitLassoEditPolygon();
            return;
        }
    }
    this->m_lassoEditVerts.push_back({ vx, vy });
    this->refreshLassoEditPreview();
}

void vtkWindowCube::onLassoEditMove()
{
    if (!this->m_lassoEditActive || this->m_lassoEditVerts.empty())
        return;
    auto *iren = ui->vtkImage && this->active2dWin()
            ? this->active2dWin()->GetInteractor() : nullptr;
    if (!iren)
        return;
    int pos[2];
    iren->GetEventPosition(pos);
    int vx = 0, vy = 0;
    if (!this->mapDisplayToFullVoxel(pos[0], pos[1], vx, vy))
        return;
    // Rubber-band: draw the committed points plus a segment to the live cursor.
    std::vector<std::array<int, 2>> preview = this->m_lassoEditVerts;
    preview.push_back({ vx, vy });
    auto *ren = this->sliceWin ? this->sliceWin->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!ren)
        return;
    if (this->m_lassoEditPolyActor) {
        ren->RemoveActor(this->m_lassoEditPolyActor);
        this->m_lassoEditPolyActor = nullptr;
    }
    auto pts = vtkSmartPointer<vtkPoints>::New();
    for (const auto &p : preview)
        pts->InsertNextPoint(double(p[0]), double(p[1]), 0.6);
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    lines->InsertNextCell(vtkIdType(preview.size()));
    for (vtkIdType i = 0; i < vtkIdType(preview.size()); ++i)
        lines->InsertCellPoint(i);
    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(pts);
    pd->SetLines(lines);
    auto mp = vtkSmartPointer<vtkPolyDataMapper>::New();
    mp->SetInputData(pd);
    auto actor = vtkSmartPointer<vtkActor>::New();
    actor->SetMapper(mp);
    actor->GetProperty()->SetColor(this->m_lassoEditAdd ? 1.0 : 1.0,
                                   this->m_lassoEditAdd ? 0.85 : 0.4,
                                   this->m_lassoEditAdd ? 0.1 : 0.4);  // yellow=add, red=subtract
    actor->GetProperty()->SetLineWidth(1.5);
    actor->GetProperty()->LightingOff();
    actor->PickableOff();
    ren->AddActor(actor);
    this->m_lassoEditPolyActor = actor;
    if (this->sliceWin) this->sliceWin->Render();
}

void vtkWindowCube::refreshLassoEditPreview()
{
    auto *ren = this->sliceWin ? this->sliceWin->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!ren)
        return;
    if (this->m_lassoEditPolyActor) {
        ren->RemoveActor(this->m_lassoEditPolyActor);
        this->m_lassoEditPolyActor = nullptr;
    }
    if (this->m_lassoEditVerts.size() >= 2) {
        auto pts = vtkSmartPointer<vtkPoints>::New();
        for (const auto &p : this->m_lassoEditVerts)
            pts->InsertNextPoint(double(p[0]), double(p[1]), 0.6);
        auto lines = vtkSmartPointer<vtkCellArray>::New();
        lines->InsertNextCell(vtkIdType(this->m_lassoEditVerts.size()));
        for (vtkIdType i = 0; i < vtkIdType(this->m_lassoEditVerts.size()); ++i)
            lines->InsertCellPoint(i);
        auto pd = vtkSmartPointer<vtkPolyData>::New();
        pd->SetPoints(pts);
        pd->SetLines(lines);
        auto mp = vtkSmartPointer<vtkPolyDataMapper>::New();
        mp->SetInputData(pd);
        auto actor = vtkSmartPointer<vtkActor>::New();
        actor->SetMapper(mp);
        actor->GetProperty()->SetColor(this->m_lassoEditAdd ? 1.0 : 1.0,
                                       this->m_lassoEditAdd ? 0.85 : 0.4,
                                       this->m_lassoEditAdd ? 0.1 : 0.4);
        actor->GetProperty()->SetLineWidth(1.5);
        actor->GetProperty()->LightingOff();
        actor->PickableOff();
        ren->AddActor(actor);
        this->m_lassoEditPolyActor = actor;
    }
    if (this->sliceWin) this->sliceWin->Render();
}

void vtkWindowCube::commitLassoEditPolygon()
{
    if (!this->m_lassoEditActive)
        return;
    if (this->m_lassoEditVerts.size() < 3) {
        this->m_lassoEditVerts.clear();
        this->refreshLassoEditPreview();
        this->statusBar()->showMessage(u"Mask edit: need at least 3 points to close a polygon."_s, 2000);
        return;
    }
    const int mw = this->m_lassoMaskDims[0], mh = this->m_lassoMaskDims[1], md = this->m_lassoMaskDims[2];
    const int ox = this->m_lassoMaskOrigin[0], oy = this->m_lassoMaskOrigin[1], oz = this->m_lassoMaskOrigin[2];
    const int ch = ui->spinSlice ? ui->spinSlice->value() - 1 : 0;   // 1-based UI → full-res z
    const int lz = ch - oz;
    if (this->m_lassoMaskBytes.isEmpty() || mw <= 0 || mh <= 0 || md <= 0 || lz < 0 || lz >= md) {
        this->statusBar()->showMessage(
                u"Mask edit: this channel is outside the current selection extent (extend not yet supported)."_s,
                3500);
        this->m_lassoEditVerts.clear();
        this->refreshLassoEditPreview();
        return;
    }
    // Rasterize the polygon over the ROI-clamped bounding box at this channel.
    int px0 = std::numeric_limits<int>::max(), px1 = std::numeric_limits<int>::min();
    int py0 = std::numeric_limits<int>::max(), py1 = std::numeric_limits<int>::min();
    for (const auto &v : this->m_lassoEditVerts) {
        px0 = std::min(px0, v[0]); px1 = std::max(px1, v[0]);
        py0 = std::min(py0, v[1]); py1 = std::max(py1, v[1]);
    }
    px0 = std::max(px0, ox); px1 = std::min(px1, ox + mw - 1);
    py0 = std::max(py0, oy); py1 = std::min(py1, oy + mh - 1);
    float *mask = reinterpret_cast<float *>(this->m_lassoMaskBytes.data());
    const float val = this->m_lassoEditAdd ? 1.0f : 0.0f;
    qint64 changed = 0;
    for (int y = py0; y <= py1; ++y) {
        for (int x = px0; x <= px1; ++x) {
            if (CubeRegionGeom::pointInPolygon(this->m_lassoEditVerts, x, y)) {
                const qint64 idx = (qint64(lz) * mh + (y - oy)) * mw + (x - ox);
                if (mask[idx] != val) { mask[idx] = val; ++changed; }
            }
        }
    }
    this->m_lassoEditVerts.clear();
    this->refreshLassoEditPreview();
    if (changed > 0) {
        // The displayed mask is no longer the geodesic field's level set, so a
        // later Reach change would overwrite this work; flag it so that path can
        // say so rather than discarding it silently.
        this->m_lassoMaskHandEdited = true;
        this->rebuildLassoIsosurface(true);
        this->updateLassoMaskOverlay(true);
        this->refreshLassoChannelProfile();   // the count and the profile follow the edit
    }
    this->statusBar()->showMessage(
            u"Mask edit: %1 %2 voxels on channel %3."_s
                    .arg(this->m_lassoEditAdd ? u"added"_s : u"removed"_s)
                    .arg(changed).arg(ch + 1), 3000);
}

void vtkWindowCube::clearKinematicLassoSelection()
{
    // If a grow is in flight, discard its result so it doesn't re-add a selection
    // the user just cleared.
    if (this->m_lassoSelectWatcher.isRunning() || this->m_lassoLevelsWatcher.isRunning()) {
        this->m_lassoDiscardResult = true;
    }
    this->m_lassoPendingRegrow = false;
    this->m_lassoLevels = {};   // no selection → no field to scrub
    this->m_lassoMaskHandEdited = false;
    // Issue #188: whatever the hub holds is no longer shown here (the rule's
    // noteLocal: only a newer selection from the headset replaces the clear).
    this->m_lassoMaskShared = {};
    this->noteLocalShareSelection();
    auto *renderer = ui->vtkCube && ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr;
    if (renderer) {
        if (this->m_lassoActor)     renderer->RemoveActor(this->m_lassoActor);
        if (this->m_lassoSeedActor) renderer->RemoveActor(this->m_lassoSeedActor);
        if (ui->vtkCube->renderWindow()) ui->vtkCube->renderWindow()->Render();
    }
    this->m_lassoActor = nullptr;
    this->m_lassoImage = nullptr;
    this->m_lassoSurfaceShown = false;
    this->m_lassoSeedActor = nullptr;
    this->m_lassoHasSeed = false;
    this->m_lassoMarkerSeed = { 0, 0, 0 };
    this->m_lassoAddSeeds.clear();
    this->m_lassoSubSeeds.clear();
    this->m_lassoMaskBytes.clear();
    this->refreshShowInHeadset();   // nothing left to send
    this->refreshKinematicFitAvailability();
    if (this->m_lassoEditActive) this->setLassoEditActive(false);
    if (this->m_lassoEditToggle) {
        QSignalBlocker blk(this->m_lassoEditToggle);
        this->m_lassoEditToggle->setChecked(false);
    }
    this->updateLassoMaskOverlay(true);     // remove the 2-D outline
    this->setLassoApplyEnabled(false);
    // Nothing selected and nothing to pick with → give the Parameters tab back.
    if (!this->m_lassoActive) {
        this->hideLassoPanel();
    }
    this->refreshLassoChannelProfile();
    if (this->m_lassoCountLabel) this->m_lassoCountLabel->setText(u"-"_s);
    // Back to the start: re-arm the call-to-action so it's obvious a click is needed.
    if (this->m_lassoActive) this->showLassoHint(true);
}

void vtkWindowCube::applyLassoMask(const QString &mode)
{
    // A selection received from the VR headset has no seed here (the controls
    // must not regrow it) and is applied all the same (issue #188).
    if (visivo::lassoApplyGate(this->m_lassoHasSeed, this->m_lassoMaskBytes.isEmpty(),
                               this->m_lassoMaskShared)
        == visivo::LassoApplyGate::NoSeed) {
        this->statusBar()->showMessage(u"Kinematic Lasso: click a source first."_s, 3000);
        return;
    }
    // Never apply while a grow is still computing (or a re-grow is queued): the
    // displayed isosurface and the seed/slider state could be out of sync.
    if (this->m_lassoSelectWatcher.isRunning() || this->m_lassoPendingRegrow) {
        this->statusBar()->showMessage(
                u"Kinematic Lasso: wait for the selection to finish before applying."_s, 3000);
        return;
    }
    if (this->m_lassoMaskBytes.isEmpty()) {
        this->statusBar()->showMessage(u"Kinematic Lasso: no selection to apply."_s, 3000);
        return;
    }
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
    // Apply the EXACT mask currently shown (bytes + full-res origin/dims), not a
    // re-grow — so a hand-refined mask (phase 2) will apply verbatim too.
    const QByteArray maskBytes = this->m_lassoMaskBytes;
    const int ox = this->m_lassoMaskOrigin[0], oy = this->m_lassoMaskOrigin[1],
              oz = this->m_lassoMaskOrigin[2];
    const int mw = this->m_lassoMaskDims[0], mh = this->m_lassoMaskDims[1],
              md = this->m_lassoMaskDims[2];
    this->statusBar()->showMessage(u"Kinematic Lasso: applying mask…"_s, 0);

    // How this mask was made: the request it was grown with, kept beside the
    // mask when it was presented (the controls may have moved on since — a
    // keyboard nudge of λv invalidates the field without regrowing). Written
    // into the new cube's HISTORY and into its product's provenance, and
    // exported as the typed calls that replay it.
    const visivo::LassoGrowRequest grow = this->m_lassoMaskGrow;
    const bool handEdited = this->m_lassoMaskHandEdited;
    // Made here: the grow. Received from the VR headset (issue #188): a box as
    // the box, a lasso as the headset's grow, or as the mask alone when it
    // came without one (SharedSelection.h, unit-tested).
    const visivo::LassoApplyRecord record = visivo::lassoApplyRecord(
            this->m_lassoMaskShared, grow, this->m_lassoMaskNoiseWhere, handEdited,
            this->m_lassoMaskTrimBox, mode);
    QVariantMap params = record.params;
    // The selection, whichever side of it the new cube keeps — read now, with the
    // mask: the label may change while the export runs.
    if (this->m_lassoCountLabel)
        params.insert(u"Selected voxels"_s, this->m_lassoCountLabel->text().section(u' ', 0, 0));
    params.insert(u"Mode"_s, mode == u"blank_inside"_s ? u"remove (inside blanked)"_s
                                                       : u"isolate (outside blanked)"_s);
    const QString recipe = record.history.join(u"; "_s);
    const QList<ReplayStep> replay = record.replay;
    const QString replayCaveat = record.caveat;

    auto *watcher = new QFutureWatcher<BackendSaveSubregionResult>(qApp);
    QPointer<vtkWindowCube> self(this);
    QObject::connect(watcher, &QFutureWatcher<BackendSaveSubregionResult>::finished, watcher,
                     [self, watcher, mode, params, replay, replayCaveat, url, token, session]() {
                         const auto r = watcher->result();
                         watcher->deleteLater();
                         if (!self) {
                             // The window closed while the export ran: the dataset the
                             // backend registered for it has no owner (#683).
                             visivo::closeDatasetInBackground(url, token, session,
                                                              r.newDatasetId);
                             return;
                         }
                         self->statusBar()->clearMessage();
                         if (!r.valid) {
                             QMessageBox::warning(self, u"Kinematic Lasso"_s,
                                     u"Masking failed:\n\n%1"_s.arg(r.error));
                             return;
                         }
                         emit self->workspaceExportsChanged();
                         const bool removed = (mode == u"blank_inside"_s);
                         const QString what = removed ? u"removed"_s : u"isolated"_s;
                         // A product of this cube, with how it was made: a node of the
                         // analysis chain like a moment map or a PV diagram.
                         QVariantMap p = params;
                         p.insert(u"File"_s, r.workspaceFilename);
                         const QString lassoProductId =
                                 self->scopedProductId(u"lasso-"_s + r.newDatasetId);
                         // The masked cube is a dataset of this session: it goes from the
                         // backend when this product is removed (#683).
                         self->holdProductDataset(lassoProductId, r.newDatasetId);
                         self->registerAnalysisProduct(
                                 u"lasso"_s, removed ? u"Lasso: removed cube"_s : u"Lasso: isolated cube"_s,
                                 p, /*window=*/nullptr,
                                 lassoProductId,
                                 /*renderer=*/QString(), /*revealProvenance=*/true,
                                 /*origin=*/{}, /*selectInSession=*/true,
                                 // The grow regenerates the selection from the seed and
                                 // parameters (the slider's level field thresholded at
                                 // the reach is the same voxels, test_lasso_levels_
                                 // replay_select); the apply makes the cube from it.
                                 replay,
                                 replayCaveat);
                         QMessageBox::information(self, u"Kinematic Lasso"_s,
                             u"Selection %1 → new masked cube in the Workspace Exports:\n%2 "
                             u"(%3 × %4 × %5).\n\nHow it was made is in its FITS HISTORY and in "
                             u"Session Data › Provenance. Open it from the Data Hub to analyse just "
                             u"the selection (moment map, profile, …)."_s
                             .arg(what, r.workspaceFilename).arg(r.width).arg(r.height).arg(r.depth));
                     });
    watcher->setFuture(QtConcurrent::run(
            [url, token, session, dataset, maskBytes, ox, oy, oz, mw, mh, md, mode, recipe]() {
                BackendClient c(url, token);
                c.setSessionId(session);
                return c.applyCubeMask(dataset, maskBytes, ox, oy, oz, mw, mh, md, mode,
                                       QString(), recipe);
            }));
}
