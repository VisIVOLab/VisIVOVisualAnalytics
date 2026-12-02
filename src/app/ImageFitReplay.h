#ifndef IMAGEFITREPLAY_H
#define IMAGEFITREPLAY_H
// ImageFitReplay.h
// The replay record of a component fit (issue #493): the service call that
// regenerates it, with the request under the route's own field names, so the
// exported recipe can be posted back as it is. The fit reads a dataset: on an
// image or a cube's 2-D slice the one the window opened; on a moment map the
// file the moment was written to first (CosmologyReplay's moment steps come
// before this one).
//
// tests/test_image_fit_request.cpp reads the request model out of
// backend/app/routers/photometry.py and checks the recorded keys against it.

#include "ImageFitRequest.h"
#include "ProductRegistry.h"

#include <QString>

namespace visivo::imagefit {

inline QString route() { return QStringLiteral("/v1/photometry/image_fit/{dataset_id}"); }

inline ReplayStep step(const Request &request, const QString &datasetNote = {})
{
    return ReplayStep{ route(), requestBody(request).toVariantMap(), datasetNote };
}

}   // namespace visivo::imagefit

#endif
