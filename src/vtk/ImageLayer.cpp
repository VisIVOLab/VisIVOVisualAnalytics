#include "ImageLayer.h"

#include "ColorMaps.h"
#include "ImageLayerLoadTask.h"
#include "app/PhysicalUnits.h"
#include "vtkFITSReader.h"

#include <QDebug>

#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkLookupTable.h>
#include <vtkPointData.h>
#include <vtkDataArray.h>
#include <vtkFloatArray.h>
#include <vtkTrivialProducer.h>
#include <vtkTransform.h>

#include <algorithm>
#include <limits>
#include <cmath>
#include <vector>

namespace {
constexpr qint64 previewPixelThreshold = 25000000;
constexpr int previewMaxLongestSide = 1536;

qint64 imagePixelCount(const int *dims)
{
    if (!dims || dims[0] <= 0 || dims[1] <= 0) {
        return 0;
    }
    return static_cast<qint64>(dims[0]) * static_cast<qint64>(dims[1]);
}

vtkSmartPointer<vtkImageData> buildPreviewImage(vtkImageData *sourceImage)
{
    if (!sourceImage) {
        return nullptr;
    }

    const int *dims = sourceImage->GetDimensions();
    if (!dims || dims[0] <= 0 || dims[1] <= 0) {
        return nullptr;
    }

    const int longestSide = std::max(dims[0], dims[1]);
    if (longestSide <= previewMaxLongestSide) {
        return nullptr;
    }

    const double scale =
            static_cast<double>(previewMaxLongestSide) / static_cast<double>(longestSide);
    const int previewWidth = std::max(1, static_cast<int>(std::lround(dims[0] * scale)));
    const int previewHeight = std::max(1, static_cast<int>(std::lround(dims[1] * scale)));

    auto preview = vtkSmartPointer<vtkImageData>::New();
    preview->SetDimensions(previewWidth, previewHeight, 1);
    preview->SetExtent(0, previewWidth - 1, 0, previewHeight - 1, 0, 0);
    preview->AllocateScalars(sourceImage->GetScalarType(),
                             sourceImage->GetNumberOfScalarComponents());

    const double *origin = sourceImage->GetOrigin();
    const double *spacing = sourceImage->GetSpacing();
    const double xFactor = static_cast<double>(dims[0]) / static_cast<double>(previewWidth);
    const double yFactor = static_cast<double>(dims[1]) / static_cast<double>(previewHeight);
    // Same sampler as the backend's preview (floor((i+0.5)*factor)), so the same
    // mapping: the first display cell's CENTRE is half a cell in, not at the
    // input's origin. Copying the origin unchanged drew every feature offset by
    // half a cell from where the probe, the region statistics and the catalogue
    // overlay - which all read the UNDERLYING image - say it is.
    preview->SetOrigin(origin[0] + (xFactor - 1.0) / 2.0 * spacing[0],
                       origin[1] + (yFactor - 1.0) / 2.0 * spacing[1], origin[2]);
    preview->SetSpacing(spacing[0] * xFactor, spacing[1] * yFactor, spacing[2]);

    auto *sourceScalars = sourceImage->GetPointData() ? sourceImage->GetPointData()->GetScalars()
                                                      : nullptr;
    auto *previewScalars =
            preview->GetPointData() ? preview->GetPointData()->GetScalars() : nullptr;
    if (!sourceScalars || !previewScalars) {
        return nullptr;
    }

    const int components = sourceImage->GetNumberOfScalarComponents();
    std::vector<double> tuple(components, 0.);
    for (int y = 0; y < previewHeight; ++y) {
        const int sourceY =
                std::min(dims[1] - 1, static_cast<int>(std::floor((y + 0.5) * yFactor)));
        for (int x = 0; x < previewWidth; ++x) {
            const int sourceX =
                    std::min(dims[0] - 1, static_cast<int>(std::floor((x + 0.5) * xFactor)));
            sourceScalars->GetTuple(sourceY * dims[0] + sourceX, tuple.data());
            previewScalars->SetTuple(y * previewWidth + x, tuple.data());
        }
    }

    preview->Modified();
    return preview;
}

/// The float scalars of @p image, or null for any other pixel type.
vtkFloatArray *floatScalars(vtkImageData *image)
{
    auto *data = image && image->GetPointData() ? image->GetPointData()->GetScalars() : nullptr;
    return data && data->GetDataType() == VTK_FLOAT ? vtkFloatArray::SafeDownCast(data) : nullptr;
}
} // namespace

