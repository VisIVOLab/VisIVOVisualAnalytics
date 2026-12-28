// Kinematic-model overlay (F2) — partial class of vtkWindowCube.
//
// Takes a compact tilted-ring parameter set, asks the backend to build a
// model PPV cube of a regularly rotating disk on the data cube's own grid
// (POST /v1/cube/kinematic_model_bin), then contours that model and overlays it
// on the cube renderer. Gas in the data that the model does not cover, or
// covers at a different velocity, is the anomalous / extra-planar gas this is
// meant to reveal (SlicerAstro / van der Hulst).
//
// Two-part UX:
//   * Tools ▸ Kinematic Model Overlay puts a block with the *model* parameters
//     (geometry + kinematics) in Inspector ▸ Parameters — changing those
//     requires a re-fetch. The block ends with the tool, once a model is built.
//   * Once an overlay exists, it is a row of Session Data (right-click ▸ Remove,
//     or Delete, frees it) and a live settings block restyles it (contour level,
//     colour, opacity, wireframe/surface, visibility) with NO re-fetch: the
//     model cube + its FlyingEdges filter are kept client-side, so the level is
//     just a SetValue and the rest are property mutations.
//
// Threading: the network fetch, the float→vtkImageData copy and the initial
// FlyingEdges contour all run on a QtConcurrent worker that captures only plain
// values (never `this`); a QFutureWatcher member delivers the result on the GUI
// thread. Closing the window during a build is safe.

#include "vtkWindowCube.h"
#include "FileSheet.h"

#include "KinematicModelBlock.h"
#include "KinematicRings.h"
#include "ToolRowText.h"
#include "ToolRunStrip.h"
#include "theme/ToolDialogStyle.h"
#include "ui_vtkWindowCube.h"

#include "AnalysisParamStore.h"
#include "app/ProductRegistry.h"
#include "app/BackendClient.h"

#include <vtkActor.h>
#include <vtkAppendPolyData.h>
#include <vtkContourFilter.h>
#include <vtkCutter.h>
#include <vtkFloatArray.h>
#include <vtkFlyingEdges3D.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkMath.h>
#include <vtkPlane.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkSmartPointer.h>
#include <vtkTrivialProducer.h>

#include <QCheckBox>
#include <QColor>
#include "ColourSheet.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QtConcurrentRun>
#include <QTableWidget>
#include <QWidget>
#include <QTimer>
#include <QScreen>
#include <QFrame>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QStatusBar>
#include <QStandardPaths>
#include <QPointer>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFutureWatcher>
#include <QFileInfo>
#include <QFileDialog>
#include <QFile>
#include <QDir>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

using namespace Qt::StringLiterals;

namespace {

/// A float32 width × height payload as a 2-D vtkImageData (null on a size mismatch).
vtkSmartPointer<vtkImageData> fitPlaneImage(const QByteArray &data, int w, int h)
{
    if (w <= 0 || h <= 0
        || data.size() != static_cast<qsizetype>(w) * h * static_cast<qsizetype>(sizeof(float)))
        return nullptr;
    auto img = vtkSmartPointer<vtkImageData>::New();
    img->SetExtent(0, w - 1, 0, h - 1, 0, 0);
    img->AllocateScalars(VTK_FLOAT, 1);
    std::memcpy(img->GetScalarPointer(), data.constData(),
                static_cast<std::size_t>(w) * h * sizeof(float));
    return img;
}

/// data − model, NaN where either is missing.
QByteArray fitResidualPlane(const QByteArray &data, const QByteArray &model)
{
    if (data.size() != model.size())
        return {};
    QByteArray out(data.size(), Qt::Uninitialized);
    const auto *d = reinterpret_cast<const float *>(data.constData());
    const auto *m = reinterpret_cast<const float *>(model.constData());
    auto *o = reinterpret_cast<float *>(out.data());
    const qsizetype n = data.size() / qsizetype(sizeof(float));
    for (qsizetype k = 0; k < n; ++k)
        o[k] = (std::isfinite(d[k]) && std::isfinite(m[k])) ? d[k] - m[k]
                                                           : std::numeric_limits<float>::quiet_NaN();
    return out;
}
// The captions of the Parameters tab: the build block's, and the built overlay's.
const QString kKinematicTool = u"Kinematic Model"_s;
const QString kKinematicOverlayTool = u"Kinematic Model overlay"_s;
constexpr double kInitialFraction = 0.5;   // initial contour level (× model peak)
constexpr double kInitialOpacity = 0.8;

// The Wireframe of the model: not the edges of its surface, whose triangles are a
// voxel each and merge into a filled shape, but the lines where planes along x, y and
// the channels cut it. One cutter per axis, in that order, joined into one output.
vtkSmartPointer<vtkAppendPolyData> makeKinematicWire(vtkFlyingEdges3D *contour)
{
    auto wire = vtkSmartPointer<vtkAppendPolyData>::New();
    for (int axis = 0; axis < 3; ++axis) {
        vtkNew<vtkPlane> plane;   // through the origin: a cut's value is its position
        double normal[3] = { 0., 0., 0. };
        normal[axis] = 1.0;
        plane->SetNormal(normal);
        vtkNew<vtkCutter> cutter;
        cutter->SetCutFunction(plane);
        cutter->SetInputConnection(contour->GetOutputPort());
        wire->AddInputConnection(cutter->GetOutputPort());
    }
    return wire;
}

// Places the wire's planes over the surface as it is now: its box, and with it the
// spacing, moves with the contour level.
void layKinematicWire(vtkAppendPolyData *wire, vtkFlyingEdges3D *contour)
{
    contour->Update();
    double b[6];
    contour->GetOutput()->GetBounds(b);
    if (!vtkMath::AreBoundsInitialized(b))
        return;   // no surface at this level: the cuts of an empty mesh are empty
    const auto planes = visivo::kinematic::wirePlanes({ b[1] - b[0], b[3] - b[2], b[5] - b[4] });
    for (int axis = 0; axis < 3; ++axis) {
        auto *cutter = vtkCutter::SafeDownCast(wire->GetInputAlgorithm(0, axis));
        const int count = planes[axis];
        const double step = (b[2 * axis + 1] - b[2 * axis]) / count;
        cutter->SetNumberOfContours(count);
        for (int i = 0; i < count; ++i)
            cutter->SetValue(i, b[2 * axis] + (i + 0.5) * step);
    }
}

// Worker (runs on a QtConcurrent thread): fetch the model and build the overlay
// actor entirely off the GUI thread. Captures only plain copies. `nx/ny/nz` are
// the data cube's FULL grid (the model is built there). The overlay is mapped
// onto the live display through its sampling (a GUI-thread snapshot,
// vtkWindowCube::m_displaySampling): cube voxel c is drawn at
// (c - sampleOffset) / sampleScale, the identity for the full cube or a ROI
// sub-volume (whose world is the cube's voxels), a preview's own sample
// index otherwise (strided or block means, #320).
// Appearance is left at defaults here (cyan, wireframe, kInitialOpacity); the
// live panel takes over once the overlay is shown.
RemoteKinematicModelResult fetchKinematicModelWorker(
        QString url, QString token, QString session, QString datasetId,
        int nx, int ny, int nz, double sampleScale, double sampleOffset,
        double x0, double y0, double pa, double incl,
        double vsys, double vrot, double rmax, double sigma,
        QVector<std::array<double, 4>> rings)
{
    RemoteKinematicModelResult out;
    out.fraction = kInitialFraction;

    BackendClient client(url, token);
    client.setSessionId(session);
    const BackendKinematicModelResult m = client.requestKinematicModel(
            datasetId, x0, y0, pa, incl, vsys, vrot, rmax, sigma, rings);
    if (!m.valid) {
        out.errorMessage = m.error;
        return out;
    }
    out.peak = m.peak;
    out.spectralMode = m.spectralMode;
    out.spectralUnit = m.spectralAxisUnit;

    if (m.width != nx || m.height != ny || m.depth != nz) {
        out.errorMessage =
                u"Model grid %1×%2×%3 does not match the cube %4×%5×%6."_s
                        .arg(m.width).arg(m.height).arg(m.depth).arg(nx).arg(ny).arg(nz);
        return out;
    }
    const qint64 expected = qint64(m.width) * m.height * m.depth * qint64(sizeof(float));
    if (m.data.size() != expected) {
        out.errorMessage = u"Unexpected model payload size."_s;
        return out;
    }
    if (m.peak <= 0.0) {
        out.empty = true;   // valid request, but no emission landed on a channel
        out.valid = true;
        // Why, when it is Vsys that misses the band.
        out.errorMessage = visivo::kinematic::vsysOutsideBandText(vsys, m.spectralMin,
                                                                  m.spectralMax,
                                                                  m.spectralAxisUnit);
        return out;
    }

    const CubeLodGeometry::Sampling display{ sampleScale, sampleOffset };
    const double origin = CubeLodGeometry::toWorld(0.0, display);
    const double spacing = 1.0 / display.scale;

    auto img = vtkSmartPointer<vtkImageData>::New();
    img->SetDimensions(m.width, m.height, m.depth);
    img->SetOrigin(origin, origin, origin);
    img->SetSpacing(spacing, spacing, spacing);
    auto scalars = vtkSmartPointer<vtkFloatArray>::New();
    scalars->SetNumberOfComponents(1);
    scalars->SetNumberOfTuples(qint64(m.width) * m.height * m.depth);
    std::memcpy(scalars->GetVoidPointer(0), m.data.constData(),
                static_cast<std::size_t>(m.data.size()));
    img->GetPointData()->SetScalars(scalars);

    auto contour = vtkSmartPointer<vtkFlyingEdges3D>::New();
    contour->SetInputData(img);
    contour->SetValue(0, kInitialFraction * m.peak);
    contour->ComputeNormalsOn();
    contour->Update();

    auto wire = makeKinematicWire(contour);
    layKinematicWire(wire, contour);

    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputConnection(wire->GetOutputPort());   // Wireframe is the default
    mapper->ScalarVisibilityOff();
    mapper->Update();

    auto actor = vtkSmartPointer<vtkActor>::New();
    actor->SetMapper(mapper);
    auto *prop = actor->GetProperty();
    prop->SetColor(0.25, 0.85, 1.0);             // cyan — distinct from data
    prop->SetOpacity(kInitialOpacity);
    prop->SetRepresentationToWireframe();         // default: see data through
    prop->SetLineWidth(1.5);
    prop->LightingOff();
    actor->PickableOff();

    out.actor = actor;
    out.image = img;
    out.contour = contour;
    out.wire = wire;
    out.numVertices = contour->GetOutput() ? contour->GetOutput()->GetNumberOfPoints() : 0;
    out.valid = true;
    return out;
}
}  // namespace

