#include "BackendClient.h"
#include "SessionDatasetEvents.h"
#include "DiagnosticsManager.h"
#include "SofiaSuggest.h"   // visivo::refusalText

#include <QByteArray>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcessEnvironment>
#include <QThreadStorage>
#include <QDebug>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrent/QtConcurrent>
#include <QFuture>
#include <QFutureSynchronizer>
#include <QUrl>
#include <QUrlQuery>

#include <limits>

// ── Private helpers ───────────────────────────────────────────────────────────

// ── BackendClient: Products domain (extracted verbatim) ──

namespace {
static BackendProductFitsResult parseProductFits(const QByteArray &payload,
                                                   const QString &error)
{
    BackendProductFitsResult r;
    if (!error.isEmpty()) { r.error = error; return r; }
    const QJsonObject o = QJsonDocument::fromJson(payload).object();
    r.valid             = o.value(QStringLiteral("valid")).toBool();
    r.error             = o.value(QStringLiteral("error")).toString();
    r.outputPath        = o.value(QStringLiteral("output_path")).toString();
    r.workspaceFilename = o.value(QStringLiteral("workspace_filename")).toString();
    r.width             = o.value(QStringLiteral("width")).toInt();
    r.height            = o.value(QStringLiteral("height")).toInt();
    r.rangeMin          = o.value(QStringLiteral("range_min")).toDouble();
    r.rangeMax          = o.value(QStringLiteral("range_max")).toDouble();
    return r;
}
}  // namespace

BackendProductFitsResult BackendClient::mapMath(const QString &datasetId, const QString &op,
                                                  const QString &datasetIdB,
                                                  double freqA, double freqB) const
{
    QJsonObject body{
        { QStringLiteral("dataset_id"), datasetId },
        { QStringLiteral("op"),         op },
    };
    if (!datasetIdB.isEmpty()) body[QStringLiteral("dataset_id_b")] = datasetIdB;
    if (freqA > 0.0)           body[QStringLiteral("freq_a")] = freqA;
    if (freqB > 0.0)           body[QStringLiteral("freq_b")] = freqB;
    QString error;
    const QByteArray payload =
            performPostRetryingBackpressure(QUrl(m_baseUrl + QStringLiteral("/v1/products/map_math")),
                        QJsonDocument(body), error);
    return parseProductFits(payload, error);
}

BackendProductFitsResult BackendClient::mosaic(const QStringList &datasetIds,
                                                 const QString &weightMode) const
{
    QJsonArray ids;
    for (const QString &id : datasetIds) ids.append(id);
    QJsonObject body{
        { QStringLiteral("dataset_ids"), ids },
        { QStringLiteral("weight_mode"), weightMode },
    };
    QString error;
    const QByteArray payload =
            performPostRetryingBackpressure(QUrl(m_baseUrl + QStringLiteral("/v1/products/mosaic")),
                        QJsonDocument(body), error);
    return parseProductFits(payload, error);
}

BackendPublicationFigureResult BackendClient::publicationFigure(const QJsonObject &body) const
{
    QString error;
    const QByteArray payload =
            performPostRetryingBackpressure(QUrl(m_baseUrl + QStringLiteral("/v1/products/publication_figure")),
                        QJsonDocument(body), error);
    BackendPublicationFigureResult r;
    if (!error.isEmpty()) { r.error = error; return r; }
    const QJsonObject o = QJsonDocument::fromJson(payload).object();
    r.valid      = o.value(QStringLiteral("valid")).toBool();
    r.error      = o.value(QStringLiteral("error")).toString();
    r.outputPath = o.value(QStringLiteral("output_path")).toString();
    r.workspaceFilename = o.value(QStringLiteral("workspace_filename")).toString();
    r.format     = o.value(QStringLiteral("format")).toString();
    r.width      = o.value(QStringLiteral("width")).toInt();
    r.height     = o.value(QStringLiteral("height")).toInt();
    r.hasWcs     = o.value(QStringLiteral("has_wcs")).toBool();
    r.regionsDrawn = o.value(QStringLiteral("regions_drawn")).toInt();
    for (const QJsonValue &n : o.value(QStringLiteral("notes")).toArray())
        r.notes << n.toString();
    r.png = QByteArray::fromBase64(o.value(QStringLiteral("png_base64")).toString().toLatin1());
    return r;
}