ImageLayer::ImageLayer(const std::string &filepath) : readerBacked(true), filepath(filepath)
{
    this->reader->SetFileName(this->filepath.c_str());
    this->reader->Update();
    this->imageData = this->reader->GetOutput();
    this->scalarRange[0] = this->reader->GetMin();
    this->scalarRange[1] = this->reader->GetMax();

    this->lut->SetTableRange(this->scalarRange[0], this->scalarRange[1]);
    this->lut->SetNanColor(1., 1., 1., 1.);
    ColorMaps::SetColorMap(this->lut);
    this->initializeDisplayPipeline();
    this->rebuildPreviewImageIfNeeded("local");
    this->updateDisplaySource();
}

ImageLayer::ImageLayer(const ImageLayerLoadResult &result)
    : readerBacked(false), filepath(result.filepath), imageData(result.imageData)
{
    this->initializeDisplayPipeline();
    this->lut->SetNanColor(1., 1., 1., 1.);
    ColorMaps::SetColorMap(this->lut);
    this->applyLoadResult(result);
}

ImageLayer::~ImageLayer() = default;

void ImageLayer::initializeDisplayPipeline()
{
    this->colors = vtkSmartPointer<vtkImageMapToColors>::New();
    this->colors->SetLookupTable(this->lut);

    vtkNew<vtkImageSliceMapper> mapper;
    mapper->SetInputConnection(this->colors->GetOutputPort());
    mapper->BorderOn();

    this->actor->SetMapper(mapper);
    this->actor->GetProperty()->SetInterpolationTypeToNearest();
}

void ImageLayer::updateDisplaySource()
{
    vtkImageData *display = this->displayImageData ? this->displayImageData.GetPointer()
                                                   : this->imageData.GetPointer();
    this->source->SetOutput(display);
    if (this->colors) {
        this->colors->SetInputData(display);
        this->colors->Update();
    }
}

void ImageLayer::updateImageTransform(double rotationDegrees)
{
    double bounds[6] = { 0., 0., 0., 0., 0., 0. };
    if (this->imageData) {
        this->imageData->GetBounds(bounds);
    }

    vtkNew<vtkTransform> transform;
    transform->Translate(bounds[0], bounds[2], bounds[4]);
    transform->RotateWXYZ(rotationDegrees, 0., 0., 1.);
    transform->Translate(-bounds[0], -bounds[2], -bounds[4]);
    this->actor->SetUserTransform(transform);
}

double ImageLayer::logScaleEpsilon(double maxValue)
{
    // The shared log rule with only the peak known (see LutScale::logFloor).
    const double floorValue = LutScale::logFloor(0.0, maxValue);
    return floorValue > 0.0 ? floorValue : 1e-12;
}

void ImageLayer::rebuildPreviewImageIfNeeded(const char *context)
{
    this->displayImageData = nullptr;
    this->previewModeActive = false;

    if (!this->imageData) {
        return;
    }

    const int *dims = this->imageData->GetDimensions();
    const qint64 pixels = imagePixelCount(dims);
    if (pixels < previewPixelThreshold) {
        qDebug().noquote()
                << QStringLiteral("[image-preview] context=%1 original=%2x%3 preview=off")
                           .arg(QString::fromUtf8(context ? context : "unknown"))
                           .arg(dims ? dims[0] : 0)
                           .arg(dims ? dims[1] : 0);
        return;
    }

    this->displayImageData = buildPreviewImage(this->imageData);
    this->previewModeActive = (this->displayImageData != nullptr);

    const int *previewDims =
            this->displayImageData ? this->displayImageData->GetDimensions() : nullptr;
    qDebug().noquote()
            << QStringLiteral("[image-preview] context=%1 original=%2x%3 pixels=%4 preview=%5 "
                              "preview_dims=%6x%7")
                       .arg(QString::fromUtf8(context ? context : "unknown"))
                       .arg(dims ? dims[0] : 0)
                       .arg(dims ? dims[1] : 0)
                       .arg(pixels)
                       .arg(this->previewModeActive ? QStringLiteral("on")
                                                   : QStringLiteral("off"))
                       .arg(previewDims ? previewDims[0] : 0)
                       .arg(previewDims ? previewDims[1] : 0);
}