void vtkWindowCube::clearKinematicModelOverlay()
{
    if (this->m_kinematicModelActor) {
        if (auto *rw = ui->vtkCube->renderWindow()) {
            if (auto *ren = rw->GetRenderers()->GetFirstRenderer())
                ren->RemoveActor(this->m_kinematicModelActor);
            rw->Render();
        }
    }
    this->m_kinematicModelActor = nullptr;
    this->m_kinematicModelImage = nullptr;
    this->m_kinematicContour = nullptr;
    this->m_kinematicWire = nullptr;
    this->m_kinematicModelPeak = 0.0;
    // Drop the 2-D channel-map contour too (image now null → removed).
    this->updateKinematic2dContour();
    this->unmountToolBlock(kKinematicOverlayTool, this->m_kinematicSettings);
}

void vtkWindowCube::setKinematicToolOn(bool on)
{
    if (!on) {
        // The tool ends (cancelled, or after a build): the block leaves the Inspector and is
        // dropped; the next switch-on starts from the parameters last used on this cube.
        if (QPointer<KinematicModelBlock> block = m_kinematicBuild) {
            this->unmountToolBlock(kKinematicTool, block);
            block->deleteLater();
        }
        m_kinematicBuild.clear();
        m_kinFitBtn.clear();
        m_kinFitInfo.clear();
        return;
    }
    const int nx = this->remoteDatasetWidth;
    const int ny = this->remoteDatasetHeight;
    const int nz = this->remoteDatasetDepth;
    if (nx <= 0 || ny <= 0 || nz <= 0) {
        this->statusBar()->showMessage(u"Kinematic Model: the cube geometry is not available yet."_s,
                                       5000);
        if (m_actKinematicModel)
            m_actKinematicModel->setChecked(false);   // runs this again, for "off"
        return;
    }
    if (!m_kinematicBuild) {
        // The velocities open on the cube's band, read from its own spectral axis (not from
        // the one Spectral Axis may show): that is the axis the model is built on.
        const QString unit = this->remoteSpectralAxisUnit.trimmed().isEmpty()
                ? this->remoteDatasetCunit[2]
                : this->remoteSpectralAxisUnit;
        const double restHz = this->property("headerRestFreqHz").toDouble();
        const auto channel = [&](int index) {
            bool wcs = false;
            const double native = this->remoteVoxelToNative(2, index, &wcs);
            // Without a spectral WCS the model is built on channel indices.
            return wcs ? visivo::kinematic::modelAxisValue(native, unit, restHz) : native;
        };
        const double first = channel(0);
        const double last = channel(nz - 1);
        const auto start = visivo::kinematic::startVelocities(
                first, last, (last - first) / std::max(1, nz - 1));
        auto *block = new KinematicModelBlock(nx, ny, this->filepath, start, this);
        block->hide();   // mounted below
        // Pre-fill from the parameters last used for THIS dataset (if any) so the user does
        // not re-enter the disk geometry every session.
        block->restore(AnalysisParamStore().load(this->filepath, u"kinematic"_s));
        block->setBusy(this->m_kinematicBusy);
        QObject::connect(block, &KinematicModelBlock::overlayRequested, this,
                         &vtkWindowCube::runKinematicOverlay);
        QObject::connect(block, &KinematicModelBlock::fitRequested, this,
                         &vtkWindowCube::runKinematicFit);
        block->attachRun(this->toolRun(m_kinematicRun));
        m_kinematicBuild = block;
        m_kinFitBtn = block->fitButton();
        m_kinFitInfo = block->fitInfo();
    }
    this->refreshKinematicFitAvailability();
    this->mountToolBlock(kKinematicTool, m_kinematicBuild);
}