BackendFigureColourMaps BackendClient::publicationFigureColourMaps(const QStringList &names) const
{
    // Not the backpressure variant: this is no compute slot, so a 429 is not waited out.
    QString error;
    const QByteArray payload = performPost(
            QUrl(m_baseUrl + QStringLiteral("/v1/products/figure_colour_maps")),
            QJsonDocument(QJsonObject{ { QStringLiteral("names"), QJsonArray::fromStringList(names) } }),
            error);
    BackendFigureColourMaps out;
    if (!error.isEmpty())
        return out;
    const QJsonObject o = QJsonDocument::fromJson(payload).object();
    if (!o.value(QStringLiteral("maps")).isArray())
        return out;
    for (const QJsonValue &v : o.value(QStringLiteral("maps")).toArray()) {
        const QJsonObject m = v.toObject();
        out.maps.append({ m.value(QStringLiteral("name")).toString(),
                          m.value(QStringLiteral("exact")).toBool(true),
                          m.value(QStringLiteral("drawn_as")).toString() });
    }
    for (const QJsonValue &n : o.value(QStringLiteral("extra")).toArray())
        out.extra << n.toString();
    out.valid = true;
    return out;
}

BackendImageQualityResult BackendClient::imageQuality(const QString &datasetId) const
{
    QJsonObject body{ { QStringLiteral("dataset_id"), datasetId } };
    QString error;
    const QByteArray payload =
            performPostRetryingBackpressure(QUrl(m_baseUrl + QStringLiteral("/v1/products/image_quality")),
                        QJsonDocument(body), error);
    BackendImageQualityResult r;
    if (!error.isEmpty()) { r.error = error; return r; }
    const QJsonObject o = QJsonDocument::fromJson(payload).object();
    r.valid   = o.value(QStringLiteral("valid")).toBool();
    r.error   = o.value(QStringLiteral("error")).toString();
    r.metrics = o.value(QStringLiteral("metrics")).toObject().toVariantMap();
    // The brightnesses are in the unit the window shows, like every image route's (#856).
    visivo::units::scaleImageQualityMetrics(r.metrics, displayValueScale(datasetId));
    return r;
}

BackendLteCoResult BackendClient::lteCo(const QJsonObject &body) const
{
    QString error;
    const QByteArray payload = performPostRetryingBackpressure(
            QUrl(m_baseUrl + QStringLiteral("/v1/products/lte_co")), QJsonDocument(body), error);
    BackendLteCoResult r;
    if (!error.isEmpty()) {
        r.error = error;
        return r;
    }
    r.payload = QJsonDocument::fromJson(payload).object();
    r.valid = r.payload.value(QStringLiteral("valid")).toBool();
    r.error = r.payload.value(QStringLiteral("error")).toString();
    if (!r.valid && r.error.isEmpty())
        r.error = QStringLiteral("The backend gave no answer the client could read.");
    return r;
}

