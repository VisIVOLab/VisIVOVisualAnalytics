// vtkWindowCube_Fields.cpp
// Several fields of one simulation in one view (issue #525), as a partial class
// of vtkWindowCube.
//
// A PLUTO output or a VBT volume opens one variable per window. This adds the
// other variables of the same run to the window:
//   * 2-D: the slice becomes one picture of all the fields, layered with
//     opacity, added, split at a seam (field A left, field B right) or mirrored
//     about an axis. Each field keeps its own colour map, range, scale and
//     colour bar. The planes of the other fields are read from the backend at
//     the level the window's slice is read at (one plane each), so the memory
//     is a few planes, not volumes.
//   * 3-D: the fields are separate volumes of ONE ray cast (vtkMultiVolume), so
//     they interleave along every ray; each has its own colour and opacity
//     functions and the cast sums their emission and absorption, as the
//     headset's Overlay does in Sum mode. A field is read once, on the grid the
//     window's cube is drawn on (its preview, or the full grid), so a field
//     costs one cube of that size. It needs the local renderer: in Remote the
//     backend draws the box and knows one field.
//
// The arithmetic (the colours' sum and "over", the split layouts, the ramp's
// default) is in FieldOverlay.h; the ramp and the scale position are the
// window's own (fillRampOn, scalePositionOn), so a field's opacity curve is
// built as the window's is.

#include "app/DatasetRelease.h"
#include "vtkWindowCube.h"
#include "theme/DockRowLayout.h"
#include "theme/DockWidgets.h"
#include "FieldSelection.h"
#include "ui_vtkWindowCube.h"

#include "ColorMaps.h"
#include "ColourBarTicks.h"
#include <QDockWidget>
#include "WorkspaceChrome.h"
#include "LayerBlendLut.h"
#include "VolumeColorbar.h"
#include "ColourBarColumn.h"
#include "LutColourBar.h"
#include "CubeLodVolumes.h"
#include "app/BackendClient.h"
#include "app/DatasetName.h"
#include "app/SimulationVolume.h"

#include <vtkCallbackCommand.h>
#include <vtkColorTransferFunction.h>
#include <vtkDataArray.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkImageStack.h>
#include <vtkLookupTable.h>
#include <vtkMultiVolume.h>
#include <vtkPiecewiseFunction.h>
#include <vtkPointData.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkScalarBarActor.h>
#include <vtkTrivialProducer.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStatusBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <QFileInfo>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

using namespace Qt::StringLiterals;
namespace vf = visivo::fields;

namespace {
std::uint64_t nextReadId()
{
    static std::uint64_t counter = 0;
    return ++counter;
}
}   // namespace

SimField::SimField() : readId(nextReadId()) {}
void SimField::renewReadId() { readId = nextReadId(); }
SimField::~SimField() = default;
SimFieldViews::SimFieldViews() = default;
SimFieldViews::~SimFieldViews() = default;

namespace {

/// Planes kept per added field: the one shown and the ones just left.
constexpr int kFieldSliceCache = 6;
/// Voxels read to find a field's default threshold.
constexpr std::size_t kThresholdSample = 262144;
/// Space between neighbouring bars.
constexpr int kBarGap = 6;

/// Colour maps an added field starts with: distinct hues from black, so that
/// the sum of fields (Additive, the 3-D cast) reads as a dye on a base.
const char *defaultMapFor(int extraIndex)
{
    static const char *const kMaps[] = { "PureCyan", "PureMagenta", "PureGreen" };
    return kMaps[std::clamp(extraIndex, 0, 2)];
}

struct FieldOpenResult
{
    QString name;
    QString datasetId;
    QString error;
    visivo::units::PhysicalUnits units;
};

FieldOpenResult openFieldDataset(const QString &url, const QString &token, const QString &session,
                                 const QString &name, const QString &path,
                                 const std::array<int, 3> &dims)
{
    FieldOpenResult r;
    r.name = name;
    BackendClient client(url, token);
    client.setSessionId(session);
    const auto opened = client.openDataset(path);
    if (!opened.valid) {
        r.error = opened.error.isEmpty() ? u"The field could not be opened."_s : opened.error;
        return r;
    }
    // One grid only: the planes and the voxels are laid over this window's.
    if (opened.width != dims[0] || opened.height != dims[1] || opened.depth != dims[2]) {
        r.error = u"%1 is %2 x %3 x %4, not %5 x %6 x %7: fields of one grid only."_s
                          .arg(name).arg(opened.width).arg(opened.height).arg(opened.depth)
                          .arg(dims[0]).arg(dims[1]).arg(dims[2]);
        // Refused: nothing will hold the dataset it just opened (#683).
        QString closeError;
        client.closeDataset(opened.datasetId, closeError);
        return r;
    }
    r.datasetId = opened.datasetId;
    r.units = opened.physicalUnits;
    return r;
}

/// \a img's values through \a lut as RGBA bytes: the image viewer's Additive
/// blend maps its layers the same way (LayerBlendLut.h), clamping to the
/// table's range and leaving no-data pixels transparent.
void mapThroughTable(vtkLookupTable *lut, vtkImageData *img, std::vector<std::uint8_t> &out)
{
    const std::size_t n = static_cast<std::size_t>(img->GetNumberOfPoints());
    out.assign(n * 4, 0);
    if (!lut || img->GetScalarType() != VTK_FLOAT)
        return;
    std::vector<float> scratch;
    visivo::blend::mapThroughTable(lut, static_cast<const float *>(img->GetScalarPointer()), n,
                                   out.data(), scratch);
}

/// A bar: the colours \a colourAt gives over lo..hi on \a mode's scale, five
/// ticks, the field's name, and the threshold when there is one.
void paintFieldBar(VolumeColorbar *bar, const std::function<void(double, double *)> &colourAt,
                   LutScale::Mode mode, double gamma, double lo, double hi, const QString &title,
                   std::optional<double> thresholdPosition, const QString &thresholdCaption)
{
    bar->setFromScale([=](double u) { return LutScale::valueAt(mode, u, lo, hi, gamma); }, colourAt);
    bar->setTitle(title);
    bar->setThreshold(thresholdPosition, thresholdCaption);
}

/// The range of \a f's opacity ramp, the same in the slice and the box: the
/// typed Min and Max, else the field's own range over the volume (autoRampRange:
/// its median to its 99.9th percentile),
/// else \a fallbackLo..\a fallbackHi while the volume has not been read.
std::array<double, 2> rampBounds(const SimField &f, double fallbackLo, double fallbackHi)
{
    double lo = f.lo ? *f.lo : (f.rampRangeKnown ? f.rampRange[0] : fallbackLo);
    double hi = f.hi ? *f.hi : (f.rampRangeKnown ? f.rampRange[1] : fallbackHi);
    // A typed Max below the automatic Min (the median): the typed end stands and
    // the ramp starts lower, at the field's 1st percentile, or at its minimum.
    if (!f.lo && f.hi && f.rampRangeKnown && !(hi > lo)) {
        if (f.rampFloor < hi)
            lo = f.rampFloor;
        else if (f.dataRange[0] < hi)   // below even the 1st percentile: the data's floor
            lo = f.dataRange[0];
    }
    if (!(hi > lo))
        hi = lo + std::max(1e-12, std::abs(lo) * 1e-6);
    return { lo, hi };
}

/// Bars side by side from the right edge: each one's offset is the widths of
/// the bars before it.
void stackBars(const QList<QPointer<VolumeColorbar>> &bars, int firstOffset)
{
    int offset = firstOffset;
    for (const auto &bar : bars) {
        if (!bar || bar->isHidden())
            continue;
        bar->setRightOffset(offset);
        offset += bar->width() + kBarGap;
    }
}

}   // namespace

// ── Helpers on the window's fields ──────────────────────────────────────────

SimField *vtkWindowCube::fieldNamed(const QString &name) const
{
    for (const auto &f : m_fields) {
        if (f->name == name)
            return f.get();
    }
    return nullptr;
}

QString vtkWindowCube::fieldBarTitle(const SimField &f) const
{
    // The unit the field's values are shown in (the window's switch of physical
    // units applies to every field), as the main field's own bar carries it.
    return visivo::units::quantityLabel(
            f.name, visivo::units::columnUnitLabel(f.units, visivo::units::valueColumn(),
                                                   m_showPhysical, QString()));
}

QString vtkWindowCube::mainFieldName() const
{
    // The name the other fields carry: the run's own list names this window's
    // field too (the file may be called data.0000 for every variable).
    for (const auto &sibling : m_siblingFieldList) {
        if (sibling.second == this->filepath)
            return sibling.first;
    }
    return visivo::isFieldReference(this->filepath) ? visivo::fieldNames().value(this->filepath)
                                                    : QFileInfo(this->filepath).completeBaseName();
}

QList<QPair<QString, QString>> vtkWindowCube::fieldsToAdd() const
{
    QList<QPair<QString, QString>> out;
    for (const auto &sibling : m_siblingFieldList) {
        if (sibling.second == this->filepath || this->fieldNamed(sibling.first))
            continue;
        out << sibling;
    }
    return out;
}

QString vtkWindowCube::whyNoFieldCanBeAdded() const
{
    if (!m_simulationVolume || m_siblingFieldList.size() < 2)
        return u"This dataset has no other field of the same run."_s;
    if (int(m_fields.size()) + 1 >= vf::kMaxFields)
        return u"At most %1 fields in one view, this one included."_s.arg(vf::kMaxFields);
    if (this->fieldsToAdd().isEmpty())
        return u"Every other field is in the view already."_s;
    return {};
}