void vtkWindowCube::runKinematicFit()
{
    using visivo::kinematic::Ring;
    QPointer<KinematicModelBlock> block = m_kinematicBuild;
    if (!block || this->m_lassoMaskBytes.isEmpty() || this->m_kinFitRunning
        || this->m_kinematicBusy)   // the fit and the model build share one strip
        return;
    this->m_kinFitRunning = true;
    block->fitButton()->setEnabled(false);
    // The request's own selection, and its description, for the result.
    const QByteArray mask = this->m_lassoMaskBytes;
    const std::array<int, 3> o = { this->m_lassoMaskOrigin[0], this->m_lassoMaskOrigin[1],
                                   this->m_lassoMaskOrigin[2] };
    const std::array<int, 3> d = { this->m_lassoMaskDims[0], this->m_lassoMaskDims[1],
                                   this->m_lassoMaskDims[2] };
    const QString selection = u"Kinematic Lasso, %1 voxels"_s.arg(
            this->m_lassoCountLabel ? this->m_lassoCountLabel->text().section(u' ', 0, 0)
                                    : u"?"_s);
    const double sigma = this->noiseSigmaInFileUnits();
    const int minRingPix = 150;
    // The call for the replay record of the fit's products: the mask is the
    // body, with the ROI its own grow answers (LassoReplay), so the record
    // carries the fit's parameters only.
    const ReplayStep fitCall = visivo::lassoFitStep(sigma, minRingPix);
    // One synchronous request: Cancel stops waiting and frees the tool; the fit runs on to
    // its end on the backend and its answer is dropped.
    ToolRun *run = this->toolRun(m_kinematicRun);
    QPointer<vtkWindowCube> window(this);
    ToolRun::Options runOptions;
    runOptions.onCancel = [window]() {
        if (!window)
            return;
        window->m_kinFitRequest = nullptr;
        window->m_kinFitRunning = false;
        window->refreshKinematicFitAvailability();
    };
    const quint64 runId = run->begin(tr("Fitting the selection"), runOptions);
    auto *watcher = new QFutureWatcher<BackendKinematicFitResult>(block);
    // Switching the tool off mid-fit deletes the watcher with the block, and its result is
    // never handled: the request is over either way.
    this->m_kinFitRequest = watcher;
    QObject::connect(watcher, &QObject::destroyed, this, [this, watcher, run, runId]() {
        // The tool was switched off mid-fit: there is no result to wait for.
        run->finish(runId, ToolRun::End::Cancelled, tr("Stopped: the tool was switched off."));
        if (this->m_kinFitRequest != watcher)
            return;   // an older request, long handled
        this->m_kinFitRequest = nullptr;
        this->m_kinFitRunning = false;
        this->refreshKinematicFitAvailability();
    });
    QObject::connect(watcher, &QFutureWatcher<BackendKinematicFitResult>::finished, block,
                     [=]() {
        const BackendKinematicFitResult r = watcher->result();
        watcher->deleteLater();
        if (!run->owns(runId))
            return;   // the user stopped waiting (Cancel): the answer is not wanted
        if (this->m_kinFitRequest == watcher)
            this->m_kinFitRequest = nullptr;
        this->m_kinFitRunning = false;
        this->refreshKinematicFitAvailability();
        // The selection moved on while this fit ran: its numbers describe a
        // selection no longer on screen, so they are not published as this one's.
        if (this->m_lassoMaskBytes != mask
            || this->m_lassoMaskOrigin[0] != o[0] || this->m_lassoMaskOrigin[1] != o[1]
            || this->m_lassoMaskOrigin[2] != o[2] || this->m_lassoMaskDims[0] != d[0]
            || this->m_lassoMaskDims[1] != d[1] || this->m_lassoMaskDims[2] != d[2]) {
            run->finish(runId, ToolRun::End::Failed,
                        tr("The selection changed while it was being fitted. Fit it again."));
            QMessageBox::information(this, u"Kinematic Model"_s,
                    u"The selection changed while it was being fitted. Fit it again."_s);
            return;
        }
        if (!r.valid) {
            run->finish(runId, ToolRun::End::Failed, tr("The fit failed."));
            QMessageBox::warning(this, u"Kinematic Model"_s,
                                 u"The fit failed:\n\n%1"_s.arg(r.error));
            return;
        }
        run->finish(runId, ToolRun::End::Done);
        KinematicModelBlock::Model fit;
        fit.x0 = r.x0;
        fit.y0 = r.y0;
        fit.pa = r.pa;
        fit.incl = r.incl;
        fit.rmax = r.rmax;
        fit.vsys = r.vsys;
        fit.vrot = r.vrot;
        fit.sigma = r.lineSigma;
        for (const BackendKinematicRing &ring : r.rings)
            fit.rings.append(Ring{ ring.r, ring.pa, ring.incl, ring.vrot });
        block->setModel(fit);
        block->setFitSummary(describeKinematicFit(r));
        this->publishKinematicFit(r, selection, fitCall);
    });
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
    watcher->setFuture(QtConcurrent::run([=]() {
        BackendClient c(url, token);
        c.setSessionId(session);
        return c.kinematicFit(dataset, mask, o[0], o[1], o[2], d[0], d[1], d[2], sigma,
                              minRingPix);
    }));
}