std::string ImageLayer::getFilepath() const
{
    return this->filepath;
}

float ImageLayer::getPixelValue(int x, int y) const
{
    if (this->readerBacked) {
        return static_cast<float>(this->reader->GetValue(x, y) * this->m_valueUnit.scale);
    }

    vtkImageData *source = this->imageData ? this->imageData.GetPointer() : this->displayImageData.GetPointer();
    if (!source) {
        return std::numeric_limits<float>::quiet_NaN();
    }

    const int *dims = source->GetDimensions();
    if (x < 0 || y < 0 || x >= dims[0] || y >= dims[1]) {
        return std::numeric_limits<float>::quiet_NaN();
    }

    return source->GetScalarComponentAsFloat(x, y, 0, 0);
}

vtkImageSlice *ImageLayer::getActor() const
{
    return this->actor;
}

vtkImageData *ImageLayer::getImageData() const
{
    return this->imageData;
}

vtkLookupTable *ImageLayer::getLookupTable() const
{
    return this->lut;
}

bool ImageLayer::isVisible() const
{
    return this->actor->GetVisibility();
}

void ImageLayer::setVisibility(bool visible)
{
    this->actor->SetVisibility(visible);
}

double ImageLayer::getOpacity() const
{
    return this->actor->GetProperty()->GetOpacity();
}

void ImageLayer::setOpacity(double opacity)
{
    this->actor->GetProperty()->SetOpacity(opacity);
}

bool ImageLayer::usingLogScale() const
{
    return this->lut->UsingLogScale();
}

void ImageLayer::setLogScale(bool flag)
{
    this->setScaleMode(flag ? LutScale::Mode::Log : LutScale::Mode::Linear, this->m_gamma);
}

LutScale::Mode ImageLayer::scaleMode() const
{
    return this->m_scaleMode;
}

double ImageLayer::scaleGamma() const
{
    return this->m_gamma;
}

void ImageLayer::setScaleMode(LutScale::Mode mode, double gamma)
{
    this->m_scaleMode = mode;
    this->m_gamma = gamma;
    double range[] = { this->lut->GetTableRange()[0], this->lut->GetTableRange()[1] };
    if (mode == LutScale::Mode::Log) {
        range[1] = std::max(range[1], logScaleEpsilon(range[1]));
        range[0] = std::max(range[0], logScaleEpsilon(range[1]));
    }
    // build() forces a fresh linear fill before stretching, so re-applying a
    // Sqrt/Square/Power stretch on an already-stretched table cannot compound it.
    const std::string name = this->lut->GetObjectName();
    LutScale::build(this->lut, name, mode, range[0], range[1], gamma);
}

std::string ImageLayer::getColorMapName() const
{
    return this->lut->GetObjectName();
}

void ImageLayer::setColorMap(const std::string &name)
{
    // build() fills the colormap AND re-applies the active stretch, so a
    // Sqrt/Square/Power resample is preserved across colormap swaps.
    const double rangeMin = this->lut->GetTableRange()[0];
    const double rangeMax = this->lut->GetTableRange()[1];
    LutScale::build(this->lut, name, this->m_scaleMode, rangeMin, rangeMax, this->m_gamma);
}

void ImageLayer::setOrigin(const double *origin)
{
    if (this->readerBacked) {
        this->reader->SetDataOrigin(origin);
        this->reader->Update();
        this->imageData = this->reader->GetOutput();
    } else if (this->imageData) {
        this->imageData->SetOrigin(origin);
    }
    this->rebuildPreviewImageIfNeeded("setOrigin");
    this->updateDisplaySource();
}

void ImageLayer::setSpacing(const double *spacing)
{
    if (this->readerBacked) {
        this->reader->SetDataSpacing(spacing);
        this->reader->Update();
        this->imageData = this->reader->GetOutput();
    } else if (this->imageData) {
        this->imageData->SetSpacing(spacing);
    }
    this->rebuildPreviewImageIfNeeded("setSpacing");
    this->updateDisplaySource();
}

void ImageLayer::setRotation(double angle)
{
    this->updateImageTransform(angle);
}