vtkImageData *vtkWindowCube::sliceFrameImage() const
{
    if (m_fieldViews && m_fieldViews->compositeShown && m_fieldViews->compositeImage)
        return m_fieldViews->compositeImage;
    return vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0));
}

QString vtkWindowCube::fieldSliceKey(int index) const
{
    return u"%1:%2"_s.arg(visivo::simvol::axisLetter(m_sliceAxis)).arg(index);
}

// ── Adding and removing ─────────────────────────────────────────────────────

void vtkWindowCube::addFieldFromMenu()
{
    const QString why = this->whyNoFieldCanBeAdded();
    if (!why.isEmpty()) {
        this->statusBar()->showMessage(why, 6000);
        return;
    }
    QMenu menu(this);
    for (const auto &f : this->fieldsToAdd()) {
        QAction *a = menu.addAction(f.first);
        a->setData(f.second);
    }
    if (QAction *chosen = menu.exec(QCursor::pos()))
        this->addField(chosen->text(), chosen->data().toString());
}

void vtkWindowCube::addField(const QString &name, const QString &path)
{
    const QString why = this->whyNoFieldCanBeAdded();
    if (!why.isEmpty() || this->fieldNamed(name)) {
        if (!why.isEmpty())
            this->statusBar()->showMessage(why, 6000);
        return;
    }
    // A variable a pane already shows is read: it joins the combined view as it is, and
    // is not opened a second time (#798).
    std::unique_ptr<SimField> field;
    for (auto it = m_paneVars.begin(); it != m_paneVars.end(); ++it) {
        if ((*it)->name == name) {
            field = std::move(*it);
            m_paneVars.erase(it);
            break;
        }
    }
    const bool alreadyRead = field != nullptr;
    if (!field) {
        field = std::make_unique<SimField>();
        field->name = name;
        field->path = path;
        field->opening = true;
    }
    field->colourMap = QString::fromLatin1(defaultMapFor(int(m_fields.size())));
    if (!field->lut)
        field->lut = vtkSmartPointer<vtkLookupTable>::New();
    SimField *added = field.get();
    m_fields.push_back(std::move(field));
    // Its Session Data row (the FIELD chip) exists, and the settings of the field
    // just added are the ones the dock shows.
    const QString row = this->ensureFieldRow(name, path, 0);
    m_wantedField = name;
    this->rebuildFieldsPanel();
    if (!row.isEmpty() && m_workspaceChrome)
        m_workspaceChrome->selectSessionProduct(row);
    if (alreadyRead) {
        // Its dataset is open (or still opening: finishFieldOpen carries on from there).
        if (!added->datasetId.isEmpty()) {
            this->statusBar()->showMessage(u"Field %1 added."_s.arg(name), 4000);
            this->requestFieldSlices();
            this->fetchFieldVolume(*added);
        }
        return;
    }
    this->statusBar()->showMessage(u"Adding the field %1..."_s.arg(name));
    this->openFieldAsync(name, path);
}

void vtkWindowCube::openFieldAsync(const QString &name, const QString &path)
{
    SimField *field = this->variableNamed(name);
    if (!field)
        return;
    field->opening = true;
    const std::uint64_t askedId = field->readId;
    // Opened on the backend as its own dataset (one cube per field), in this
    // window's session; its planes and voxels come once it is.
    // The watcher belongs to the application, not to the window: a window
    // closed while the field opens still gets to close what the worker opened
    // (a child watcher would die with the window and the result be lost, #683).
    auto *watcher = new QFutureWatcher<FieldOpenResult>(qApp);
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken,
                  sessionId = this->remoteSessionId;
    const QPointer<vtkWindowCube> self(this);
    connect(watcher, &QFutureWatcher<FieldOpenResult>::finished, watcher,
            [self, watcher, askedId, url, token, sessionId]() {
        const FieldOpenResult r = watcher->result();
        watcher->deleteLater();
        SimField *f = self ? self->variableNamed(r.name) : nullptr;
        if (!f || f->readId != askedId) {
            // The window or the field is gone (or the field was removed and
            // added again): the dataset the worker opened has no owner (#683).
            visivo::closeDatasetInBackground(url, token, sessionId, r.datasetId);
            return;
        }
        f->opening = false;
        if (!r.error.isEmpty()) {
            self->statusBar()->showMessage(r.error, 9000);
            self->m_variableErrors.insert(r.name, r.error);
            self->discardVariable(r.name);
            return;
        }
        const bool combined = self->fieldNamed(r.name) != nullptr;
        self->finishFieldOpen(*f, r.datasetId, r.units);
        if (combined)
            self->statusBar()->showMessage(u"Field %1 added."_s.arg(r.name), 4000);
    });
    watcher->setFuture(QtConcurrent::run(
            &openFieldDataset, this->remoteBackendUrl, this->remoteBackendToken,
            this->remoteSessionId, name, path,
            std::array<int, 3>{ this->remoteDatasetWidth, this->remoteDatasetHeight,
                                this->remoteDatasetDepth }));
}

void vtkWindowCube::finishFieldOpen(SimField &f, const QString &datasetId,
                                    const visivo::units::PhysicalUnits &units)
{
    f.opening = false;
    f.datasetId = datasetId;
    this->holdBackendDataset(datasetId);   // closed when the field is let go
    f.units = units;
    // The values come in the units this window shows, as its own field's do.
    BackendClient::setDisplayValueScale(
            f.datasetId, visivo::units::columnScale(f.units, visivo::units::valueColumn(),
                                                    this->m_showPhysical));
    // In the combined view: its planes and its voxels. In a pane: its plane.
    if (this->fieldNamed(f.name)) {
        this->requestFieldSlices();
        this->fetchFieldVolume(f);
    }
    this->requestVariablePlanes();
}

void vtkWindowCube::resetMainFieldLookWhenAlone()
{
    if (!m_fields.empty())
        return;
    m_mainFieldShown = true;
    m_mainFieldOpacity = 1.0;
    m_mainFieldBarShown = true;
}