void vtkWindowCube::runKinematicOverlay()
{
    QPointer<KinematicModelBlock> block = m_kinematicBuild;
    // isRunning() is false as soon as the WORKER ends, while `finished` is still
    // queued for the GUI thread. A second click in that window replaced the
    // member watcher's future and overwrote m_kinematicSheet, so the first
    // sheet stayed on screen forever and its result was dropped
    // (reproduced in a Qt harness). The flag is held until the result has been
    // HANDLED, not until the worker stops.
    if (!block || this->m_kinematicBusy || this->m_kinFitRunning)
        return;
    // The model as typed, the per-ring table validated so a mistyped cell is not a zero.
    KinematicModelBlock::Model m;
    QString problem;
    if (!block->model(&m, &problem)) {
        block->setStatus(problem, /*error=*/true);
        return;
    }
    block->setStatus({});
    block->setOverlaySummary({});   // the residual of the model before this one
    this->refreshKinematicFitAvailability();
    this->m_kinematicBusy = true;
    block->setBusy(true);
    const int nx = this->remoteDatasetWidth, ny = this->remoteDatasetHeight,
              nz = this->remoteDatasetDepth;
    const QVector<std::array<double, 4>> rings = m.rings;

    // Remember these parameters for this dataset so the tool re-opens pre-filled.
    AnalysisParamStore().save(this->filepath, u"kinematic"_s, block->savedParameters());

    // Snapshot the live display geometry (preview / full-res / ROI) so the
    // worker can register the full-grid model onto what's on screen.
    int ddim[3] = { nx, ny, nz };
    double dorg[3] = { 0., 0., 0. };
    if (auto *obj = this->cubeDisplaySource->GetOutputDataObject(0)) {
        if (auto *im = vtkImageData::SafeDownCast(obj)) {
            im->GetDimensions(ddim);
            im->GetOrigin(dorg);
        }
    }
    this->m_kinematicLaunchDim = { ddim[0], ddim[1], ddim[2] };
    this->m_kinematicLaunchOrigin = { dorg[0], dorg[1], dorg[2] };

    if (this->m_actKinematicModel)
        this->m_actKinematicModel->setEnabled(false);
    this->statusBar()->showMessage(u"Building tilted-ring kinematic model…"_s);
    // One synchronous request: Cancel stops waiting and frees the tool; the result that
    // arrives later is dropped (onKinematicModelReady).
    {
        QPointer<vtkWindowCube> window(this);
        ToolRun::Options runOptions;
        runOptions.onCancel = [window]() {
            if (!window)
                return;
            window->m_kinematicBusy = false;
            if (window->m_actKinematicModel)
                window->m_actKinematicModel->setEnabled(true);
            if (window->m_kinematicBuild)
                window->m_kinematicBuild->setBusy(false);
            window->statusBar()->clearMessage();
            window->refreshKinematicFitAvailability();
        };
        this->m_kinematicRunId = this->toolRun(m_kinematicRun)->begin(
                tr("Building the tilted-ring model"), runOptions);
    }
    // The model as the product row and the comparator say it.
    const QString modelText = rings.isEmpty()
            ? u"flat disc: centre (%1, %2), PA %3°, i %4°, V_rot %5, r_max %6, V_sys %7"_s
                      .arg(m.x0, 0, 'f', 1).arg(m.y0, 0, 'f', 1).arg(m.pa, 0, 'f', 1)
                      .arg(m.incl, 0, 'f', 1).arg(m.vrot, 0, 'f', 1).arg(m.rmax, 0, 'f', 1)
                      .arg(m.vsys, 0, 'f', 1)
            : u"%1 rings, centre (%2, %3), V_sys %4"_s.arg(rings.size())
                      .arg(m.x0, 0, 'f', 1).arg(m.y0, 0, 'f', 1).arg(m.vsys, 0, 'f', 1);
    this->m_kinematicLaunchParams = { { u"Model"_s, modelText } };
    // The fit the parameters came from, kept with the row since the block goes with the tool.
    if (!block->fitSummary().isEmpty())
        this->m_kinematicLaunchParams.insert(u"Fit"_s, block->fitSummary());
    this->m_kinematicWatcher.setFuture(QtConcurrent::run(
            &fetchKinematicModelWorker, this->remoteBackendUrl, this->remoteBackendToken,
            this->remoteSessionId, this->remoteDatasetId, nx, ny, nz,
            this->m_displaySampling.scale, this->m_displaySampling.offset,
            m.x0, m.y0, m.pa, m.incl, m.vsys, m.vrot, m.rmax, m.sigma, rings));

    // With a selection on screen, the comparator also says what THIS model —
    // fitted or edited — leaves behind: its residual against the selection's
    // velocity field (POST /v1/cube/kinematic_residual_bin).
    const quint64 generation = ++this->m_kinOverlayGeneration;
    this->m_kinBuildGeneration = generation;
    this->m_kinPendingResidual = nullptr;   // an older Overlay's residual is moot now
    if (this->m_lassoMaskBytes.isEmpty())
        return;
    const QByteArray mask = this->m_lassoMaskBytes;
    const std::array<int, 3> o = { this->m_lassoMaskOrigin[0], this->m_lassoMaskOrigin[1],
                                   this->m_lassoMaskOrigin[2] };
    const std::array<int, 3> d = { this->m_lassoMaskDims[0], this->m_lassoMaskDims[1],
                                   this->m_lassoMaskDims[2] };
    const QString selection = u"Kinematic Lasso, %1 voxels"_s.arg(
            this->m_lassoCountLabel ? this->m_lassoCountLabel->text().section(u' ', 0, 0)
                                    : u"?"_s);
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
    const double x0 = m.x0, y0 = m.y0, vsys = m.vsys, lineSigma = m.sigma, pa = m.pa,
                 incl = m.incl, vrot = m.vrot, rmax = m.rmax;
    const double sigma = this->noiseSigmaInFileUnits();
    QVariantMap params;
    params.insert(u"Selection"_s, selection);
    params.insert(u"Model"_s, modelText);
    // Owned by the window, not the block: the build usually ends the tool, and the residual
    // is published after that. The summary line goes to the block's text if it is still up.
    auto *rw = new QFutureWatcher<BackendKinematicResidualResult>(this);
    QPointer<KinematicModelBlock> infoBlock(block);
    QObject::connect(rw, &QFutureWatcher<BackendKinematicResidualResult>::finished, this,
                     [this, rw, infoBlock, params, mask, o, d, generation]() mutable {
        const BackendKinematicResidualResult r = rw->result();
        rw->deleteLater();
        // Only the latest Overlay's residual, and only for the selection still
        // shown (the same mask at the same place).
        const bool sameSelection = this->m_lassoMaskBytes == mask
                && this->m_lassoMaskOrigin[0] == o[0] && this->m_lassoMaskOrigin[1] == o[1]
                && this->m_lassoMaskOrigin[2] == o[2] && this->m_lassoMaskDims[0] == d[0]
                && this->m_lassoMaskDims[1] == d[1] && this->m_lassoMaskDims[2] == d[2];
        if (!r.valid || generation != this->m_kinOverlayGeneration || !sameSelection)
            return;
        // Publish once THIS Overlay's model is the one on screen: the build may
        // still be running, or may fail and leave the previous overlay up.
        auto publish = [this, r, infoBlock, params, mask, o, d, generation]() mutable {
            // Deferred until the model is in place: still this Overlay, still
            // this selection?
            if (generation != this->m_kinOverlayGeneration || this->m_lassoMaskBytes != mask
                || this->m_lassoMaskOrigin[0] != o[0] || this->m_lassoMaskOrigin[1] != o[1]
                || this->m_lassoMaskOrigin[2] != o[2] || this->m_lassoMaskDims[0] != d[0]
                || this->m_lassoMaskDims[1] != d[1] || this->m_lassoMaskDims[2] != d[2])
                return;
            const auto f = [](double v) {
                return std::isfinite(v) ? QString::number(v, 'f', 1) : u"-"_s;
            };
            const QString line = u"|v − v_model| median %1, p90 %2 km/s over %3 px"_s
                                         .arg(f(r.residual.median), f(r.residual.p90))
                                         .arg(r.residual.nPix);
            params.insert(u"Noise σ"_s, u"%1 (%2)"_s.arg(r.sigma, 0, 'g', 4).arg(r.sigmaSource));
            params.insert(u"Velocities"_s, u"km/s, %1"_s.arg(r.velocityConvention));
            params.insert(u"Residual"_s, line);
            if (auto img = fitPlaneImage(fitResidualPlane(r.velocityField, r.model), r.width,
                                         r.height))
                this->addImageProduct(u"kinematics"_s, u"kinfit-resid-overlaid"_s,
                                      u"Residual v − v_model (overlaid model)"_s, img, u"km/s"_s,
                                      params, u"CoolWarm"_s, /*symmetricRange=*/true);
            // The line stays with what is kept of the tool: in its block while it is open, in the
            // settings the next session starts from, and in the overlay's row.
            if (infoBlock)
                infoBlock->setOverlaySummary(line);
            QVariantMap saved = AnalysisParamStore().load(this->filepath, u"kinematic"_s);
            saved.insert(u"overlaySummary"_s, line);
            AnalysisParamStore().save(this->filepath, u"kinematic"_s, saved);
            if (!this->m_kinematicProductId.isEmpty()) {
                QVariantMap rowParams =
                        ProductRegistry::instance().product(this->m_kinematicProductId).params;
                rowParams.insert(u"Residual"_s, line);
                ProductRegistry::instance().setParams(this->m_kinematicProductId, rowParams);
            }
            this->statusBar()->showMessage(u"Overlaid model: "_s + line, 8000);
        };
        if (this->m_kinInstalledGeneration == generation) {
            publish();
        } else {
            this->m_kinPendingResidual = publish;
            this->m_kinPendingResidualGeneration = generation;
        }
    });
    rw->setFuture(QtConcurrent::run([=]() {
        BackendClient c(url, token);
        c.setSessionId(session);
        return c.kinematicResidual(dataset, mask, o[0], o[1], o[2], d[0], d[1], d[2], x0, y0,
                                   vsys, lineSigma, pa, incl, vrot, rmax, rings, sigma);
    }));
}

