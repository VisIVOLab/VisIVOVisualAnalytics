// The default line mask of a spectral-line cube (issue #755).
//
// The backend smooths, clips and links the cube and answers with the voxels
// that survive. The 3-D view starts through that mask, with the threshold and
// colour range of the masked voxels, and a "Default mask" switch next to the
// threshold goes back to the plain threshold view.
//
//   Local   the preview's mask (on the preview's grid) is repeated over the
//           voxels the volume shows, also after a full-resolution fetch or a
//           region load, and the volume is drawn from a copy of the cube in
//           which every voxel outside it has the invisible value the NaN blanks
//           have. The 2-D panes, the picker and the statistics read the cube.
//           The isosurface is of the voxels the volume shows: the mask goes
//           with its request (issue #1101).
//   Remote  the session carries the numbers of both views; the command
//           set_default_mask draws the backend's volume through its own mask.
//
// A threshold or a colour range the user typed survives the switch and the
// change of render mode. The numbers and the arithmetic are in DefaultMask.h.

#include "vtkWindowCube.h"

#include "DefaultMask.h"
#include "RemoteLevels.h"
#include "ui_vtkWindowCube.h"

#include <QCheckBox>
#include <QSignalBlocker>

#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkPointData.h>
#include <vtkRenderWindow.h>
#include <vtkTrivialProducer.h>
#include <vtkVolumeProperty.h>

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace Qt::StringLiterals;

const visivo::defmask::Info *vtkWindowCube::activeDefaultMask() const
{
    const auto &info = this->m_effectiveRenderMode == RenderMode::Remote ? this->m_defaultMaskRemote
                                                                         : this->m_defaultMaskLocal;
    return info ? &*info : nullptr;
}

void vtkWindowCube::setEffectiveRenderMode(RenderMode mode)
{
    if (this->m_effectiveRenderMode == mode)
        return;
    this->m_effectiveRenderMode = mode;
    this->refreshDefaultMaskSwitch();
    // Back in Local the preview's mask may offer a view Remote did not (a cube
    // above Remote's mask size limit started on the plain threshold): the
    // started defaults follow it, a typed threshold or range stays.
    if (mode == RenderMode::Local && this->m_defaultMaskLocal && this->m_initialThresholdApplied
        && this->volumeMapper)
        this->adoptDefaultMaskView(*this->m_defaultMaskLocal);
    this->refreshMaskedVolume();
    // The other mask source may be the first to have a mask: the masked default
    // scale of a view that opened Linear without one.
    this->adoptMaskedDefaultScale();
    // A stream kept alive while the view was Local missed the switch.
    if (mode == RenderMode::Remote)
        this->pushDefaultMaskToRemote();
    this->applyCube3dMode();   // Isosurface stays Isosurface on either side
}

void vtkWindowCube::pushDefaultMaskToRemote()
{
    if (!this->m_defaultMaskRemote)
        return;
    // The backend draws what the switch says, with the threshold and colours the
    // field and the editor show (its own, or the user's): a threshold sent
    // before, by a switch made meanwhile, would otherwise be kept.
    QVariantMap mask;
    mask[u"type"_s] = u"set_default_mask"_s;
    mask[u"enabled"_s] = this->m_defaultMaskWanted;
    this->sendRemoteRenderStateCommand(mask);
    if (this->m_initialThresholdApplied) {
        QVariantMap threshold;
        threshold[u"type"_s] = u"set_threshold"_s;
        threshold[u"value"_s] = ui->lineThreshold->value();
        this->sendRemoteRenderStateCommand(threshold);
    }
    if (this->m_volumeScaleMode == LutScale::Mode::Linear && !this->m_volumeLutUserRange
        && !this->m_activeColorMapName.isEmpty()) {
        QVariantMap lut;
        lut[u"type"_s] = u"set_lut"_s;
        lut[u"name"_s] = this->m_activeColorMapName;
        this->sendRemoteRenderStateCommand(lut);
    }
    this->pushVolumeTransferFunctionsToRemote();
}

void vtkWindowCube::refreshDefaultMaskSwitch()
{
    if (this->m_defaultMaskCheck) {
        const QSignalBlocker block(this->m_defaultMaskCheck);
        this->m_defaultMaskCheck->setChecked(this->m_defaultMaskWanted);
        this->m_defaultMaskCheck->setVisible(this->activeDefaultMask() != nullptr);
    }
}