void vtkWindowCube::removeField(const QString &name, bool keepForPanes)
{
    for (auto it = m_fields.begin(); it != m_fields.end(); ++it) {
        if ((*it)->name != name)
            continue;
        if ((*it)->bar3d)
            (*it)->bar3d->deleteLater();
        if ((*it)->bar2d)
            (*it)->bar2d->deleteLater();
        std::unique_ptr<SimField> gone = std::move(*it);
        m_fields.erase(it);
        if (keepForPanes && !gone->datasetId.isEmpty()
            && this->variablesInPanes().contains(name)) {
            // A pane still shows it: it stays read, for the pane alone (#798). The
            // voxels and the box's functions of the combined view go.
            gone->volumeImage = nullptr;
            gone->source = nullptr;
            gone->volume = nullptr;
            gone->property = nullptr;
            gone->colours = nullptr;
            gone->ramp = nullptr;
            gone->volumeError = false;
            gone->rampRangeKnown = false;
            // A voxel read still out is dropped now (no combined view to take it): the record
            // is not "opening", so adding it again reads the voxels.
            gone->opening = false;
            gone->renewReadId();
            // The plane reads still out are dropped with the id: asked again, or the pane
            // would wait for an answer that never comes.
            gone->sliceInFlight.clear();
            m_paneVars.push_back(std::move(gone));
            this->requestVariablePlanes();
        } else {
            // The field's cube on the backend goes with it (#683); its planes and
            // volume are freed with the SimField.
            const QString fieldDataset = gone->datasetId;
            gone.reset();
            this->releaseBackendDataset(fieldDataset);
        }
        // A pane that showed it (even one whose read was still opening) asks again, or says why not.
        this->queueVariableReconcile();
        break;
    }
    // Alone again, this window's variable is the whole view: its tick, weight and bar
    // switch are no longer shown, so they go back to their start (they would hide the
    // slice's colour bar, or a layer, with no control left to undo it).
    this->resetMainFieldLookWhenAlone();
    this->rebuildFieldVolumes();
    this->updateFieldComposite();
    this->rebuildFieldsPanel();
    this->refreshVolumeColorbar();
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

void vtkWindowCube::fieldLookChanged(SimField *field, bool rebuild3d)
{
    if (field && field->volumeImage) {
        this->buildFieldVolume(*field);
        if (rebuild3d)
            this->rebuildFieldVolumes();
    } else if (rebuild3d) {
        this->rebuildFieldVolumes();
    }
    this->updateFieldComposite();
    this->refreshVolumeColorbar();
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

// ── 2-D: one picture of the fields ──────────────────────────────────────────

bool vtkWindowCube::fieldComposite2dWanted() const
{
    return m_simulationVolume && m_fieldViews && !m_fields.empty()
            && m_sliceBackdropProductId.isEmpty();
}

void vtkWindowCube::fieldsFollowSlice()
{
    if (m_fields.empty() || !m_fieldViews)
        return;
    this->updateFieldComposite();
}

void vtkWindowCube::requestFieldSlices()
{
    if (!this->fieldComposite2dWanted() || this->m_displayedSliceIndex < 0)
        return;
    const int index = this->m_displayedSliceIndex;
    const QString key = this->fieldSliceKey(index);
    const QString axis = visivo::simvol::axisLetter(m_sliceAxis);
    for (const auto &f : m_fields) {
        if (!f->shown || f->datasetId.isEmpty() || f->slices.contains(key)
            || f->sliceInFlight.contains(key))
            continue;
        this->fetchFieldSlice(*f, key, index, axis);
    }
}

void vtkWindowCube::fetchFieldSlice(SimField &f, const QString &key, int index, const QString &axis)
{
    f.sliceInFlight.insert(key);
    auto *watcher = new QFutureWatcher<RemoteCubeSliceResult>(this);
    const QString name = f.name;
    const std::uint64_t askedId = f.readId;
    connect(watcher, &QFutureWatcher<RemoteCubeSliceResult>::finished, this,
            [this, watcher, name, key, askedId]() {
                const RemoteCubeSliceResult result = watcher->result();
                watcher->deleteLater();
                SimField *field = this->variableNamed(name);
                // Removed, or asked in the units shown before a switch (as the
                // window's own planes are): nothing of it is kept, and the
                // in-flight mark is left to whoever asked again.
                if (!field
                    || !vf::readIsCurrent(askedId, field->readId, result.valueScale,
                                          BackendClient::displayValueScale(field->datasetId)))
                    return;
                field->sliceInFlight.remove(key);
                this->applyFieldSliceResult(name, result);
            });
    // The field's dataset stays open until the read returns, whatever
    // happens to the field or the window meanwhile.
    const auto lease = visivo::DatasetWorkerLease::take(
            this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
            { f.datasetId });
    watcher->setFuture(QtConcurrent::run(
            [lease, url = this->remoteBackendUrl, id = f.datasetId, index,
             session = this->remoteSessionId, token = this->remoteBackendToken, axis]() {
                return fetchRemoteFieldSlice(url, id, index, session, token, axis);
            }));
}

void vtkWindowCube::applyFieldSliceResult(const QString &name, const RemoteCubeSliceResult &result)
{
    SimField *f = this->variableNamed(name);
    if (!f)
        return;
    if (!result.valid || !result.imageData) {
        this->statusBar()->showMessage(u"The plane of %1 could not be read: %2"_s.arg(
                                               name, result.errorMessage), 8000);
        // A pane with nothing of the variable yet says so, rather than reading "Reading…" for good.
        const QString row = m_fieldProductIds.value(f->path);
        if (!row.isEmpty() && !m_products2d.contains(row) && this->variablesInPanes().contains(name)) {
            m_variableErrors.insert(name, result.errorMessage);
            for (int i = 0; i < 4; ++i)
                if (m_slots[i].view == PaneView{ ViewId::Product, row })
                    this->mountView(i);
        }
        return;
    }
    const QString key = u"%1:%2"_s.arg(visivo::simvol::axisLetter(result.axis)).arg(result.index);
    f->slices.insert(key, result.imageData);
    f->sliceOrder.removeAll(key);
    f->sliceOrder << key;
    while (f->sliceOrder.size() > kFieldSliceCache)
        f->slices.remove(f->sliceOrder.takeFirst());
    if (key == this->fieldSliceKey(this->m_displayedSliceIndex)) {
        if (this->fieldNamed(name))
            this->updateFieldComposite();
        this->applyVariablePlane(*f);
    }
}

int vtkWindowCube::fieldSeamColumn(int width, double origin, double stride) const
{
    const int axis = this->slicePlaneAxes()[0];
    const double crval = this->remoteDatasetCrval[axis];
    const double crpix = this->remoteDatasetCrpix[axis];
    const double cdelt = this->remoteDatasetCdelt[axis];
    const auto pixelOf = [&](double code) {
        return (code - crval) / cdelt + crpix - 1.0;
    };
    if (!(cdelt != 0.0) || !std::isfinite(cdelt))
        return width / 2;
    double fullIndex;
    if (m_fieldSeam) {
        // Typed in the units shown; the file's coordinates are in code units.
        const double factor = m_axisUnits.factor[std::size_t(axis)];
        fullIndex = pixelOf(*m_fieldSeam / (factor != 0.0 ? factor : 1.0));
    } else if (m_fieldLayout == vf::Layout::Mirrored) {
        // The axis of an axisymmetric run is x = 0 when the grid holds it, else
        // the grid's own edge.
        const double zero = pixelOf(0.0);
        fullIndex = std::isfinite(zero) ? zero : -0.5;
    } else {
        return width / 2;
    }
    return vf::seamColumnFromIndex(fullIndex, origin, stride);
}

void vtkWindowCube::setFieldCompositeVisible(bool on)
{
    if (!m_fieldViews)
        return;
    SimFieldViews &v = *m_fieldViews;
    const bool changed = v.compositeShown != on;
    v.compositeShown = on;
    if (v.composite)
        v.composite->SetVisibility(on ? 1 : 0);
    if (v.base)
        v.base->SetVisibility(on ? 0 : 1);
    this->m_sliceBar->setShown(!on && m_colourBarsShown && m_mainFieldBarShown);
    if (on)
        this->hideSliceDetail();
    if (changed) {
        // The frame the pane fits and the axes follow what is drawn.
        this->layout2dPaneFor(/*slice=*/true, /*force=*/true);
    }
    this->refreshFieldBars2d();
    if (this->sliceWin)
        this->sliceWin->Render();
}

void vtkWindowCube::updateFieldComposite()
{
    if (!this->fieldComposite2dWanted()) {
        this->setFieldCompositeVisible(false);
        return;
    }
    auto *mainImage =
            vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0));
    if (!mainImage || this->m_displayedSliceIndex < 0) {
        this->setFieldCompositeVisible(false);
        return;
    }
    // Which extra fields take part, and whether their planes are here.
    const QString key = this->fieldSliceKey(this->m_displayedSliceIndex);
    int extrasShown = 0;
    bool missing = false;
    for (const auto &f : m_fields) {
        if (!f->shown)
            continue;
        ++extrasShown;
        if (f->datasetId.isEmpty() || !f->slices.contains(key))
            missing = true;
    }
    if (extrasShown == 0) {
        // Nothing to combine: the window's own slice, as ever.
        this->setFieldCompositeVisible(false);
        return;
    }
    if (missing) {
        this->requestFieldSlices();
        // The window's own slice is on screen until every plane is here; an
        // older picture would show another plane than the slider says.
        this->setFieldCompositeVisible(false);
        return;
    }

    int dims[3] = { 0, 0, 0 };
    mainImage->GetDimensions(dims);
    const std::size_t pixels = std::size_t(dims[0]) * std::size_t(dims[1]);

    struct Layer
    {
        std::vector<std::uint8_t> rgba;
        double opacity{ 1.0 };
    };
    std::vector<Layer> layers;
    if (m_mainFieldShown) {
        Layer l;
        l.opacity = m_mainFieldOpacity;
        mapThroughTable(this->lutSlice, mainImage, l.rgba);
        layers.push_back(std::move(l));
    }
    for (const auto &f : m_fields) {
        if (!f->shown)
            continue;
        vtkImageData *img = f->slices.value(key);
        int d[3] = { 0, 0, 0 };
        img->GetDimensions(d);
        const double *fo = img->GetOrigin(), *fs = img->GetSpacing();
        const double *mo = mainImage->GetOrigin(), *ms = mainImage->GetSpacing();
        if (d[0] != dims[0] || d[1] != dims[1] || std::abs(fo[0] - mo[0]) > 1e-9
            || std::abs(fo[1] - mo[1]) > 1e-9 || std::abs(fs[0] - ms[0]) > 1e-9
            || std::abs(fs[1] - ms[1]) > 1e-9) {
            this->statusBar()->showMessage(
                    u"%1's plane is %2 x %3 pixels, not %4 x %5 as this window's: not combined."_s
                            .arg(f->name).arg(d[0]).arg(d[1]).arg(dims[0]).arg(dims[1]), 8000);
            this->setFieldCompositeVisible(false);
            return;
        }
        // The table: typed Min/Max, else this plane's range (kept while the
        // range is locked, as the window's own slice does).
        double lo = 0.0, hi = 1.0;
        const bool typed = f->lo && f->hi;
        if (typed) {
            lo = *f->lo;
            hi = *f->hi;
        } else if (this->m_sliceRangeLocked && f->sliceRangeKnown) {
            lo = f->sliceRange[0];
            hi = f->sliceRange[1];
        } else {
            double r[2] = { 0.0, 1.0 };
            if (vtkDataArray *s = img->GetPointData()->GetScalars())
                s->GetFiniteRange(r, 0);
            lo = f->lo.value_or(r[0]);
            hi = f->hi.value_or(r[1]);
        }
        if (f->scale == LutScale::Mode::Log && !typed) {
            const double floorValue = LutScale::sampledPositiveFloor(img);
            if (floorValue > 0.0)
                lo = floorValue;
        }
        if (!(hi > lo))
            hi = lo + std::max(1e-12, std::abs(lo) * 1e-6);
        f->sliceRange = { lo, hi };
        f->sliceRangeKnown = true;
        LutScale::build(f->lut, f->colourMap.toStdString(), f->scale, lo, hi, f->scaleGamma);
        f->lut->SetNanColor(0., 0., 0., 0.);
        Layer l;
        l.opacity = f->opacity;
        mapThroughTable(f->lut, img, l.rgba);
        // Opacity by value (Layered, Additive): the pixel's alpha follows its
        // value, so a field fades into the ones below instead of ending in an
        // edge. Split and Mirrored draw each half as it is.
        const bool rampDrawn = f->byValue.on && img->GetScalarType() == VTK_FLOAT
                && (m_fieldLayout == vf::Layout::Layered
                    || m_fieldLayout == vf::Layout::Additive);
        if (rampDrawn) {
            const auto rb = rampBounds(*f, lo, hi);
            vf::applyOpacityRamp(l.rgba.data(),
                                 static_cast<const float *>(img->GetScalarPointer()),
                                 std::size_t(img->GetNumberOfPoints()), f->byValue, rb[0], rb[1],
                                 f->threshold.has_value(), f->threshold.value_or(0.0));
        } else if (m_fieldLayout == vf::Layout::Layered && !layers.empty()
                   && img->GetScalarType() == VTK_FLOAT) {
            // Without the ramp, over another field the quiet part of this one
            // lets the field below show (its lowest colour would cover it).
            vf::clearBelowLimit(l.rgba.data(),
                                static_cast<const float *>(img->GetScalarPointer()),
                                std::size_t(img->GetNumberOfPoints()), lo,
                                f->threshold.has_value(), f->threshold.value_or(0.0));
        }
        layers.push_back(std::move(l));
    }
    if (layers.empty()) {
        this->setFieldCompositeVisible(false);
        return;
    }

    // The composite's pixels and where they sit on the slice's frame.
    vf::Layout layout = m_fieldLayout;
    if (vf::usesHalves(layout) && layers.size() < 2)
        layout = vf::Layout::Layered;
    std::vector<visivo::blend::Rgba8> out;
    int outWidth = dims[0];
    int indexOffset = 0;
    if (vf::usesHalves(layout)) {
        const int seam = this->fieldSeamColumn(dims[0], mainImage->GetOrigin()[0],
                                               mainImage->GetSpacing()[0]);
        const vf::SplitLayout split = vf::splitLayout(dims[0], seam, layout == vf::Layout::Mirrored);
        outWidth = split.outWidth;
        indexOffset = split.indexOffset;
        out.resize(std::size_t(std::max(0, outWidth)) * std::size_t(dims[1]));
        vf::composeSplit(split, layers[0].rgba.data(), layers[1].rgba.data(), layers[0].opacity,
                         layers[1].opacity, dims[1], out.data());
    } else {
        out.resize(pixels);
        std::vector<vf::ColourLayer> colour;
        for (const Layer &l : layers)
            colour.push_back({ l.rgba.data(), l.opacity });
        vf::compose(layout, colour, pixels, out.data());
    }
    if (outWidth <= 0) {
        // The axis lies at or beyond the slice's right edge: no side is left to
        // mirror. Say so, rather than the window's own slice silently staying.
        if (layout == vf::Layout::Mirrored) {
            this->statusBar()->showMessage(
                    u"Mirrored: the axis is outside this slice, so there is nothing to reflect. "
                    u"Move the axis into the slice (the seam / axis box) or pick another layout."_s,
                    8000);
        }
        this->setFieldCompositeVisible(false);
        return;
    }

    // One RGBA picture on the slice's own frame: the right half keeps its place
    // when mirrored, so everything drawn in plane pixels still lands.
    SimFieldViews &v = *m_fieldViews;
    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, outWidth - 1, 0, dims[1] - 1, 0, 0);
    const double *origin = mainImage->GetOrigin();
    const double *spacing = mainImage->GetSpacing();
    image->SetOrigin(origin[0] + indexOffset * spacing[0], origin[1], origin[2]);
    image->SetSpacing(spacing[0], spacing[1], spacing[2]);
    image->AllocateScalars(VTK_UNSIGNED_CHAR, 4);
    std::memcpy(image->GetScalarPointer(), out.data(), out.size() * sizeof(visivo::blend::Rgba8));

    bool geometryChanged = !v.compositeImage;
    if (v.compositeImage) {
        double a[6], b[6];
        v.compositeImage->GetBounds(a);
        image->GetBounds(b);
        for (int i = 0; i < 6; ++i)
            geometryChanged = geometryChanged || std::abs(a[i] - b[i]) > 1e-9;
    }
    v.compositeImage = image;
    if (!v.composite) {
        vtkNew<vtkImageSliceMapper> mapper;
        mapper->SetInputData(image);
        v.composite = vtkSmartPointer<vtkImageSlice>::New();
        v.composite->SetMapper(mapper);
        v.composite->GetProperty()->SetInterpolationTypeToNearest();
        v.composite->GetProperty()->SetLayerNumber(2);
        v.composite->PickableOff();
        if (v.stack)
            v.stack->AddImage(v.composite);
    } else if (auto *mapper = vtkImageSliceMapper::SafeDownCast(v.composite->GetMapper())) {
        mapper->SetInputData(image);
    }
    const bool wasShown = v.compositeShown;
    this->setFieldCompositeVisible(true);
    if (wasShown && geometryChanged)
        this->layout2dPaneFor(/*slice=*/true, /*force=*/true);
    this->refreshFieldBars2d();
    if (this->sliceWin)
        this->sliceWin->Render();
}