void vtkWindowCube::refreshKinematicFitAvailability()
{
    if (!m_kinFitBtn || !m_kinFitInfo)
        return;
    const bool haveSelection = !this->m_lassoMaskBytes.isEmpty();
    const bool growing = this->m_lassoSelectWatcher.isRunning()
            || this->m_lassoLevelsWatcher.isRunning() || this->m_lassoPendingRegrow;
    m_kinFitBtn->setEnabled(haveSelection && !growing && !m_kinFitRunning && !m_kinematicBusy);
    // Keep a fit's summary; replace only the instructions.
    if (!m_kinFitInfo->property("fitShown").toBool())
        m_kinFitInfo->setText(haveSelection
                ? u"Fills in the parameters below from the selection on screen; they stay "
                  u"editable before you overlay the model."_s
                : u"Select the source with Tools › Sources & Kinematics › Kinematic Lasso, "
                  u"then fit it here, or type the parameters."_s);
}

QString vtkWindowCube::describeKinematicFit(const BackendKinematicFitResult &r)
{
    const auto f = [](double v, int prec = 1) {
        return std::isfinite(v) ? QString::number(v, 'f', prec) : u"-"_s;
    };
    QStringList lines;
    lines << u"Measured on %1 velocity-field pixels (S/N ≥ 3, σ = %2, %3); velocities %4."_s
                     .arg(r.nVelocityField).arg(r.sigma, 0, 'g', 4).arg(r.sigmaSource,
                                                                       r.velocityConvention);
    lines << u"Flux %1 %2 · w20 %3, w50 %4 km/s · V_sys (w20 midpoint) %5 km/s"_s
                     .arg(f(r.flux, 2), r.fluxIsJy ? u"Jy km/s"_s : u"(BUNIT km/s)"_s,
                          f(r.w20), f(r.w50), f(r.vsysW20));
    lines << u"Moment 0: centre (%1, %2) px, PA %3°, axis ratio %4 → i %5°, r_max %6 px"_s
                     .arg(f(r.x0), f(r.y0), f(r.paMorph), f(r.axisRatio, 2), f(r.incl), f(r.rmax));
    lines << u"Flat disc: PA %1°, V_sys %2, V_rot %3 (V_rot sin i %4) km/s; "
             u"|v − v_model| median %5, p90 %6 km/s over %7 px"_s
                     .arg(f(r.pa), f(r.vsys), f(r.vrot), f(r.vrotSini),
                          f(r.residualFlat.median), f(r.residualFlat.p90))
                     .arg(r.residualFlat.nPix);
    if (r.residualWarp.valid)
        lines << u"%1 rings: |v − v_model| median %2, p90 %3 km/s"_s
                         .arg(r.rings.size()).arg(f(r.residualWarp.median), f(r.residualWarp.p90));
    else
        lines << u"%1 populated ring(s): too few for a warped model."_s.arg(r.rings.size());
    lines << u"A kinematic footprint, not convolved with the beam: inner rings are beam-smeared."_s;
    return lines.join(u"\n"_s);
}