bool vtkWindowCube::defaultMaskDrawsLocally() const
{
    const auto &dims = this->m_defaultMaskDims;
    const std::size_t voxels = static_cast<std::size_t>(std::max(0, dims[0]))
            * static_cast<std::size_t>(std::max(0, dims[1]))
            * static_cast<std::size_t>(std::max(0, dims[2]));
    return this->m_effectiveRenderMode == RenderMode::Local && this->m_defaultMaskWanted
            && this->m_defaultMaskLocal && voxels > 0
            && static_cast<std::size_t>(this->m_defaultMaskData.size()) == voxels;
}

visivo::defmask::GridMask vtkWindowCube::defaultMaskGrid() const
{
    return { this->m_defaultMaskData, this->m_defaultMaskDims, this->m_defaultMaskSampling };
}

void vtkWindowCube::refreshMaskedVolume()
{
    if (!this->volumeMapper)
        return;
    // The surface follows the volume: through the mask or not. What was asked for
    // the other way is stale at once: an empty answer arriving before the new
    // request would drop the view back to Volume.
    if (this->m_effectiveRenderMode == RenderMode::Local && ui->actionIsosurface->isChecked()
        && this->defaultMaskDrawsLocally() != this->m_isoThroughMask) {
        this->cancelIsosurfaceCompute();
        this->scheduleIsosurfaceRecompute();
    }
    auto *image = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    const auto plain = [this]() {
        // Back to the cube itself: the copy is released, not kept for a switch.
        if (!this->m_maskedVolume)
            return;
        this->volumeMapper->SetInputConnection(this->cubeDisplaySource->GetOutputPort());
        this->m_maskedVolumeSource->SetOutput(nullptr);
        this->m_maskedVolume = nullptr;
    };
    // Where the excluded value sits above the data the opacity is closed (MinIP),
    // so it follows the copy: made, replaced or released.
    const std::optional<visivo::defmask::Excluded> before = this->m_maskedAbove;
    const auto settle = [this, &before]() {
        // A refined set on screen follows the volume: through the mask or not (#769).
        this->refreshLodMask();
        // The ramp starts from the mask's floor while the volume is drawn through
        // the mask (volumeThroughMask), from its plain start otherwise.
        if (this->m_maskedAbove == before && this->volumeThroughMask() == this->m_rampThroughMask)
            return;
        // The opacity is built from the threshold: once there is one.
        if (this->m_initialThresholdApplied && this->volumeOpacity
            && this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0])
            this->applyThresholdToPipeline(ui->lineThreshold->value());
    };
    const bool through = this->defaultMaskDrawsLocally() && image
            && image->GetScalarType() == VTK_FLOAT && image->GetNumberOfScalarComponents() == 1;
    if (!through) {
        plain();
        this->m_maskedAbove.reset();
        settle();
        return;
    }
    int extent[6];
    image->GetExtent(extent);
    const double *origin = image->GetOrigin();
    const double *spacing = image->GetSpacing();
    // The mask's index maps assume the 3-D view's world frame: one unit a voxel.
    if (std::abs(spacing[0] - 1.) > 1e-9 || std::abs(spacing[1] - 1.) > 1e-9
        || std::abs(spacing[2] - 1.) > 1e-9) {
        plain();
        this->m_maskedAbove.reset();
        settle();
        return;
    }
    const std::array<int, 3> dims{ extent[1] - extent[0] + 1, extent[3] - extent[2] + 1,
                                   extent[5] - extent[4] + 1 };
    const CubeLodGeometry::Sampling &display = this->m_displaySampling;
    const std::array<double, 3> first{ origin[0] + extent[0], origin[1] + extent[2],
                                       origin[2] + extent[4] };

    vtkImageData *copy = this->m_maskedVolume;
    if (!copy) {
        this->m_maskedVolume = vtkSmartPointer<vtkImageData>::New();
        copy = this->m_maskedVolume;
    }
    // Excluded voxels must stay out of the projection in every blend mode.
    const visivo::defmask::Excluded excluded = [&]() {
        const float *src = static_cast<const float *>(image->GetScalarPointer());
        const double lower = this->currentCubeVisibleRange[0];
        double upper = this->currentCubeVisibleRange[1];
        if (this->m_volumeBlendMode == visivo::defmask::kMinIntensityBlend) {
            // Above what is on screen now: a refined or full-resolution grid can
            // hold values the preview's range does not.
            const std::size_t n = std::size_t(dims[0]) * std::size_t(dims[1]) * std::size_t(dims[2]);
            if (const auto m = visivo::defmask::finiteMax(src, n))
                upper = std::max(upper, *m);
        }
        return visivo::defmask::excludedValue(this->m_volumeBlendMode, upper, upper - lower,
                                              static_cast<float>(this->currentCubeInvisibleSentinel));
    }();
    this->m_maskedAbove = excluded.aboveData ? std::optional(excluded) : std::nullopt;
    int copyExtent[6];
    copy->GetExtent(copyExtent);
    if (!std::equal(extent, extent + 6, copyExtent) || copy->GetScalarType() != VTK_FLOAT) {
        copy->SetExtent(extent);
        copy->AllocateScalars(VTK_FLOAT, 1);
    }
    copy->SetOrigin(origin);
    copy->SetSpacing(spacing);
    const std::size_t kept = visivo::defmask::applyMask(
            static_cast<const float *>(image->GetScalarPointer()),
            static_cast<float *>(copy->GetScalarPointer()), dims, first, display,
            this->defaultMaskGrid(), excluded.value);
    // The array itself, not only the image: VTK keeps the array's min/max until
    // the array is marked modified, and the GPU mapper builds its opacity and
    // colour tables over that range. The copy is rewritten in place (a blend
    // switch moves the excluded value above the data), so a stale range ends
    // below it and the excluded voxels read the opacity of the data's top, drawn
    // opaque in the top colour instead of closed (MinIP, #755).
    if (vtkDataArray *scalars = copy->GetPointData()->GetScalars())
        scalars->Modified();
    copy->Modified();
    this->m_maskedVolumeSource->SetOutput(copy);
    this->m_maskedVolumeSource->Modified();
    this->volumeMapper->SetInputConnection(this->m_maskedVolumeSource->GetOutputPort());
    qDebug().noquote() << u"[default-mask] volume through the mask: %1 of %2 voxels"_s.arg(kept).arg(
            std::size_t(dims[0]) * std::size_t(dims[1]) * std::size_t(dims[2]));
    settle();
}