void vtkWindowCube::setColourBarsShown(bool on)
{
    m_colourBarsShown = on;
    // The window's own bar yields to the fields' composite while that is drawn.
    const bool composite = m_fieldViews && m_fieldViews->compositeShown;
    this->m_sliceBar->setShown(on && !composite && m_mainFieldBarShown);
    if (this->m_momentBar) {
        this->m_momentBar->setShown(on);
        this->layout2dPaneFor(/*slice=*/false, /*force=*/false);   // its strip follows the bar
    }
    this->refreshFieldBars2d();
    if (this->sliceWin)
        this->sliceWin->Render();
    if (this->momentWin)
        this->momentWin->Render();
}

void vtkWindowCube::refreshFieldBars2d()
{
    if (!m_fieldViews)
        return;
    SimFieldViews &v = *m_fieldViews;
    const bool on = v.compositeShown && m_colourBarsShown;
    const auto ensure = [this](QPointer<VolumeColorbar> &bar) {
        if (!bar) {
            bar = new VolumeColorbar(this);
            bar->hide();
            bar->attachTo(ui->vtkImage);
        }
    };
    QList<QPointer<VolumeColorbar>> order;
    if (on && m_mainFieldShown && m_mainFieldBarShown) {
        ensure(v.mainBar2d);
        const double *r = this->lutSlice->GetRange();
        paintFieldBar(
                v.mainBar2d,
                [this](double value, double *rgb) { this->lutSlice->GetColor(value, rgb); },
                this->m_sliceScaleMode, this->m_sliceScaleGamma, r[0], r[1],
                visivo::units::quantityLabel(this->mainFieldName(), this->m_brightnessUnit),
                std::nullopt, QString());
        v.mainBar2d->show();
        order << v.mainBar2d;
    } else if (v.mainBar2d) {
        v.mainBar2d->hide();
    }
    for (const auto &f : m_fields) {
        if (on && f->shown && f->barShown && f->sliceRangeKnown) {
            ensure(f->bar2d);
            vtkLookupTable *lut = f->lut;
            paintFieldBar(
                    f->bar2d, [lut](double value, double *rgb) { lut->GetColor(value, rgb); },
                    f->scale, f->scaleGamma, f->sliceRange[0], f->sliceRange[1],
                    this->fieldBarTitle(*f), std::nullopt, QString());
            f->bar2d->show();
            order << f->bar2d;
        } else if (f->bar2d) {
            f->bar2d->hide();
        }
    }
    stackBars(order, 0);
    // The strip right of the image is as wide as the bars in it.
    this->layout2dPaneFor(/*slice=*/true, /*force=*/false);
}

// ── 3-D: fields in one box ──────────────────────────────────────────────────

bool vtkWindowCube::fieldsDrawn3d() const
{
    return m_fieldViews && m_fieldViews->multiInRenderer && m_fieldViews->multi;
}

bool vtkWindowCube::fieldCastVisible() const
{
    return this->fieldsDrawn3d() && m_fieldViews->multi->GetVisibility() != 0;
}

void vtkWindowCube::fetchFieldVolume(SimField &field)
{
    if (field.datasetId.isEmpty() || field.opening || field.volumeImage)
        return;
    if (this->m_effectiveRenderMode == RenderMode::Remote) {
        // The backend draws the box in Remote, and knows one field.
        this->statusBar()->showMessage(
                u"%1 is in the 2-D view; the 3-D box needs the local renderer (View > Render Mode)."_s
                        .arg(field.name), 9000);
        return;
    }
    if (this->m_lod && this->m_lod->active()) {
        this->statusBar()->showMessage(
                u"Clear the refined box to draw %1 in the 3-D box."_s.arg(field.name), 9000);
        return;
    }
    auto *main = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    int dims[3] = { 0, 0, 0 };
    if (main)
        main->GetDimensions(dims);
    // Not drawn yet (the placeholder), or only one voxel: the cube's arrival
    // (applyCubeOpenResult) brings the field's voxels.
    if (!main || !this->m_initialThresholdApplied || dims[0] < 2 || dims[1] < 2 || dims[2] < 2)
        return;
    field.opening = true;
    field.volumeError = false;
    std::optional<std::array<int, 6>> roi;
    if (this->usingHighResCube)
        roi = this->currentRemoteRoi;
    auto *watcher = new QFutureWatcher<RemoteFieldVolumeResult>(this);
    const std::uint64_t askedId = field.readId;
    connect(watcher, &QFutureWatcher<RemoteFieldVolumeResult>::finished, this,
            [this, watcher, askedId]() {
                const RemoteFieldVolumeResult r = watcher->result();
                watcher->deleteLater();
                this->applyFieldVolumeResult(r, askedId);
            });
    this->statusBar()->showMessage(u"Reading %1 for the 3-D box..."_s.arg(field.name));
    const auto lease = visivo::DatasetWorkerLease::take(
            this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
            { field.datasetId });
    watcher->setFuture(QtConcurrent::run(
            [lease, url = this->remoteBackendUrl, session = this->remoteSessionId,
             token = this->remoteBackendToken, name = field.name, id = field.datasetId,
             d = std::array<int, 3>{ dims[0], dims[1], dims[2] }, roi,
             stride = std::max(1, this->m_previewStride)]() {
                return fetchRemoteFieldVolume(url, session, token, name, id, d, roi, stride);
            }));
}