BackendAperturePhotometryResult BackendClient::requestAperturePhotometry(
        const QString &datasetId,
        double raDeg, double decDeg,
        double apertureArcsec,
        double annulusInnerArcsec,
        double annulusOuterArcsec,
        int channel)
{
    BackendAperturePhotometryResult result;
    QString error;
    QJsonObject bodyObj{
        { QStringLiteral("dataset_id"),           datasetId },
        { QStringLiteral("ra_deg"),               raDeg },
        { QStringLiteral("dec_deg"),              decDeg },
        { QStringLiteral("aperture_arcsec"),      apertureArcsec },
        { QStringLiteral("annulus_inner_arcsec"), annulusInnerArcsec },
        { QStringLiteral("annulus_outer_arcsec"), annulusOuterArcsec },
    };
    if (channel >= 0)
        bodyObj[QStringLiteral("channel")] = channel;
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/photometry/aperture/") + datasetId),
                        QJsonDocument(bodyObj), error);
    if (!error.isEmpty()) { result.error = error; return result; }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    result.valid               = obj.value(QStringLiteral("valid")).toBool();
    result.error               = obj.value(QStringLiteral("error")).toString();
    // These four are nullable: flux_jy / flux_err_jy are null unless the data are
    // per-beam with a known beam, the raw sum is null when blanked pixels fall in
    // the aperture, and the error is null when no annulus was given so the
    // background was never measured. QJsonValue::toDouble() turns null into 0.0,
    // which reads as a measured zero flux — NaN is this parser's convention for
    // "not available" (see the deconvolved sizes below).
    const auto nullableDouble = [&obj](const char *key) {
        const QJsonValue v = obj.value(QLatin1String(key));
        return v.isNull() || v.isUndefined() ? std::numeric_limits<double>::quiet_NaN()
                                             : v.toDouble();
    };
    result.fluxJy              = nullableDouble("flux_jy");
    result.fluxErrJy           = nullableDouble("flux_err_jy");
    result.flux                = nullableDouble("flux");
    result.fluxErr             = nullableDouble("flux_err");
    result.fluxUnit            = obj.value(QStringLiteral("flux_unit")).toString();
    result.backgroundJyPerPix  = obj.value(QStringLiteral("background_jy_per_pix")).toDouble();
    result.nPixAperture        = obj.value(QStringLiteral("n_pix_aperture")).toInt();
    result.apertureAreaPix     = obj.value(QStringLiteral("aperture_area_pix")).toDouble();
    result.channel             = obj.value(QStringLiteral("channel")).toInt(-1);
    result.pixX                = obj.value(QStringLiteral("pix_x")).toDouble();
    result.pixY                = obj.value(QStringLiteral("pix_y")).toDouble();
    result.pixelScaleArcsec    = obj.value(QStringLiteral("pixel_scale_arcsec")).toDouble();
    return result;
}

visivo::imagefit::Result BackendClient::requestImageFit(const QString &datasetId,
                                                        const visivo::imagefit::Request &request)
{
    QString error;
    // The route refuses a bad region or component with a 422 whose `detail`
    // says why: that sentence is what the user reads.
    const QByteArray raw = performPostRetryingBackpressure(
            QUrl(m_baseUrl + QStringLiteral("/v1/photometry/image_fit/") + datasetId),
            QJsonDocument(visivo::imagefit::requestBody(request)), error);
    if (!error.isEmpty()) {
        visivo::imagefit::Result result;
        const QString detail = raw.trimmed().isEmpty()
                ? QString()
                : QJsonDocument::fromJson(raw).object().value(QStringLiteral("detail")).toString();
        result.error = detail.isEmpty() ? error : detail;
        return result;
    }
    return visivo::imagefit::parseResult(QJsonDocument::fromJson(raw).object());
}