void vtkWindowCube::publishKinematicFit(const BackendKinematicFitResult &r,
                                        const QString &selectionDescription,
                                        const ReplayStep &fitCall)
{
    const auto f = [](double v, int prec = 1) {
        return std::isfinite(v) ? QString::number(v, 'f', prec) : u"-"_s;
    };
    QVariantMap common;
    common.insert(u"Selection"_s, selectionDescription);
    common.insert(u"Noise σ"_s, u"%1 (%2)"_s.arg(r.sigma, 0, 'g', 4).arg(r.sigmaSource));
    common.insert(u"Velocities"_s, u"km/s, %1"_s.arg(r.velocityConvention));

    QVariantMap vf = common;
    vf.insert(u"Cut"_s, u"S/N ≥ 3 per pixel (σ × √channels)"_s);
    vf.insert(u"Pixels"_s, r.nVelocityField);
    if (auto img = fitPlaneImage(r.velocityField, r.width, r.height))
        this->addImageProduct(u"kinematics"_s, u"kinfit-vfield"_s, u"Velocity field (S/N ≥ 3)"_s,
                              img, u"km/s"_s, vf, u"CoolWarm"_s);

    QVariantMap flat = common;
    flat.insert(u"Centre"_s, u"(%1, %2) px"_s.arg(f(r.x0), f(r.y0)));
    flat.insert(u"PA"_s, u"%1°"_s.arg(f(r.pa)));
    flat.insert(u"Inclination"_s, u"%1° (moment-0 axis ratio %2)"_s.arg(f(r.incl), f(r.axisRatio, 2)));
    flat.insert(u"V_sys"_s, u"%1 km/s"_s.arg(f(r.vsys)));
    flat.insert(u"V_rot"_s, u"%1 km/s"_s.arg(f(r.vrot)));
    flat.insert(u"r_max"_s, u"%1 px"_s.arg(f(r.rmax)));
    if (auto img = fitPlaneImage(r.modelFlat, r.width, r.height))
        this->addImageProduct(u"kinematics"_s, u"kinfit-model-flat"_s,
                              u"Model velocity field (flat disc)"_s, img, u"km/s"_s, flat,
                              u"CoolWarm"_s);
    QVariantMap rf = flat;
    rf.insert(u"|v − v_model|"_s, u"median %1, p90 %2 km/s over %3 px"_s
                                          .arg(f(r.residualFlat.median), f(r.residualFlat.p90))
                                          .arg(r.residualFlat.nPix));
    if (auto img = fitPlaneImage(fitResidualPlane(r.velocityField, r.modelFlat), r.width, r.height)) {
        const QString residual = this->addImageProduct(
                u"kinematics"_s, u"kinfit-resid-flat"_s, u"Residual v − v_model (flat disc)"_s, img,
                u"km/s"_s, rf, u"CoolWarm"_s, /*symmetricRange=*/true);
        // Made from the velocity field and the model: removing either asks first (#580).
        ProductRegistry::instance().setDependsOn(
                residual, { this->scopedProductId(u"kinfit-vfield"_s),
                            this->scopedProductId(u"kinfit-model-flat"_s) });
    }

    if (r.modelWarp.isEmpty()) {
        // No warped model this time: the previous fit's must not stay as if it were this one's.
        this->removeImageProduct(u"kinfit-model-warp"_s);
        this->removeImageProduct(u"kinfit-resid-warp"_s);
    } else {
        QVariantMap warp = common;
        QStringList ringText;
        for (const BackendKinematicRing &ring : r.rings)
            ringText << u"r %1: PA %2°, i %3°, V_rot %4 (%5 px)"_s
                                .arg(f(ring.r), f(ring.pa), f(ring.incl), f(ring.vrot))
                                .arg(ring.nPix);
        warp.insert(u"Rings"_s, ringText.join(u"; "_s));
        warp.insert(u"V_sys"_s, u"%1 km/s"_s.arg(f(r.vsys)));
        if (auto img = fitPlaneImage(r.modelWarp, r.width, r.height))
            this->addImageProduct(u"kinematics"_s, u"kinfit-model-warp"_s,
                                  u"Model velocity field (rings)"_s, img, u"km/s"_s, warp,
                                  u"CoolWarm"_s);
        warp.insert(u"|v − v_model|"_s, u"median %1, p90 %2 km/s over %3 px"_s
                                                .arg(f(r.residualWarp.median), f(r.residualWarp.p90))
                                                .arg(r.residualWarp.nPix));
        if (auto img = fitPlaneImage(fitResidualPlane(r.velocityField, r.modelWarp),
                                     r.width, r.height)) {
            const QString residual = this->addImageProduct(
                    u"kinematics"_s, u"kinfit-resid-warp"_s, u"Residual v − v_model (rings)"_s, img,
                    u"km/s"_s, warp, u"CoolWarm"_s, /*symmetricRange=*/true);
            ProductRegistry::instance().setDependsOn(
                    residual, { this->scopedProductId(u"kinfit-vfield"_s),
                                this->scopedProductId(u"kinfit-model-warp"_s) });
        }
    }

    if (!r.spectrum.isEmpty() && r.spectrum.size() == r.spectrumVelocity.size()) {
        QVariantMap sp = common;
        sp.insert(u"Flux"_s, u"%1 %2"_s.arg(f(r.flux, 2),
                                            r.fluxIsJy ? u"Jy km/s"_s : u"(BUNIT km/s)"_s));
        this->addSpectrumProduct(u"kinematics"_s, u"kinfit-spectrum"_s,
                                 u"Integrated spectrum (selection)"_s, r.spectrumVelocity,
                                 r.spectrum, u"Velocity (km/s)"_s,
                                 r.fluxIsJy ? u"Flux density (Jy)"_s : u"Sum (BUNIT)"_s, sp);
    }

    QVariantMap props = common;
    props.insert(u"Flux"_s, u"%1 %2"_s.arg(f(r.flux, 2),
                                           r.fluxIsJy ? u"Jy km/s"_s : u"(BUNIT km/s)"_s));
    props.insert(u"w20 / w50"_s, u"%1 / %2 km/s"_s.arg(f(r.w20), f(r.w50)));
    props.insert(u"V_sys (w20 midpoint)"_s, u"%1 km/s"_s.arg(f(r.vsysW20)));
    props.insert(u"PA (moment 0)"_s, u"%1°"_s.arg(f(r.paMorph)));
    props.insert(u"Axis ratio → inclination"_s, u"%1 → %2°"_s.arg(f(r.axisRatio, 2), f(r.incl)));
    props.insert(u"Kinematic PA / V_sys / V_rot"_s,
                 u"%1° / %2 / %3 km/s"_s.arg(f(r.pa), f(r.vsys), f(r.vrot)));
    this->registerAnalysisProduct(u"kinematics"_s,
                                  u"Source properties: %1 %2"_s.arg(f(r.flux, 1),
                                          r.fluxIsJy ? u"Jy km/s"_s : u"(BUNIT km/s)"_s),
                                  props, /*window=*/nullptr, this->scopedProductId(u"kinfit-props"_s),
                                  /*renderer=*/QString(), /*origin=*/{}, /*selectInSession=*/true,
                                  /*replay=*/{ fitCall },
                                  /*replayCaveat=*/u"The fit ran on the lasso selection's mask, "
                                                   u"which this record describes but does not "
                                                   u"carry: replay that selection from its own "
                                                   u"recipe first, then post its mask here."_s);
    this->statusBar()->showMessage(
            u"Kinematic fit: PA %1°, i %2°, V_rot %3 km/s; maps and measures in Session Data."_s
                    .arg(f(r.pa), f(r.incl), f(r.vrot)),
            8000);
}