void vtkWindowCube::applyFieldVolumeResult(const RemoteFieldVolumeResult &result,
                                           std::uint64_t askedId)
{
    SimField *f = this->fieldNamed(result.name);
    if (!f || f->readId != askedId)
        return;   // removed meanwhile, or asked before a switch of units (which asked again)
    f->opening = false;
    if (!vf::readIsCurrent(askedId, f->readId, result.valueScale,
                           BackendClient::displayValueScale(f->datasetId))) {
        // The units changed without the field being told: read again in them.
        this->fetchFieldVolume(*f);
        return;
    }
    if (!result.valid || !result.image) {
        f->volumeError = true;
        this->statusBar()->showMessage(
                u"%1 is not in the 3-D box: %2"_s.arg(result.name, result.errorMessage), 10000);
        this->rebuildFieldVolumes();
        return;
    }
    // The cube may have changed grid while this was read: then it was read for
    // the old one, and is read again.
    auto *main = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    int md[3] = { 0, 0, 0 }, fd[3] = { 0, 0, 0 };
    if (main)
        main->GetDimensions(md);
    result.image->GetDimensions(fd);
    if (!main || md[0] != fd[0] || md[1] != fd[1] || md[2] != fd[2]) {
        this->fetchFieldVolume(*f);
        return;
    }
    // On the cube's own frame, and its scalars named alike (the cast reads one
    // name from every input).
    result.image->SetOrigin(main->GetOrigin());
    result.image->SetSpacing(main->GetSpacing());
    if (vtkDataArray *src = main->GetPointData()->GetScalars()) {
        if (vtkDataArray *dst = result.image->GetPointData()->GetScalars())
            dst->SetName(src->GetName());
    }
    const bool first = !f->scaleChosen;
    f->scaleChosen = true;
    f->volumeImage = result.image;
    f->dataRange = result.visibleRange;
    f->sentinel = result.invisibleSentinel;

    // The ramp starts at a high quantile of the field's own voxels.
    {
        const std::size_t n = static_cast<std::size_t>(result.image->GetNumberOfPoints());
        std::size_t step = std::max<std::size_t>(1, n / kThresholdSample);
        if (step > 1)
            step |= 1;   // odd: no lock-step with the rows' length
        const float *p = static_cast<const float *>(result.image->GetScalarPointer());
        std::vector<float> sample;
        sample.reserve(n / step + 1);
        for (std::size_t i = 0; i < n; i += step) {
            if (std::isfinite(p[i]) && p[i] >= f->dataRange[0])   // not the blank sentinel
                sample.push_back(p[i]);
        }
        const double q = vf::quantile(sample, vf::kDefaultThresholdQuantile);
        f->defaultThreshold = std::isfinite(q) ? q : f->dataRange[0];
        // The ramp's own range, for the slice and the box alike.
        f->rampRange = vf::autoRampRange(sample, f->dataRange);
        f->rampFloor = vf::autoRampFloor(sample, f->dataRange[0]);
        f->rampRangeKnown = true;
    }
    // The scale a field opens with, once: log for a positive field over three decades.
    // (The opacity ramp stays Linear: it is a choice of its own, and over decades a
    // Log ramp makes the box nearly opaque.)
    if (first && vf::prefersLog(f->dataRange[0], f->dataRange[1])) {
        f->scale = LutScale::Mode::Log;
    }
    // A slice that arrived before the volume used the plane's range for the ramp.
    this->updateFieldComposite();

    if (!f->source)
        f->source = vtkSmartPointer<vtkTrivialProducer>::New();
    f->source->SetOutput(f->volumeImage);
    this->buildFieldVolume(*f);
    this->rebuildFieldVolumes();
    this->rebuildFieldsPanel();
    const double mb = double(result.image->GetNumberOfPoints()) * 4.0 / (1024.0 * 1024.0);
    this->statusBar()->showMessage(u"%1 is in the 3-D box (%2 MB)."_s.arg(f->name).arg(mb, 0, 'f', 1),
                                   6000);
    this->refreshVolumeColorbar();
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

void vtkWindowCube::buildFieldVolume(SimField &f)
{
    if (!f.volumeImage)
        return;
    if (!f.colours) {
        f.colours = vtkSmartPointer<vtkColorTransferFunction>::New();
        f.ramp = vtkSmartPointer<vtkPiecewiseFunction>::New();
        f.property = vtkSmartPointer<vtkVolumeProperty>::New();
        f.volume = vtkSmartPointer<vtkVolume>::New();
        f.property->SetColor(f.colours);
        f.property->SetScalarOpacity(f.ramp);
        f.property->SetInterpolationTypeToLinear();
        f.property->ShadeOff();
        f.volume->SetProperty(f.property);
    }
    // The unit distance the opacity function is defined on: by value, the box's
    // longest edge (the ramp is then the opacity of a ray across the box, so the
    // box fades where the field is faint); else the window's own, as before.
    if (f.byValue.on && f.volumeImage) {
        double b[6];
        f.volumeImage->GetBounds(b);
        const double edge = std::max({ b[1] - b[0], b[3] - b[2], b[5] - b[4] });
        f.property->SetScalarOpacityUnitDistance(vf::boxOpacityUnitDistance(edge));
    } else if (vtkVolumeProperty *main = this->volume->GetProperty()) {
        f.property->SetScalarOpacityUnitDistance(main->GetScalarOpacityUnitDistance());
    }
    double lo = f.lo.value_or(f.dataRange[0]);
    double hi = f.hi.value_or(f.dataRange[1]);
    if (!(hi > lo))
        hi = lo + std::max(1e-12, std::abs(lo) * 1e-6);
    // The opacity ramp has the slice's range (rampBounds), not the colours': a
    // Log colour stretch floors only the colours.
    const auto rb = rampBounds(f, lo, hi);
    const double rampLo = rb[0], rampHi = rb[1];
    if (f.scale == LutScale::Mode::Log) {
        const auto r = LutScale::rangeFor(LutScale::Mode::Log, lo, hi);
        lo = r[0];
        hi = r[1];
    }
    // Colours: the map over Min..Max on the field's scale, as the window's own.
    vtkNew<vtkLookupTable> lut;
    LutScale::build(lut, f.colourMap.toStdString(), f.scale, lo, hi, f.scaleGamma);
    ColorMaps::SetColorTransferFunction(lut, f.colours);

    // Opacity, all of it scaled by the field's opacity, the sentinel transparent.
    // By value: the same ramp as the slice's per-pixel alpha (rampNodes); else
    // the window's ramp from the threshold.
    std::vector<std::pair<double, double>> nodes;
    nodes.emplace_back(f.sentinel, 0.0);
    if (f.byValue.on) {
        for (const auto &n : vf::boxOpacityNodes(
                     vf::rampNodes(f.byValue, rampLo, rampHi, f.threshold, f.dataRange[0]))) {
            if (n.first > f.sentinel)
                nodes.push_back(n);
        }
    } else {
        const double threshold = std::clamp(f.threshold.value_or(f.defaultThreshold), lo, hi);
        vtkNew<vtkPiecewiseFunction> shape;
        fillRampOn(shape, f.scale, f.scaleGamma, threshold, lo, hi);
        for (int i = 0; i < shape->GetSize(); ++i) {
            double node[4];
            shape->GetNodeValue(i, node);
            nodes.emplace_back(node[0], node[1]);
        }
    }
    vf::scaleOpacityNodes(nodes, f.opacity);
    if (f.byValue.on)
        vf::zeroUncorrectedOpacity(nodes);   // the box-wide unit distance only corrects larger ones
    f.ramp->RemoveAllPoints();
    for (const auto &n : nodes)
        f.ramp->AddPoint(n.first, n.second);
}

void vtkWindowCube::rebuildFieldVolumes()
{
    if (!m_fieldViews)
        return;
    SimFieldViews &v = *m_fieldViews;
    auto *rw = ui->vtkCube->renderWindow();
    auto *renderer = rw ? rw->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!renderer)
        return;
    if (v.multiInRenderer && v.multi)
        renderer->RemoveViewProp(v.multi);
    v.multiInRenderer = false;

    std::vector<SimField *> drawn;
    for (const auto &f : m_fields) {
        if (f->shown && f->volumeImage && f->volume)
            drawn.push_back(f.get());
    }
    // The cast composites and has no cropping: in MIP / MinIP, or while the
    // headset's clip crops the volume, the window's own volume is drawn alone
    // (it does both) and the user is told the extra fields are not in it.
    const bool castOk = vf::castCanDraw(m_volumeBlendMode, m_headsetCropping);
    const bool left = !castOk && !drawn.empty();
    if (left && !v.castSuppressed) {
        this->statusBar()->showMessage(
                u"Extra fields are drawn in Composite only, and not while the headset's clip "
                u"crops the box: the 3-D box shows this window's field alone."_s, 9000);
    }
    v.castSuppressed = left;
    if (drawn.empty() || !castOk || (this->m_lod && this->m_lod->active())) {
        v.multi = nullptr;
        v.mapper = nullptr;
        v.mainProxy = nullptr;
        this->syncFieldVolumeVisibility();   // the window's own volume again
        this->refreshFieldBars3d();
        return;
    }

    // ONE ray cast of every volume: the window's own as port 0 (its transfer
    // functions are shared, so its threshold and map keep working), each field
    // on the next ports. VTK's multi-input cast composites front to back, with
    // each input's own colour and opacity functions; it supports no MIP and no
    // cropping.
    v.mapper = vtkSmartPointer<vtkGPUVolumeRayCastMapper>::New();
    v.mapper->SetBlendModeToComposite();
    v.mapper->SetAutoAdjustSampleDistances(1);
    v.mapper->SetUseJittering(1);
    v.mapper->SetInputConnection(0, this->cubeDisplaySource->GetOutputPort());
    v.mainProxy = vtkSmartPointer<vtkVolume>::New();
    if (m_mainFieldShown) {
        v.mainProxy->SetProperty(this->volume->GetProperty());
    } else {
        // Hidden in the box: the same colours, nothing opaque.
        vtkNew<vtkVolumeProperty> hidden;
        hidden->DeepCopy(this->volume->GetProperty());
        vtkNew<vtkPiecewiseFunction> none;
        none->AddPoint(0.0, 0.0);
        none->AddPoint(1.0, 0.0);
        hidden->SetScalarOpacity(none);
        v.mainProxy->SetProperty(hidden);
    }
    v.multi = vtkSmartPointer<vtkMultiVolume>::New();
    v.multi->SetMapper(v.mapper);
    v.multi->SetVolume(v.mainProxy, 0);
    int port = 1;
    for (SimField *f : drawn) {
        v.mapper->SetInputConnection(port, f->source->GetOutputPort());
        v.multi->SetVolume(f->volume, port);
        ++port;
    }
    renderer->AddVolume(v.multi);
    v.multiInRenderer = true;
    this->syncFieldVolumeVisibility();
    this->refreshFieldBars3d();
}

