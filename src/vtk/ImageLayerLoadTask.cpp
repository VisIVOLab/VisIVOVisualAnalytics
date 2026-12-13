#include "ImageLayerLoadTask.h"

#include "AstroUtils.h"
#include "app/CubeLayerPlane.h"
#include "vtkFITSReader.h"

#include "wcs.h"

#include <QDebug>
#include <QFile>
#include <QFileInfo>

#include <vtkErrorCode.h>
#include <QElapsedTimer>

#include <vtkImageData.h>
#include <vtkMath.h>
#include <vtkNew.h>

#include <algorithm>
#include <cmath>
#include <limits>

ImageLayerLoadResult loadImageLayer(const ImageLayerLoadRequest &request)
{
    QElapsedTimer totalTimer;
    totalTimer.start();
    ImageLayerLoadResult result;
    result.filepath = request.layerFilepath;

    if (request.masterFilepath.empty() || request.layerFilepath.empty()) {
        result.errorMessage = "Empty dataset path.";
        return result;
    }

    // The reader reports nothing on a missing or unreadable file, so check here:
    // callers (the Stokes companion queue in particular) rely on `valid` being
    // false to stop and tell the user, instead of adding an empty layer.
    if (!QFile::exists(QString::fromStdString(request.layerFilepath))) {
        result.errorMessage = "File not found: " + request.layerFilepath;
        return result;
    }

    vtkNew<vtkFITSReader> reader;
    reader->SetFileName(request.layerFilepath.c_str());
    QElapsedTimer readTimer;
    readTimer.start();
    reader->Update();
    qDebug().noquote()
            << QStringLiteral("[perf][layer] FITS read: %1 ms").arg(readTimer.elapsed());

    result.imageData = vtkSmartPointer<vtkImageData>::New();
    QElapsedTimer deepCopyTimer;
    deepCopyTimer.start();
    result.imageData->DeepCopy(reader->GetOutput());
    qDebug().noquote()
            << QStringLiteral("[perf][layer] DeepCopy: %1 ms").arg(deepCopyTimer.elapsed());
    result.scalarRange = { reader->GetMin(), reader->GetMax() };

    // The reader allocates its output before reading pixels, so a truncated or
    // corrupt file still comes back with plausible dimensions - only ErrorCode
    // says the read itself failed.
    int dims[3] = { 0, 0, 0 };
    result.imageData->GetDimensions(dims);
    if (reader->GetErrorCode() != vtkErrorCode::NoError) {
        result.imageData = nullptr;
        result.errorMessage = "Could not read FITS file (" + request.layerFilepath + "): "
                + vtkErrorCode::GetStringFromErrorCode(reader->GetErrorCode());
        return result;
    }
    if (dims[0] <= 0 || dims[1] <= 0 || result.imageData->GetNumberOfPoints() <= 0) {
        result.imageData = nullptr;
        result.errorMessage = "Not a readable 2-D FITS image: " + request.layerFilepath;
        return result;
    }

    QElapsedTimer payloadTimer;
    payloadTimer.start();
    AstroUtils astroMaster(request.masterFilepath);
    AstroUtils astroNewLayer(request.layerFilepath);

    // The plane laid over the image must be on the sky (#875): a cube is one
    // plane of it, a position-velocity cube or an RA-by-velocity image is not.
    // Checked before the WCS test below, whose message ("no celestial solution")
    // would hide the reason. The backend path runs the same check.
    const auto check = visivo::cubelayer::checkSkyPlane(visivo::cubelayer::axesOf(astroNewLayer));
    if (!check.ok) {
        result.imageData = nullptr;
        result.errorMessage = check.error.toStdString();
        return result;
    }

    // A layer that covers none of the master's sky is not a layer. Aligning it
    // anyway succeeds — the WCS puts it where it belongs, off the edge of the
    // image — so the load reports success and nothing appears on screen.
    if (astroMaster.isSimulation() || astroNewLayer.isSimulation()) {
        // Name the image: "one of these" sent the user to check the wrong
        // header. The reader finds no WCS in a header it cannot read either
        // (a compressed file, which the window routes through the backend).
        const std::string &which = astroNewLayer.isSimulation() ? request.layerFilepath
                                                                : request.masterFilepath;
        result.imageData = nullptr;
        result.errorMessage = "No celestial solution could be read from the header of "
                + QFileInfo(QString::fromStdString(which)).fileName().toStdString()
                + " (pixel coordinates only), so there is no way to line the two images up.";
        return result;
    }
    // A cube is added as one plane of it: the first channel with data, as 2-D
    // pixels, so the whole cube is not kept for the sake of one plane. The
    // backend path reads the same plane by the same rule (loadRemoteImageLayer).
    // Marked as one, though it is now a 2-D plane: #872 keeps such a layer from
    // becoming the base when the base layer is removed.
    result.fromCube = visivo::cubelayer::isCubeLayer({}, dims[2]);
    if (dims[2] > 1) {
        const std::size_t planePixels = static_cast<std::size_t>(dims[0]) * dims[1];
        const auto *pixels = static_cast<const float *>(result.imageData->GetScalarPointer());
        const int channel = visivo::cubelayer::firstFinitePlane(pixels, planePixels, dims[2]);
        if (channel < 0) {
            result.imageData = nullptr;
            result.errorMessage = "Every channel of this cube is blank, so there is nothing to "
                                  "show as a layer.";
            return result;
        }
        vtkNew<vtkImageData> plane;
        plane->SetDimensions(dims[0], dims[1], 1);
        plane->AllocateScalars(VTK_FLOAT, 1);
        auto *out = static_cast<float *>(plane->GetScalarPointer());
        std::copy(pixels + channel * planePixels, pixels + (channel + 1) * planePixels, out);
        double lo = std::numeric_limits<double>::infinity();
        double hi = -lo;
        for (std::size_t i = 0; i < planePixels; ++i) {
            if (std::isfinite(out[i])) {
                lo = std::min<double>(lo, out[i]);
                hi = std::max<double>(hi, out[i]);
            }
        }
        result.scalarRange = { lo, hi };
        result.imageData = plane;
        result.planeNote = visivo::cubelayer::describePlane(channel, dims[2], check.stokes)
                                   .toStdString();
    }
    if (!request.ignoreOverlap && !astroMaster.overlap(astroNewLayer)) {
        result.imageData = nullptr;
        result.noOverlap = true;
        result.errorMessage = "This image covers none of the sky the current image covers, "
                              "so it cannot be layered on top of it.";
        return result;
    }

    const double scalingFactor = astroNewLayer.getSecPix() / astroMaster.getSecPix();
    result.spacing = { scalingFactor, scalingFactor, 1. };

    // The layer's first pixel on the master's pixel grid, and the tilt of its
    // +Y axis there. libwcs counts from 1 and the images from 0: placeOnto owns
    // that offset (#880).
    AstroUtils::Placement placement;
    if (!astroNewLayer.placeOnto(astroMaster, 0., 0., 100., placement)) {
        result.imageData = nullptr;
        result.errorMessage = "The alignment of this layer to the image produced no usable "
                              "geometry (incompatible WCS?).";
        return result;
    }
    result.origin = { placement.originX, placement.originY, 0. };
    result.rotationDegrees = placement.rotationDegrees;
    qDebug().noquote() << QStringLiteral("[perf][layer] payload preparation: %1 ms").arg(
            payloadTimer.elapsed());

    result.valid = true;
    qDebug().noquote()
            << QStringLiteral("[perf][layer] load total: %1 ms").arg(totalTimer.elapsed());
    return result;
}