void vtkWindowCube::onKinematicModelReady()
{
    // The user stopped waiting (Cancel): the answer is not wanted, and the tool was freed then.
    if (!this->m_kinematicRun || !this->m_kinematicRun->owns(this->m_kinematicRunId))
        return;
    if (this->m_actKinematicModel)
        this->m_actKinematicModel->setEnabled(true);

    this->m_kinematicBusy = false;
    if (this->m_kinematicBuild)
        this->m_kinematicBuild->setBusy(false);
    const RemoteKinematicModelResult result = this->m_kinematicWatcher.result();
    this->statusBar()->clearMessage();

    if (!result.valid) {
        this->m_kinematicRun->finish(this->m_kinematicRunId, ToolRun::End::Failed,
                                     tr("The model could not be built."));
        QMessageBox::warning(this, u"Kinematic Model"_s,
                             u"Model build failed: %1"_s.arg(result.errorMessage));
        return;
    }
    this->m_kinematicRun->finish(this->m_kinematicRunId, ToolRun::End::Done);
    if (result.empty) {
        const QString why = !result.errorMessage.isEmpty()
                ? result.errorMessage
                : u"Spectral mode: %1 (unit: %2). Set Vsys/Vrot/σ in that unit - "
                  u"for a velocity cube use km/s within the cube's velocity range."_s
                          .arg(result.spectralMode.isEmpty() ? u"?"_s : result.spectralMode)
                          .arg(result.spectralUnit.isEmpty() ? u"?"_s : result.spectralUnit);
        QMessageBox::information(
                this, u"Kinematic Model"_s,
                u"The model is empty (no emission landed on a channel).\n\n"_s + why);
        return;
    }
    if (!result.actor) {
        QMessageBox::warning(this, u"Kinematic Model"_s, u"Model produced no surface."_s);
        return;
    }

    // Reject the actor if the display was reloaded while the worker ran — it was
    // scaled for the old geometry and would misregister against the new one.
    int curDim[3] = { 0, 0, 0 };
    double curOrg[3] = { 0., 0., 0. };
    if (auto *obj = this->cubeDisplaySource->GetOutputDataObject(0)) {
        if (auto *im = vtkImageData::SafeDownCast(obj)) {
            im->GetDimensions(curDim);
            im->GetOrigin(curOrg);
        }
    }
    const bool geomChanged =
            curDim[0] != m_kinematicLaunchDim[0] || curDim[1] != m_kinematicLaunchDim[1]
            || curDim[2] != m_kinematicLaunchDim[2] || curOrg[0] != m_kinematicLaunchOrigin[0]
            || curOrg[1] != m_kinematicLaunchOrigin[1] || curOrg[2] != m_kinematicLaunchOrigin[2];
    if (geomChanged) {
        this->statusBar()->showMessage(
                u"Cube display changed while building, re-run the kinematic overlay."_s, 6000);
        return;
    }

    // Replace any previous overlay so re-running never stacks surfaces, then keep
    // the model cube + contour for live restyling from the panel.
    this->clearKinematicModelOverlay();
    this->m_kinInstalledGeneration = this->m_kinBuildGeneration;
    if (this->m_kinPendingResidual
        && this->m_kinPendingResidualGeneration == this->m_kinInstalledGeneration) {
        auto publish = std::move(this->m_kinPendingResidual);
        this->m_kinPendingResidual = nullptr;
        QTimer::singleShot(0, this, publish);   // after the overlay is in place
    }
    this->m_kinematicModelActor = result.actor;
    this->m_kinematicModelImage = result.image;
    this->m_kinematicContour = result.contour;
    this->m_kinematicWire = result.wire;
    this->m_kinematicModelPeak = result.peak;
    if (auto *rw = ui->vtkCube->renderWindow()) {
        if (auto *ren = rw->GetRenderers()->GetFirstRenderer())
            ren->AddActor(result.actor);
        rw->Render();
    }

    this->ensureKinematicPanel();
    // Sync the (reused) panel widgets to the new overlay's defaults without
    // firing their slots (the worker already built with these values).
    if (this->m_kinLevelSlider) {
        QSignalBlocker b(this->m_kinLevelSlider);
        this->m_kinLevelSlider->setValue(int(result.fraction * 100));
    }
    if (this->m_kinOpacitySlider) {
        QSignalBlocker b(this->m_kinOpacitySlider);
        this->m_kinOpacitySlider->setValue(int(0.8 * 100));
    }
    if (this->m_kinRepCombo) {
        QSignalBlocker b(this->m_kinRepCombo);
        this->m_kinRepCombo->setCurrentIndex(0);   // wireframe
    }
    if (this->m_kinVisibleCheck) {
        QSignalBlocker b(this->m_kinVisibleCheck);
        this->m_kinVisibleCheck->setChecked(true);
    }
    // The build is done: the tool's block goes (the tool ran once, and is not a mode that
    // stays armed), and the overlay's own settings take the Parameters tab.
    ToolRowText::releasePanelTool(this->m_actKinematicModel);
    // A row of Session Data stands for the overlay, so right-click ▸ Remove / Delete is how
    // it goes (the same stable id on a rebuild updates the row instead of adding another).
    this->m_kinematicProductId = this->scopedProductId(u"kinematic-model"_s);
    QVariantMap rowParams = this->m_kinematicLaunchParams;
    rowParams.insert(u"Spectral mode"_s, u"%1 [%2]"_s.arg(
            result.spectralMode.isEmpty() ? u"?"_s : result.spectralMode,
            result.spectralUnit.isEmpty() ? u"?"_s : result.spectralUnit));
    rowParams.insert(u"Vertices"_s, QString::number(result.numVertices));
    this->registerAnalysisProduct(u"kinematics"_s, u"Kinematic model overlay"_s, rowParams,
                                  /*window=*/nullptr, this->m_kinematicProductId, QString(),
                                  {}, /*selectInSession=*/false);
    this->mountToolBlock(kKinematicOverlayTool, this->m_kinematicSettings);
    // Draw the 2-D channel-map contour for the current channel (default-on).
    this->updateKinematic2dContour();

    this->statusBar()->showMessage(
            u"Kinematic model overlaid (%1 vertices, mode %2 [%3]), restyle it in the panel."_s
                    .arg(result.numVertices)
                    .arg(result.spectralMode.isEmpty() ? u"?"_s : result.spectralMode)
                    .arg(result.spectralUnit.isEmpty() ? u"?"_s : result.spectralUnit),
            8000);
}

void vtkWindowCube::updateKinematic2dContour(bool render)
{
    auto *ren = this->sliceWin->GetRenderers()->GetFirstRenderer();
    if (!ren)
        return;
    if (this->m_kinematic2dContourActor) {
        ren->RemoveActor(this->m_kinematic2dContourActor);
        this->m_kinematic2dContourActor = nullptr;
    }

    const bool show = this->m_kinShow2dCheck && this->m_kinShow2dCheck->isChecked();
    if (show && this->m_kinematicModelImage && this->m_kinematicModelPeak > 0.0) {
        int dims[3] = { 0, 0, 0 };
        this->m_kinematicModelImage->GetDimensions(dims);
        const int nx = dims[0], ny = dims[1], nz = dims[2];
        const int ch = ui->spinSlice ? ui->spinSlice->value() - 1 : 0;   // 1-based UI
        auto *arr = vtkFloatArray::SafeDownCast(
                this->m_kinematicModelImage->GetPointData()->GetScalars());
        if (arr && arr->GetNumberOfComponents() == 1
            && arr->GetNumberOfTuples() >= vtkIdType(nx) * ny * nz
            && ch >= 0 && ch < nz && nx > 0 && ny > 0) {
            // Extract the model's XY plane for this channel at full XY resolution
            // (origin 0, unit spacing) — exactly the 2-D channel map's geometry,
            // regardless of any 3-D display downsampling.
            auto plane = vtkSmartPointer<vtkImageData>::New();
            plane->SetExtent(0, nx - 1, 0, ny - 1, 0, 0);
            plane->SetOrigin(0., 0., 0.);
            plane->SetSpacing(1., 1., 1.);
            auto ps = vtkSmartPointer<vtkFloatArray>::New();
            ps->SetNumberOfComponents(1);
            ps->SetNumberOfTuples(qint64(nx) * ny);
            const float *src = static_cast<const float *>(arr->GetVoidPointer(0))
                    + qint64(ch) * nx * ny;
            std::memcpy(ps->GetVoidPointer(0), src,
                        sizeof(float) * static_cast<std::size_t>(qint64(nx) * ny));
            plane->GetPointData()->SetScalars(ps);

            auto contour = vtkSmartPointer<vtkContourFilter>::New();
            contour->SetInputData(plane);
            const int pct = this->m_kinLevelSlider ? this->m_kinLevelSlider->value() : 50;
            contour->SetValue(0, (pct / 100.0) * this->m_kinematicModelPeak);
            contour->Update();

            auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            mapper->SetInputConnection(contour->GetOutputPort());
            mapper->ScalarVisibilityOff();
            auto actor = vtkSmartPointer<vtkActor>::New();
            actor->SetMapper(mapper);
            double rgb[3] = { 0.25, 0.85, 1.0 };
            if (this->m_kinematicModelActor)
                this->m_kinematicModelActor->GetProperty()->GetColor(rgb);
            actor->GetProperty()->SetColor(rgb[0], rgb[1], rgb[2]);
            actor->GetProperty()->SetLineWidth(2.0);
            actor->GetProperty()->LightingOff();
            actor->SetPosition(0., 0., 0.5);   // nudge in front of the image slice
            actor->PickableOff();
            ren->AddActor(actor);
            this->m_kinematic2dContourActor = actor;
            // Ensure the nudged-forward contour is inside the clip range on the
            // first draw / after a level change.
            ren->ResetCameraClippingRange();
        }
    }
    if (render)
        this->sliceWin->Render();
}