BackendGaussFit2DResult BackendClient::requestGaussFit2D(
        const QString &datasetId,
        double raDeg, double decDeg,
        double boxArcsec,
        int channel)
{
    BackendGaussFit2DResult result;
    QString error;
    QJsonObject bodyObj{
        { QStringLiteral("dataset_id"), datasetId },
        { QStringLiteral("ra_deg"),     raDeg },
        { QStringLiteral("dec_deg"),    decDeg },
        { QStringLiteral("box_arcsec"), boxArcsec },
    };
    if (channel >= 0)
        bodyObj[QStringLiteral("channel")] = channel;
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/photometry/gaussfit/") + datasetId),
                        QJsonDocument(bodyObj), error);
    if (!error.isEmpty()) { result.error = error; return result; }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    result.valid               = obj.value(QStringLiteral("valid")).toBool();
    result.error               = obj.value(QStringLiteral("error")).toString();
    result.peakJyBeam          = obj.value(QStringLiteral("peak_jy_beam")).toDouble();
    result.integratedFluxJy    = obj.value(QStringLiteral("integrated_flux_jy")).toDouble();
    result.majorArcsec         = obj.value(QStringLiteral("major_arcsec")).toDouble();
    result.minorArcsec         = obj.value(QStringLiteral("minor_arcsec")).toDouble();
    result.paDeg               = obj.value(QStringLiteral("pa_deg")).toDouble();
    result.fitRms              = obj.value(QStringLiteral("fit_rms")).toDouble();
    result.centerPixX          = obj.value(QStringLiteral("center_pix_x")).toDouble();
    result.centerPixY          = obj.value(QStringLiteral("center_pix_y")).toDouble();
    result.background          = obj.value(QStringLiteral("background")).toDouble();
    const QJsonValue dmaj = obj.value(QStringLiteral("deconvolved_major_arcsec"));
    const QJsonValue dmin = obj.value(QStringLiteral("deconvolved_minor_arcsec"));
    result.deconvolvedMajorArcsec = dmaj.isNull() ? std::numeric_limits<double>::quiet_NaN()
                                                   : dmaj.toDouble();
    result.deconvolvedMinorArcsec = dmin.isNull() ? std::numeric_limits<double>::quiet_NaN()
                                                   : dmin.toDouble();
    const QJsonValue dpa = obj.value(QStringLiteral("deconvolved_pa_deg"));
    result.deconvolvedPaDeg = dpa.isNull() ? std::numeric_limits<double>::quiet_NaN()
                                           : dpa.toDouble();
    return result;
}

namespace {
BackendReprojectResult parseReproject(const QByteArray &raw)
{
    BackendReprojectResult result;
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    result.valid         = obj.value(QStringLiteral("valid")).toBool();
    result.error         = obj.value(QStringLiteral("error")).toString();
    result.newDatasetId  = obj.value(QStringLiteral("new_dataset_id")).toString();
    visivo::SessionDatasetEvents::notifyIfNew(result.newDatasetId);   // #885
    result.width         = obj.value(QStringLiteral("width")).toInt();
    result.height        = obj.value(QStringLiteral("height")).toInt();
    result.rangeMin      = obj.value(QStringLiteral("range_min")).toDouble();
    result.rangeMax      = obj.value(QStringLiteral("range_max")).toDouble();
    result.finiteFraction = obj.value(QStringLiteral("finite_fraction")).toDouble(-1.);
    result.blankFraction = obj.value(QStringLiteral("blank_fraction")).toDouble(-1.);
    result.blankNote     = obj.value(QStringLiteral("blank_note")).toString();
    result.sourcePlanes  = obj.value(QStringLiteral("source_planes")).toInt(0);
    result.bunit         = obj.value(QStringLiteral("bunit")).toString();
    result.outputPath    = obj.value(QStringLiteral("output_path")).toString();
    result.order         = obj.value(QStringLiteral("order")).toInt();
    return result;
}
}  // namespace

BackendReprojectResult BackendClient::requestReproject(
        const QString &datasetId,
        const QVariantMap &targetWcs,
        int targetNy, int targetNx,
        int order)
{
    BackendReprojectResult result;
    QString error;
    QJsonObject wcsObj;
    for (auto it = targetWcs.constBegin(); it != targetWcs.constEnd(); ++it)
        wcsObj.insert(it.key(), QJsonValue::fromVariant(it.value()));
    const QJsonDocument body(QJsonObject{
        { QStringLiteral("dataset_id"),   datasetId },
        { QStringLiteral("target_wcs"),   wcsObj },
        { QStringLiteral("target_shape"), QJsonArray{ targetNy, targetNx } },
        { QStringLiteral("order"),        order },
    });
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/astrometry/reproject/") + datasetId),
                        body, error);
    if (!error.isEmpty()) { result.error = error; return result; }
    return parseReproject(raw);
}