void vtkWindowCube::adoptDefaultMaskView(const visivo::defmask::Info &mask)
{
    const bool rangeTyped = this->m_volumeLutUserRange && !this->m_volumeRangeIsDefault;
    const visivo::defmask::Adopt a = visivo::defmask::adopt(mask, this->m_defaultMaskWanted,
                                                            this->m_userSetThreshold, rangeTyped);
    if (a.threshold && this->m_volumeBlendMode != visivo::defmask::kMinIntensityBlend) {
        const float value = static_cast<float>(*a.threshold);
        const visivo::ThresholdBounds b =
                visivo::including({ this->lowerBound, this->upperBound }, value);
        this->lowerBound = b.lower;
        this->upperBound = b.upper;
        this->applyThreshold(value);
    } else if (a.threshold) {
        // In MinIP the view's own threshold stays; the mask's start is what MIP and
        // Composite get back when the view leaves it.
        this->m_minipThreshold.outside = *a.threshold;
    }
    if (!rangeTyped) {
        // The map goes back to the data's range, then takes the view's own.
        this->m_defaultVolumeRangeApplied = false;
        this->applyColorMapByName(this->m_activeColorMapName, /*keepRange=*/false);
        if (a.range)
            this->applyDefaultVolumeRange(a.range->first, a.range->second);
    }
}

void vtkWindowCube::reconcileMaskStart()
{
    const visivo::defmask::Info *info = this->activeDefaultMask();
    if (!info || !this->m_initialThresholdApplied || !this->volumeMapper
        || ui->lineThreshold->text().isEmpty())
        return;
    // MinIP keeps what lies below the threshold: the mask's start would show nothing (#1002).
    if (this->m_volumeBlendMode == visivo::defmask::kMinIntensityBlend)
        return;
    // Not over a value the user is typing (it becomes theirs when they finish).
    if (ui->lineThreshold->hasFocus() && ui->lineThreshold->isModified())
        return;
    if (!visivo::defmask::startIsStale(ui->lineThreshold->value(), *info,
                                       this->m_defaultMaskWanted, this->m_userSetThreshold))
        return;
    const visivo::defmask::Info mask = *info;   // the views below can replace the optional
    this->adoptDefaultMaskView(mask);
}

void vtkWindowCube::onDefaultMaskToggled(bool on)
{
    this->m_defaultMaskWanted = on;
    const visivo::defmask::Info *info = this->activeDefaultMask();
    if (!info)
        return;
    const visivo::defmask::Info mask = *info;   // the views below can replace the optional
    const bool remote = this->m_effectiveRenderMode == RenderMode::Remote;
    // The backend first: the view it switches to is then moved by what follows.
    if (remote) {
        QVariantMap cmd;
        cmd[u"type"_s] = u"set_default_mask"_s;
        cmd[u"enabled"_s] = on;
        this->sendRemoteRenderStateCommand(cmd);
    }
    this->adoptDefaultMaskView(mask);
    this->refreshMaskedVolume();
    this->refreshVolumeColorbar();
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}