void vtkWindowCube::applyKinematicRepresentation()
{
    if (!this->m_kinematicModelActor || !this->m_kinRepCombo)
        return;
    auto *prop = this->m_kinematicModelActor->GetProperty();
    auto *mapper = vtkPolyDataMapper::SafeDownCast(this->m_kinematicModelActor->GetMapper());
    if (this->m_kinRepCombo->currentIndex() == 0) {   // Wireframe
        layKinematicWire(this->m_kinematicWire, this->m_kinematicContour);
        mapper->SetInputConnection(this->m_kinematicWire->GetOutputPort());
        prop->SetRepresentationToWireframe();
        prop->SetLineWidth(1.5);
        prop->LightingOff();
    } else {                                          // Surface
        mapper->SetInputConnection(this->m_kinematicContour->GetOutputPort());
        prop->SetRepresentationToSurface();
        prop->LightingOn();
        prop->SetSpecular(0.2);
    }
    if (auto *rw = ui->vtkCube->renderWindow())
        rw->Render();
}

void vtkWindowCube::ensureKinematicPanel()
{
    if (this->m_kinematicSettings)
        return;   // built once; reused across overlays

    auto *body = new QWidget(this);
    auto *form = new QFormLayout(body);
    form->setContentsMargins(12, 10, 12, 10);   // as the lasso's block
    // A row that does not fit the Inspector's width puts its control under the
    // label instead of widening the column past the window.
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);

    // Contour level (× peak) — re-`SetValue` on the kept FlyingEdges, no refetch.
    auto *level = new QSlider(Qt::Horizontal, body);
    level->setRange(5, 95);            // percent of peak
    level->setValue(int(kInitialFraction * 100));
    form->addRow(u"Contour level (% peak)"_s, level);
    this->m_kinLevelSlider = level;
    QObject::connect(level, &QSlider::valueChanged, this, [this](int pct) {
        if (this->m_kinematicContour && this->m_kinematicModelPeak > 0.0) {
            this->m_kinematicContour->SetValue(0, (pct / 100.0) * this->m_kinematicModelPeak);
            if (this->m_kinRepCombo && this->m_kinRepCombo->currentIndex() == 0)   // Wireframe
                layKinematicWire(this->m_kinematicWire, this->m_kinematicContour);
            if (auto *rw = ui->vtkCube->renderWindow())
                rw->Render();
        }
        this->updateKinematic2dContour();   // keep the 2-D contour at the same level
    });

    // Opacity.
    auto *opacity = new QSlider(Qt::Horizontal, body);
    opacity->setRange(5, 100);
    opacity->setValue(int(kInitialOpacity * 100));
    form->addRow(u"Opacity (%)"_s, opacity);
    this->m_kinOpacitySlider = opacity;
    QObject::connect(opacity, &QSlider::valueChanged, this, [this](int pct) {
        if (this->m_kinematicModelActor) {
            this->m_kinematicModelActor->GetProperty()->SetOpacity(pct / 100.0);
            if (auto *rw = ui->vtkCube->renderWindow())
                rw->Render();
        }
    });

    // Representation.
    auto *rep = new QComboBox(body);
    rep->addItems({ u"Wireframe"_s, u"Surface"_s });
    rep->setItemData(0, u"Wireframe: the data stays visible through the model"_s, Qt::ToolTipRole);
    rep->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    rep->setMinimumContentsLength(9);
    form->addRow(u"Representation"_s, rep);
    this->m_kinRepCombo = rep;
    QObject::connect(rep, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->applyKinematicRepresentation(); });

    // Colour.
    auto *colorBtn = new QPushButton(u"Colour…"_s, body);
    form->addRow(u"Colour"_s, colorBtn);
    QObject::connect(colorBtn, &QPushButton::clicked, this, [this]() {
        if (!this->m_kinematicModelActor)
            return;
        double rgb[3];
        this->m_kinematicModelActor->GetProperty()->GetColor(rgb);
        const QColor initial = QColor::fromRgbF(rgb[0], rgb[1], rgb[2]);
        const QColor picked = visivo::runColourSheet(this, initial, u"Model colour"_s);
        // The model can be cleared while the sheet is up.
        if (picked.isValid() && this->m_kinematicModelActor) {
            this->m_kinematicModelActor->GetProperty()->SetColor(
                    picked.redF(), picked.greenF(), picked.blueF());
            if (auto *rw = ui->vtkCube->renderWindow())
                rw->Render();
            this->updateKinematic2dContour();   // match the 2-D contour colour
        }
    });

    // 2-D channel-map contour (the model-vs-data diagnostic) — on by default.
    auto *show2d = new QCheckBox(u"Contour on 2D channel maps"_s, body);
    show2d->setChecked(true);
    form->addRow(show2d);
    this->m_kinShow2dCheck = show2d;
    QObject::connect(show2d, &QCheckBox::toggled, this,
                     [this](bool) { this->updateKinematic2dContour(); });

    // Visibility.
    auto *visible = new QCheckBox(u"Show overlay"_s, body);
    visible->setChecked(true);
    form->addRow(visible);
    this->m_kinVisibleCheck = visible;
    QObject::connect(visible, &QCheckBox::toggled, this, [this](bool on) {
        if (this->m_kinematicModelActor) {
            this->m_kinematicModelActor->SetVisibility(on);
            if (auto *rw = ui->vtkCube->renderWindow())
                rw->Render();
        }
    });

    // No Remove button: the overlay is a row of Session Data (right-click ▸ Remove, or Delete).

    this->m_kinematicSettings = body;
}