BackendReprojectResult BackendClient::requestReprojectOnto(
        const QString &datasetId,
        const QString &referenceDatasetId,
        int order)
{
    BackendReprojectResult result;
    QString error;
    const QJsonDocument body(QJsonObject{
        { QStringLiteral("dataset_id"),           datasetId },
        { QStringLiteral("reference_dataset_id"), referenceDatasetId },
        { QStringLiteral("order"),                order },
    });
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/astrometry/reproject/") + datasetId),
                        body, error);
    if (!error.isEmpty()) { result.error = error; return result; }
    return parseReproject(raw);
}

BackendCrossmatchResult BackendClient::requestCrossmatch(
        const QString &datasetId,
        double radiusArcsec,
        const QString &catalogue)
{
    BackendCrossmatchResult result;
    QString error;
    const QUrl url(m_baseUrl
                   + QStringLiteral("/v1/astrometry/crossmatch/") + datasetId
                   + QStringLiteral("?radius_arcsec=") + QString::number(radiusArcsec)
                   + QStringLiteral("&catalogue=") + catalogue);
    int status = 0;
    const QByteArray raw = performGet(url, error, nullptr, &status);
    if (!error.isEmpty()) {
        // The route says why in its `detail` ("SIMBAD (CDS) is not reachable right
        // now…"); Qt's own text is "Error transferring http://…: Internal Server
        // Error". A body that is not a JSON object (a proxy's page) is not shown.
        const bool jsonBody = QJsonDocument::fromJson(raw).isObject();
        result.error = jsonBody ? visivo::refusalText(status, raw, error) : error;
        return result;
    }
    return parseCrossmatch(raw);
}

BackendCrossmatchResult BackendClient::parseCrossmatch(const QByteArray &raw)
{
    BackendCrossmatchResult result;
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    result.valid           = obj.value(QStringLiteral("valid")).toBool();
    result.error           = obj.value(QStringLiteral("error")).toString();
    result.nSources        = obj.value(QStringLiteral("n_sources")).toInt();
    result.truncated       = obj.value(QStringLiteral("truncated")).toBool();
    result.centreRaDeg     = obj.value(QStringLiteral("centre_ra_deg")).toDouble();
    result.centreDecDeg    = obj.value(QStringLiteral("centre_dec_deg")).toDouble();
    result.searchRadiusDeg = obj.value(QStringLiteral("search_radius_deg")).toDouble();
    for (const QJsonValue &f : obj.value(QStringLiteral("extra_fields")).toArray())
        result.extraFields.append(f.toString());
    const QJsonArray srcArr = obj.value(QStringLiteral("sources")).toArray();
    result.sources.reserve(srcArr.size());
    for (const QJsonValue &v : srcArr) {
        const QJsonObject so = v.toObject();
        BackendCrossmatchSource src;
        src.raDeg            = so.value(QStringLiteral("ra_deg")).toDouble();
        src.decDeg           = so.value(QStringLiteral("dec_deg")).toDouble();
        src.name             = so.value(QStringLiteral("name")).toString();
        src.catalogueId      = so.value(QStringLiteral("catalogue_id")).toString();
        src.separationArcsec = so.value(QStringLiteral("separation_arcsec")).toDouble();
        // The values come in the order of extra_fields (a JSON object would lose it).
        const QJsonArray extra = so.value(QStringLiteral("extra")).toArray();
        for (int i = 0; i < result.extraFields.size() && i < extra.size(); ++i)
            src.extra.append({ result.extraFields.at(i), extra.at(i).toString() });
        result.sources.append(src);
    }
    return result;
}
