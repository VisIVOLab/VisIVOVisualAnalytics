#ifndef ImageFitMaps_h
#define ImageFitMaps_h
// ImageFitMaps.h
// The model and residual maps of a component fit (issue #493) as VTK images,
// for the viewer that shows them as products. Both viewers build them here, so
// a map sits at the same place on the image whichever window made it: its
// pixel (0, 0) is the fitted window's corner, at full-resolution pixel
// (x0, y0) of the image the fit was run on.

#include "app/ImageFitRequest.h"
#include "vtk/ImageLayerLoadTask.h"

#include <vtkImageData.h>
#include <vtkSmartPointer.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace visivo::imagefit {

/// float32 ``bytes`` (``h`` rows of ``w``) as an image whose origin is
/// ``(x0, y0)``, so layers overlay by world position. Null when the bytes are
/// not that size.
inline vtkSmartPointer<vtkImageData> mapImage(const QByteArray &bytes, int x0, int y0, int w, int h)
{
    const qsizetype n = static_cast<qsizetype>(w) * h;
    if (w <= 0 || h <= 0 || bytes.size() != n * static_cast<qsizetype>(sizeof(float)))
        return nullptr;
    auto img = vtkSmartPointer<vtkImageData>::New();
    img->SetExtent(0, w - 1, 0, h - 1, 0, 0);
    img->SetOrigin(x0, y0, 0.0);
    img->SetSpacing(1.0, 1.0, 1.0);
    img->AllocateScalars(VTK_FLOAT, 1);
    std::memcpy(img->GetScalarPointer(), bytes.constData(), static_cast<std::size_t>(bytes.size()));
    return img;
}

/// The layer result for a derived map: ImageLayer::applyLoadResult re-applies
/// result.origin and result.spacing over whatever the image carries, so a map
/// whose result kept the {0,0,0}/{1,1,1} defaults was drawn at the image's
/// lower-left corner whatever its own origin (a box fit's model and residual sat
/// at pixel 0 instead of over the box). The placement goes onto the result here.
inline void adoptImagePlacement(ImageLayerLoadResult &result, vtkImageData *img)
{
    if (!img)
        return;
    double origin[3], spacing[3];
    img->GetOrigin(origin);
    img->GetSpacing(spacing);
    result.origin = { origin[0], origin[1], origin[2] };
    result.spacing = { spacing[0], spacing[1], spacing[2] };
}

/// Finite range of the map's values; false when it has none.
inline bool mapRange(const QByteArray &bytes, double *lo, double *hi)
{
    const auto *v = reinterpret_cast<const float *>(bytes.constData());
    const qsizetype n = bytes.size() / static_cast<qsizetype>(sizeof(float));
    bool any = false;
    double a = 0.0, b = 0.0;
    for (qsizetype i = 0; i < n; ++i) {
        if (!std::isfinite(v[i]))
            continue;
        if (!any) {
            a = b = v[i];
            any = true;
        } else {
            a = std::min<double>(a, v[i]);
            b = std::max<double>(b, v[i]);
        }
    }
    if (any) {
        *lo = a;
        *hi = b;
    }
    return any;
}

}   // namespace visivo::imagefit

#endif