void vtkWindowCube::syncFieldVolumeVisibility()
{
    if (!m_fieldViews || (m_fields.empty() && !m_fieldViews->multi))
        return;   // no field: the window's own volume is left as it was
    if (this->fieldsDrawn3d()) {
        // The one cast stands in for the window's own volume; a refined box
        // (its blocks) stands in for both.
        this->volume->SetVisibility(0);
        const bool lod = this->m_lod && this->m_lod->active();
        m_fieldViews->multi->SetVisibility(
                (this->m_show3dRendering && !this->m_isosurfaceDrawn && !lod) ? 1 : 0);
    } else if (!(this->m_lod && this->m_lod->active())) {
        this->volume->SetVisibility(this->m_show3dRendering ? 1 : 0);
    }
}

void vtkWindowCube::refreshFieldBars3d()
{
    const bool show = this->fieldsDrawn3d() && this->m_show3dRendering && !this->m_isosurfaceDrawn;
    QList<QPointer<VolumeColorbar>> order;
    for (const auto &f : m_fields) {
        const bool mine = show && f->shown && f->volumeImage && f->volume;
        if (!mine) {
            if (f->bar3d)
                f->bar3d->hide();
            continue;
        }
        if (!f->bar3d) {
            f->bar3d = new VolumeColorbar(this);
            f->bar3d->hide();
            f->bar3d->attachTo(this->m_barColumn3d);
        }
        double lo = f->lo.value_or(f->dataRange[0]);
        double hi = f->hi.value_or(f->dataRange[1]);
        if (!(hi > lo))
            hi = lo + std::max(1e-12, std::abs(lo) * 1e-6);
        if (f->scale == LutScale::Mode::Log) {
            const auto r = LutScale::rangeFor(LutScale::Mode::Log, lo, hi);
            lo = r[0];
            hi = r[1];
        }
        // By value there is no default threshold: only a typed one is marked.
        const bool marked = !f->byValue.on || f->threshold.has_value();
        const double threshold = std::clamp(f->threshold.value_or(f->defaultThreshold), lo, hi);
        vtkColorTransferFunction *ctf = f->colours;
        paintFieldBar(f->bar3d, [ctf](double value, double *rgb) { ctf->GetColor(value, rgb); },
                      f->scale, f->scaleGamma, lo, hi, this->fieldBarTitle(*f),
                      marked ? std::optional<double>(
                                       scalePositionOn(f->scale, f->scaleGamma, threshold, lo, hi))
                             : std::nullopt,
                      marked ? u"threshold %1"_s.arg(QString::number(threshold, 'g', 3))
                             : QString());
        f->bar3d->show();
        order << f->bar3d;
    }
    this->layoutFieldBars3d();
}

void vtkWindowCube::layoutFieldBars3d()
{
    QList<QPointer<VolumeColorbar>> bars;
    for (const auto &f : m_fields)
        bars << f->bar3d;
    // After the window's own bar, when it is on screen.
    const int first = (this->m_volumeColorbar && !this->m_volumeColorbar->isHidden())
            ? this->m_volumeColorbar->width() + kBarGap
            : 0;
    stackBars(bars, first);
}

void vtkWindowCube::fieldsFollowMainCube()
{
    if (m_fields.empty() || !m_fieldViews)
        return;
    auto *main = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!main)
        return;
    int md[3] = { 0, 0, 0 };
    main->GetDimensions(md);
    bool dropped = false;
    for (const auto &f : m_fields) {
        if (f->volumeImage) {
            int fd[3] = { 0, 0, 0 };
            f->volumeImage->GetDimensions(fd);
            if (fd[0] == md[0] && fd[1] == md[1] && fd[2] == md[2])
                continue;
            // Another grid is drawn now (the preview gave way to the full cube,
            // or the other way round): this field's voxels are read again.
            f->volumeImage = nullptr;
            dropped = true;
        }
        f->volumeError = false;
    }
    if (dropped)
        this->rebuildFieldVolumes();
    for (const auto &f : m_fields) {
        if (!f->volumeImage && !f->opening && !f->datasetId.isEmpty())
            this->fetchFieldVolume(*f);
    }
}

// ── The left dock's FIELDS section ──────────────────────────────────────────

/// The seam / axis box of the slice layout: room for "seam" and a coordinate.
static constexpr int kSeamFieldWidth = 62;