void ImageLayer::applyLoadResult(const ImageLayerLoadResult &result)
{
    const double previousRangeMin = this->lut->GetTableRange()[0];
    const double previousRangeMax = this->lut->GetTableRange()[1];
    const bool preserveScale = previousRangeMax > previousRangeMin && std::isfinite(previousRangeMin)
            && std::isfinite(previousRangeMax);
    const double opacity = this->actor->GetProperty()->GetOpacity();
    const std::string colorMapName = this->lut->GetObjectName();

    this->readerBacked = false;
    this->filepath = result.filepath;
    this->imageData = result.imageData;
    // New pixels, in the file's unit: nothing of a unit chosen for the old ones carries over.
    this->m_valueUnit = LayerValueUnit{};
    std::vector<float>().swap(this->m_fileValues);
    if (this->imageData) {
        this->imageData->SetSpacing(result.spacing[0], result.spacing[1], result.spacing[2]);
        this->imageData->SetOrigin(result.origin[0], result.origin[1], result.origin[2]);
    }
    this->scalarRange[0] = result.scalarRange[0];
    this->scalarRange[1] = result.scalarRange[1];

    this->rebuildPreviewImageIfNeeded(result.isPreview ? "remote preview" : "remote full");
    this->updateDisplaySource();
    this->updateImageTransform(result.rotationDegrees);

    this->actor->GetProperty()->SetOpacity(opacity);

    double minValue = preserveScale ? previousRangeMin : this->scalarRange[0];
    double maxValue = preserveScale ? previousRangeMax : this->scalarRange[1];
    if (!std::isfinite(minValue) || !std::isfinite(maxValue) || minValue >= maxValue) {
        minValue = this->scalarRange[0];
        maxValue = this->scalarRange[1];
    }
    if (this->m_scaleMode == LutScale::Mode::Log) {
        maxValue = std::max(maxValue, logScaleEpsilon(maxValue));
        minValue = std::max(minValue, logScaleEpsilon(maxValue));
    }
    // build() refills the colormap AND re-applies the stored stretch
    // (Linear/Log/Sqrt/Square/Power) so it survives a remote preview→full swap
    // or a reload.
    const std::string activeName = colorMapName.empty() ? this->lut->GetObjectName() : colorMapName;
    LutScale::build(this->lut, activeName, this->m_scaleMode, minValue, maxValue, this->m_gamma);
}

bool ImageLayer::isPreviewActive() const
{
    return this->previewModeActive;
}

const LayerValueUnit &ImageLayer::valueUnit() const
{
    return this->m_valueUnit;
}

bool ImageLayer::rescaleValues(const LayerValueUnit &now)
{
    const double scale = now.scale;
    if (!(scale > 0.0) || !std::isfinite(scale))
        return false;
    const double factor = scale / this->m_valueUnit.scale;
    if (factor == 1.0) {
        this->m_valueUnit = now;   // the same values under another name
        return true;
    }
    auto *scalars = this->readerBacked ? nullptr : floatScalars(this->imageData);
    if (!scalars)
        return false;
    float *live = scalars->GetPointer(0);
    const std::size_t count = static_cast<std::size_t>(scalars->GetNumberOfValues());
    // The file's values: the copy kept while the layer is in another unit, else the pixels
    // themselves (the layer is in its own unit then, scale 1).
    const bool hasCopy = !this->m_fileValues.empty();
    const float *source = hasCopy ? this->m_fileValues.data() : live;
    if (!visivo::units::scaledValuesFit(source, static_cast<qsizetype>(count), scale))
        return false;   // a float cannot hold it: nothing is changed
    if (!hasCopy)
        this->m_fileValues.assign(live, live + count);
    visivo::units::fillScaled(this->m_fileValues.data(), live, static_cast<qsizetype>(count), scale);
    if (scale == 1.0)
        std::vector<float>().swap(this->m_fileValues);   // back in its own unit: no copy to keep
    scalars->Modified();
    this->imageData->Modified();
    // The smaller copy drawn for a large image is made from the new values.
    this->rebuildPreviewImageIfNeeded("rescale");
    this->updateDisplaySource();
    this->scalarRange[0] *= factor;
    this->scalarRange[1] *= factor;
    // What the user fixed keeps its physical value: the colour range follows the unit.
    const double *range = this->lut->GetTableRange();
    LutScale::build(this->lut, this->lut->GetObjectName(), this->m_scaleMode, range[0] * factor,
                    range[1] * factor, this->m_gamma);
    this->m_valueUnit = now;
    return true;
}