void vtkWindowCube::addFieldDisplaySection(QVBoxLayout *rootLay)
{
    if (!rootLay || !m_simulationVolume)
        return;
    auto *section = new visivo::dock::CollapsibleSection(u"FIELDS"_s, true, false,
                                                         rootLay->parentWidget());
    rootLay->addWidget(section);
    m_fieldsSection = section;
    auto *host = new QWidget();
    auto *layout = new QVBoxLayout(host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    m_fieldsHost = host;
    section->contentLayout()->addWidget(host);
    this->rebuildFieldsPanel();
}

void vtkWindowCube::rebuildFieldsPanel()
{
    if (!m_fieldsHost)
        return;
    // Hidden while the dataset has no other field (and until the siblings are
    // known), so a single-field run shows no empty section.
    const bool shown = m_siblingFieldList.size() >= 2;
    if (m_fieldsSection)
        m_fieldsSection->setVisible(shown);
    auto *layout = qobject_cast<QVBoxLayout *>(m_fieldsHost->layout());
    if (!layout)
        return;
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }

    using visivo::dock::makeKeyValueRow;
    using visivo::dock::makeValueWithAction;

    // Add Field, and how the 2-D slice combines the fields.
    auto *top = new QWidget();
    auto *topLayout = new QHBoxLayout(top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    auto *add = new QPushButton(u"Add Field…"_s);
    add->setToolTip(u"Add another variable of this run to the same view: in the slice, and in "
                    u"the 3-D box (local rendering)."_s);
    const QString why = this->whyNoFieldCanBeAdded();
    add->setEnabled(why.isEmpty());
    if (!why.isEmpty())
        add->setToolTip(why);
    connect(add, &QPushButton::clicked, this, &vtkWindowCube::addFieldFromMenu);
    topLayout->addWidget(add);
    topLayout->addStretch(1);
    layout->addWidget(top);

    // With no other field added this window's own variable is the whole view: its
    // weight, its tick and the way fields combine have nothing to act on, so only
    // "Add Field…" shows (and the weight of one field is not mistaken for the
    // cutting plane's opacity in LAYERS).
    const bool layers = vf::showsLayerControls(static_cast<int>(m_fields.size()));
    m_fieldLayoutCombo = nullptr;
    m_fieldSeamEdit = nullptr;
    if (layers) {
        m_fieldLayoutCombo = new QComboBox();
        for (const auto l : { vf::Layout::Layered, vf::Layout::Additive, vf::Layout::Split,
                              vf::Layout::Mirrored })
            m_fieldLayoutCombo->addItem(QString::fromLatin1(vf::layoutLabel(l)), int(l));
        m_fieldLayoutCombo->setCurrentIndex(int(m_fieldLayout));
        m_fieldLayoutCombo->setToolTip(
                u"Layered: each field over the one below, by its weight (and its value, with By value "
                u"on). Additive: the colours added (the image viewer's Additive blend), by the same "
                u"weights. Split: the first field left of the seam, the "
                u"second right of it. Mirrored: the first field reflected about the axis, the second "
                u"as it is."_s);
        connect(m_fieldLayoutCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
            m_fieldLayout = static_cast<vf::Layout>(i);
            if (m_fieldSeamEdit)
                m_fieldSeamEdit->setEnabled(vf::usesHalves(m_fieldLayout));
            this->updateFieldComposite();
        });
        m_fieldSeamEdit = new QLineEdit();
        m_fieldSeamEdit->setPlaceholderText(u"seam"_s);
        m_fieldSeamEdit->setFixedWidth(kSeamFieldWidth);
        m_fieldSeamEdit->setToolTip(
                u"Split: where the first field gives way to the second. Mirrored: where the axis of "
                u"symmetry is. In the units shown, along the slice's horizontal axis; empty: the "
                u"middle (Split) or x = 0 (Mirrored)."_s);
        m_fieldSeamEdit->setEnabled(vf::usesHalves(m_fieldLayout));
        if (m_fieldSeam)
            m_fieldSeamEdit->setText(QString::number(*m_fieldSeam, 'g', 6));
        connect(m_fieldSeamEdit, &QLineEdit::editingFinished, this, [this]() {
            bool ok = false;
            const double v = m_fieldSeamEdit->text().toDouble(&ok);
            m_fieldSeam = ok ? std::optional<double>(v) : std::nullopt;
            this->updateFieldComposite();
        });
        layout->addWidget(makeKeyValueRow(
                u"Slice layout"_s, makeValueWithAction(m_fieldLayoutCombo.data(), m_fieldSeamEdit.data())));
    }

    // The overview: one line per field, this window's then the ones added. The
    // field whose settings follow is the one selected here or in Session Data.
    QStringList names{ this->mainFieldName() };
    for (const auto &f : m_fields)
        names << f->name;
    const QString detail = vf::detailedField(names, m_wantedField, m_detailField);
    m_detailField = detail;
    m_wantedField.clear();

    auto summaries = std::make_shared<QHash<QString, QPointer<QLabel>>>();
    const auto overviewRow = [&](const QString &name, bool shown,
                                 const std::function<void(bool)> &onShown, const QString &summary,
                                 bool selected, const QString &title) {
        auto *row = new QWidget();
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        auto *check = new QCheckBox();
        check->setChecked(shown);
        check->setToolTip(u"Show or hide this field in the slice and in the 3-D box."_s);
        connect(check, &QCheckBox::toggled, this, [onShown](bool on) { onShown(on); });
        h->addWidget(check);
        // The name selects the field: its settings come under the overview.
        auto *pick = new QPushButton(title);
        pick->setFlat(true);
        pick->setCursor(Qt::PointingHandCursor);
        pick->setFocusPolicy(Qt::TabFocus);
        pick->setToolTip(u"Show this field's settings below."_s);
        pick->setStyleSheet(
                QStringLiteral("QPushButton { background: transparent; border: none; padding: 2px 0;"
                               " text-align: left; font-weight: %1; color: %2; }")
                        .arg(selected ? u"700"_s : u"400"_s,
                             QString::fromLatin1(selected ? VisivoTheme::kOnSurface()
                                                          : VisivoTheme::kOnSurfaceVariant())));
        connect(pick, &QPushButton::clicked, this, [this, name]() { this->selectField(name); });
        h->addWidget(pick, 1);
        if (!summary.isEmpty()) {
            auto *what = new QLabel(summary);
            what->setStyleSheet(QStringLiteral("color:%1; font-size:10px;")
                                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
            h->addWidget(what);
            summaries->insert(name, what);
        }
        row->setMinimumHeight(visivo::dock::kRowHeight);
        layout->addWidget(row);
    };

    const auto scaleLabelOf = [](LutScale::Mode mode) {
        return mode == LutScale::Mode::Linear
                ? QString()
                : QString::fromLatin1(LutScale::modeLabels()[std::size_t(mode)]);
    };
    if (layers)
        overviewRow(names.first(), m_mainFieldShown,
                    [this](bool on) {
                        m_mainFieldShown = on;
                        this->rebuildFieldVolumes();
                        this->updateFieldComposite();
                        if (ui->vtkCube->renderWindow())
                            ui->vtkCube->renderWindow()->Render();
                    },
                    u"this window"_s, detail == names.first(), names.first());
    for (const auto &f : m_fields) {
        const QString name = f->name;
        overviewRow(name, f->shown,
                    [this, name](bool on) {
                        if (SimField *x = this->fieldNamed(name)) {
                            x->shown = on;
                            this->fieldLookChanged(x, true);
                            if (on)
                                this->requestFieldSlices();
                        }
                    },
                    vf::overviewSummary(f->colourMap, scaleLabelOf(f->scale)), detail == name,
                    name);
    }

    // The settings of the field in detail.
    if (SimField *field = this->fieldNamed(detail); layers && (field || detail == names.first())) {
        const QString title = field ? field->name : names.first() + u" (this window)"_s;
        auto *head = new QWidget();
        auto *hh = new QHBoxLayout(head);
        hh->setContentsMargins(0, 6, 0, 0);
        auto *name = new QLabel(title);
        name->setStyleSheet(QStringLiteral("font-weight:700; color:%1;")
                                    .arg(QLatin1StringView(VisivoTheme::kOnSurface())));
        hh->addWidget(name, 1);
        if (field) {
            auto *remove = new QToolButton();
            remove->setText(u"Remove"_s);
            remove->setToolTip(u"Take this field out of the view and free what it holds."_s);
            const QString fieldName = field->name;
            connect(remove, &QToolButton::clicked, this,
                    [this, fieldName]() { this->removeField(fieldName); });
            hh->addWidget(remove);
        }
        layout->addWidget(head);

        const double opacity = field ? field->opacity : m_mainFieldOpacity;
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setRange(0, 100);
        slider->setValue(int(std::lround(opacity * 100.0)));
        slider->setToolTip(field ? u"The field's weight in the slice, and the scale of its 3-D "
                                   u"opacity curve (not the cutting plane's opacity, which is "
                                   u"in LAYERS)."_s
                                 : u"This field's weight in the slice, against the other "
                                   u"fields (its 3-D opacity is the window's own controls; "
                                   u"the cutting plane's opacity is in LAYERS)."_s);
        if (field) {
            const QString fieldName = field->name;
            connect(slider, &QSlider::valueChanged, this, [this, fieldName](int p) {
                if (SimField *x = this->fieldNamed(fieldName)) {
                    x->opacity = p / 100.0;
                    this->fieldLookChanged(x, false);
                }
            });
        } else {
            connect(slider, &QSlider::valueChanged, this, [this](int p) {
                m_mainFieldOpacity = p / 100.0;
                this->updateFieldComposite();
            });
        }
        slider->setProperty("inspectorFillRow", true);

        auto *bar = new QCheckBox(u"Show"_s);
        bar->setChecked(field ? field->barShown : m_mainFieldBarShown);
        bar->setToolTip(u"Show this field's colour bar on the 2-D slice (View > Colour Bars "
                        u"hides all of them). The 3-D bar goes with the field."_s);
        if (field) {
            const QString fieldName = field->name;
            connect(bar, &QCheckBox::toggled, this, [this, fieldName](bool on) {
                if (SimField *x = this->fieldNamed(fieldName)) {
                    x->barShown = on;
                    this->refreshFieldBars2d();
                }
            });
        } else {
            connect(bar, &QCheckBox::toggled, this, [this](bool on) {
                m_mainFieldBarShown = on;
                // Alone the window's own bar is the slice's; with fields it is a composite bar.
                this->setColourBarsShown(m_colourBarsShown);
            });
        }

        if (!field) {
            // This window's own field: its colour map, scale and range are the
            // window's DISPLAY section (and its Edit), not repeated here.
            layout->addWidget(makeKeyValueRow(u"Weight in slice"_s, slider));
            layout->addWidget(makeKeyValueRow(u"Colour bar"_s, bar));
            auto *note = new QLabel(u"Its colour map, scale and range are in DISPLAY."_s);
            note->setWordWrap(true);
            note->setStyleSheet(QStringLiteral("color:%1; font-size:10px;")
                                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
            layout->addWidget(note);
        } else {
            const QString fieldName = field->name;
            auto *combo = new QComboBox();
            for (const auto &n : ColorMaps::GetColorMapNames())
                combo->addItem(QString::fromStdString(n));
            combo->setCurrentText(field->colourMap);
            connect(combo, &QComboBox::currentTextChanged, this,
                    [this, fieldName, summaries, scaleLabelOf](const QString &t) {
                        if (SimField *f = this->fieldNamed(fieldName)) {
                            f->colourMap = t;
                            this->fieldLookChanged(f, false);
                            if (QLabel *l = summaries->value(fieldName))
                                l->setText(vf::overviewSummary(f->colourMap,
                                                               scaleLabelOf(f->scale)));
                        }
                    });
            layout->addWidget(makeKeyValueRow(u"Colour map"_s, combo));

            // The same stretches as the window's own map (Linear, Log, Sqrt, Square,
            // Power); Power takes its exponent from the box beside it.
            const auto labels = LutScale::modeLabels();
            const auto tips = LutScale::modeToolTips();
            auto *scale = new QComboBox();
            for (std::size_t i = 0; i < labels.size(); ++i) {
                scale->addItem(QString::fromLatin1(labels[i]), int(i));
                scale->setItemData(int(i), QString::fromLatin1(tips[i]), Qt::ToolTipRole);
            }
            scale->setCurrentIndex(scale->findData(int(field->scale)));
            scale->setToolTip(u"How the colours are stretched between Min and Max."_s);
            auto *gamma = new QDoubleSpinBox();
            gamma->setRange(0.1, 10.0);
            gamma->setSingleStep(0.1);
            gamma->setDecimals(2);
            gamma->setMinimumWidth(gamma->fontMetrics().horizontalAdvance(u"γ 10.00"_s) + 36);
            gamma->setValue(field->scaleGamma);
            gamma->setPrefix(u"γ "_s);
            gamma->setToolTip(u"The exponent of the Power stretch (t^γ)."_s);
            gamma->setEnabled(field->scale == LutScale::Mode::Power);
            connect(scale, &QComboBox::currentIndexChanged, this,
                    [this, fieldName, scale, gamma, summaries, scaleLabelOf](int) {
                        if (SimField *f = this->fieldNamed(fieldName)) {
                            f->scale = vf::scaleFromIndex(scale->currentData().toInt());
                            f->scaleChosen = true;
                            f->sliceRangeKnown = false;
                            gamma->setEnabled(vf::usesGamma(f->scale));
                            this->fieldLookChanged(f, false);
                            if (QLabel *l = summaries->value(fieldName))
                                l->setText(vf::overviewSummary(f->colourMap,
                                                               scaleLabelOf(f->scale)));
                        }
                    });
            connect(gamma, &QDoubleSpinBox::valueChanged, this, [this, fieldName](double g) {
                if (SimField *f = this->fieldNamed(fieldName)) {
                    f->scaleGamma = g;
                    f->sliceRangeKnown = false;
                    this->fieldLookChanged(f, false);
                }
            });
            layout->addWidget(makeKeyValueRow(u"Stretch"_s, makeValueWithAction(scale, gamma)));
            layout->addWidget(makeKeyValueRow(u"Weight"_s, slider));

            // Opacity by value: the switch and Rev., then the shape and its exponent.
            auto *byOn = new QCheckBox(u"On"_s);
            byOn->setChecked(field->byValue.on);
            byOn->setToolTip(u"Opacity ramps with the value: 0 at Min up to 1 at Max, times the "
                             u"Weight above, in the slice (Layered and Additive) and in the 3-D "
                             u"box. Off: a constant opacity in the slice, and in the box a ramp "
                             u"from the Threshold."_s);
            auto *shape = new QComboBox();
            shape->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            shape->setMinimumContentsLength(6);
            for (std::size_t i = 0; i < labels.size(); ++i) {
                shape->addItem(QString::fromLatin1(labels[i]), int(i));
                shape->setItemData(int(i), QString::fromLatin1(tips[i]), Qt::ToolTipRole);
            }
            shape->setCurrentIndex(shape->findData(int(field->byValue.shape)));
            shape->setToolTip(u"The shape of the opacity ramp (its own choice, apart from the "
                              u"colour stretch)."_s);
            auto *shapeGamma = new QDoubleSpinBox();
            shapeGamma->setRange(0.1, 10.0);
            shapeGamma->setSingleStep(0.1);
            shapeGamma->setDecimals(1);
            shapeGamma->setValue(field->byValue.gamma);
            shapeGamma->setPrefix(u"γ "_s);
            shapeGamma->setMinimumWidth(shapeGamma->fontMetrics().horizontalAdvance(u"γ 10.0"_s)
                                        + 36);
            shapeGamma->setToolTip(u"The exponent of the Power ramp (t^γ)."_s);
            auto *reversed = new QCheckBox(u"Rev."_s);
            reversed->setChecked(field->byValue.reversed);
            reversed->setToolTip(u"Reversed: opaque at Min, transparent at Max."_s);
            const auto syncEnabled = [byOn, shape, shapeGamma, reversed](bool power) {
                shape->setEnabled(byOn->isChecked());
                shapeGamma->setEnabled(byOn->isChecked() && power);
                reversed->setEnabled(byOn->isChecked());
            };
            syncEnabled(vf::usesGamma(field->byValue.shape));
            // One handler for the four controls: read them all, then redraw.
            const auto apply = [this, fieldName, byOn, shape, shapeGamma, reversed, syncEnabled]() {
                SimField *f = this->fieldNamed(fieldName);
                if (!f)
                    return;
                f->byValue.on = byOn->isChecked();
                f->byValue.shape = vf::scaleFromIndex(shape->currentData().toInt());
                f->byValue.gamma = shapeGamma->value();
                f->byValue.reversed = reversed->isChecked();
                syncEnabled(vf::usesGamma(f->byValue.shape));
                this->fieldLookChanged(f, false);
            };
            connect(byOn, &QCheckBox::toggled, this, apply);
            connect(shape, &QComboBox::currentIndexChanged, this, apply);
            connect(shapeGamma, &QDoubleSpinBox::valueChanged, this, apply);
            connect(reversed, &QCheckBox::toggled, this, apply);
            layout->addWidget(makeKeyValueRow(u"By value"_s, makeValueWithAction(byOn, reversed)));
            layout->addWidget(makeKeyValueRow(u"Ramp"_s, makeValueWithAction(shape, shapeGamma)));

            const auto number = [this, fieldName](const char *placeholder, const QString &tip,
                                                  std::optional<double> current,
                                                  std::optional<double> SimField::*member) {
                auto *edit = new QLineEdit();
                edit->setPlaceholderText(QString::fromLatin1(placeholder));
                edit->setToolTip(tip);
                if (current)
                    edit->setText(QString::number(*current, 'g', 6));
                connect(edit, &QLineEdit::editingFinished, this,
                        [this, fieldName, edit, member]() {
                    SimField *f = this->fieldNamed(fieldName);
                    if (!f)
                        return;
                    bool ok = false;
                    const double x = edit->text().toDouble(&ok);
                    f->*member = ok ? std::optional<double>(x) : std::nullopt;
                    f->sliceRangeKnown = false;
                    this->fieldLookChanged(f, true);
                });
                return edit;
            };
            layout->addWidget(makeKeyValueRow(
                    u"Min"_s, number("auto", u"The colour map's low end; empty: the data's."_s,
                                     field->lo, &SimField::lo)));
            layout->addWidget(makeKeyValueRow(
                    u"Max"_s, number("auto", u"The colour map's high end; empty: the data's."_s,
                                     field->hi, &SimField::hi)));
            layout->addWidget(makeKeyValueRow(
                    u"Threshold"_s,
                    number("auto",
                           u"The value where the field starts to show; below it the field is "
                           u"transparent. Empty: none with Opacity by value on; else, in "
                           u"the 3-D box, the 95th percentile of its voxels."_s,
                           field->threshold, &SimField::threshold)));
            layout->addWidget(makeKeyValueRow(u"Colour bar"_s, bar));
            if (field->opening)
                layout->addWidget(new QLabel(u"Reading..."_s));
            else if (field->volumeError)
                layout->addWidget(new QLabel(u"Not in the 3-D box (see the status line)."_s));
        }
    }
    layout->addStretch(1);
    // What was built after the dock was fitted takes the dock's field size.
    WorkspaceChrome::fitControlsToColumn(m_fieldsHost);
}

void vtkWindowCube::selectField(const QString &name)
{
    // Show this field's settings under the overview, and its Session Data row
    // with it (an added field is a row there; this window's own is not).
    m_wantedField = name;
    if (SimField *f = this->fieldNamed(name)) {
        const QString row = m_fieldProductIds.value(f->path);
        if (!row.isEmpty() && m_workspaceChrome)
            m_workspaceChrome->selectSessionProduct(row);
    }
    this->rebuildFieldsPanel();
}

void vtkWindowCube::fieldsFollowUnits()
{
    this->variablesFollowUnits();
    if (m_fields.empty()) {
        this->rebuildFieldsPanel();   // the seam box shows the axis units now shown
        this->requestVariablePlanes();
        return;
    }
    for (const auto &f : m_fields) {
        if (f->datasetId.isEmpty())
            continue;   // still opening: it takes the units shown when it opens
        const double oldScale = BackendClient::displayValueScale(f->datasetId);
        const double newScale = visivo::units::columnScale(f->units, visivo::units::valueColumn(),
                                                           m_showPhysical);
        BackendClient::setDisplayValueScale(f->datasetId, newScale);
        // Limits typed in the old units stay the same physical values.
        f->lo = vf::rescaleLimit(f->lo, oldScale, newScale);
        f->hi = vf::rescaleLimit(f->hi, oldScale, newScale);
        f->threshold = vf::rescaleLimit(f->threshold, oldScale, newScale);
        // Reads still out were asked in the old units: their answers are dropped
        // (a new read id), and the voxels are asked again when the cube comes back.
        f->renewReadId();
        f->opening = false;
        f->volumeError = false;
        // What was read is in the old units: planes now, voxels when the cube
        // comes back (fieldsFollowMainCube reads a field that has none).
        f->slices.clear();
        f->sliceOrder.clear();
        f->sliceInFlight.clear();
        f->sliceRangeKnown = false;
        f->volumeImage = nullptr;
        f->rampRangeKnown = false;   // in the old units
    }
    this->rebuildFieldVolumes();
    this->updateFieldComposite();
    this->rebuildFieldsPanel();   // the Min / Max / Threshold edits show the new numbers
    this->requestVariablePlanes();   // the panes' variables, in the units now shown
}

void vtkWindowCube::sliceLutModified(vtkObject *, unsigned long, void *clientData, void *)
{
    static_cast<vtkWindowCube *>(clientData)->queueFieldCompositeUpdate();
}

void vtkWindowCube::queueFieldCompositeUpdate()
{
    if (!m_fieldViews || !m_fieldViews->compositeShown || m_fieldViews->updatePending)
        return;
    // The table is touched several times by one change (map, range, invert):
    // the picture is drawn once, after them.
    m_fieldViews->updatePending = true;
    QTimer::singleShot(0, this, [this]() {
        if (!m_fieldViews)
            return;
        m_fieldViews->updatePending = false;
        this->updateFieldComposite();
    });
}

void vtkWindowCube::watchSliceLutForFields()
{
    vtkNew<vtkCallbackCommand> cb;
    cb->SetClientData(this);
    cb->SetCallback(&vtkWindowCube::sliceLutModified);
    this->lutSlice->AddObserver(vtkCommand::ModifiedEvent, cb);
}
