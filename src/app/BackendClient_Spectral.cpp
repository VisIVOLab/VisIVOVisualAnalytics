#include "BackendClient.h"
#include "BackendTaskFollow.h"
#include "SofiaSuggest.h"
#include "TaskQuitDrain.h"
#include "SessionDatasetEvents.h"
#include "BackendHeaders.h"
#include "BackendTaskFollow.h"
#include "DiagnosticsManager.h"
#include "LineFitRequest.h"
#include "HistogramCounts.h"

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

// ── BackendClient: Spectral domain (extracted verbatim) ──

namespace {
/// @p scale is the display scale of the dataset (BackendClient::displayValueScale):
/// the spectrum is shown in the brightness unit the window shows (issue #582).
static BackendSpectrumResult parseSpectrum(const QByteArray &raw, const QString &error,
                                           double scale = 1.0)
{
    BackendSpectrumResult r;
    if (!error.isEmpty()) { r.error = error; return r; }
    const QJsonObject o = QJsonDocument::fromJson(raw).object();
    r.valid        = o.value(QStringLiteral("valid")).toBool();
    r.error        = o.value(QStringLiteral("error")).toString();
    r.spectralUnit = o.value(QStringLiteral("spectral_unit")).toString();
    r.spectralType = o.value(QStringLiteral("spectral_type")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("spectral_axis")).toArray())
        r.spectralAxis.append(v.toDouble());
    for (const QJsonValue &v : o.value(QStringLiteral("values")).toArray())
        r.values.append(v.isNull() ? std::numeric_limits<double>::quiet_NaN()
                                   : v.toDouble() * scale);
    r.nPix = o.value(QStringLiteral("n_pix")).toInteger(0);
    return r;
}
}  // namespace

BackendLinewidthResult BackendClient::fetchLinewidthBinary(const QString &datasetId,
                                                            int channelStart, int channelEnd,
                                                            bool maskEnabled, float threshold,
                                                            double restFreqHz, bool fast)
{
    BackendLinewidthResult result;
    QString error;
    const QJsonDocument body(linewidthRequestBody(datasetId, channelStart, channelEnd, maskEnabled,
                                           static_cast<double>(threshold) / displayValueScale(datasetId),
                                           restFreqHz, fast));
    QMap<QString, QString> headers;
    const QByteArray payload =
            performPostRetryingBackpressure(QUrl(m_baseUrl + QStringLiteral("/v1/spectral/linewidth/binary")),
                        body, error, &headers);
    if (!error.isEmpty()) {
        result.error = error;
        return result;
    }
    // The binary frames carry no in-band metadata; the backend surfaces the map units as
    // response headers (X-Fwhm-Unit / X-Ew-Unit) so the FWHM/EW products can be labelled.
    result.fwhmUnit = headers.value(QByteArray(VisivoHeaders::FWHM_UNIT).toLower());
    result.ewUnit   = headers.value(QByteArray(VisivoHeaders::EW_UNIT).toLower());
    result.notes    = headers.value(QByteArray(VisivoHeaders::LINEWIDTH_NOTES).toLower());
    // Parse the two concatenated binary frames (FWHM then EW).
    int offset = 0;
    BinaryArrayResult fwhm, ew;
    if (!parseBinaryFrame(payload, offset, fwhm)) {
        result.error = fwhm.error;
        return result;
    }
    if (!parseBinaryFrame(payload, offset, ew)) {
        result.error = ew.error;
        return result;
    }
    result.valid  = true;
    result.width  = fwhm.cols;
    result.height = fwhm.rows;
    result.binaryPayload = payload;
    return result;
}

BackendLinewidthResult BackendClient::fetchLinewidthFollowingTask(
        const QString &datasetId, int channelStart, int channelEnd, bool maskEnabled,
        float threshold, double restFreqHz, bool fast, visivo::BackendTaskControl *control)
{
    const BackendTaskCreateResult created = createLinewidthTask(
            datasetId, channelStart, channelEnd, maskEnabled, threshold, restFreqHz, fast);
    const visivo::TaskFollowResult followed = visivo::followBackendTask(
            *this, created, QStringLiteral("[linewidth][task]"), control);
    if (followed.outcome == visivo::TaskOutcome::Completed)
        return parseLinewidthTaskResult(followed.status.resultObject);
    if (followed.fallBackToSync()) {
        // An older backend: the synchronous route, which cannot be cancelled.
        if (control)
            control->setPhase(visivo::TaskPhase::Synchronous);
        DiagnosticsManager::instance()->publish(
                DiagnosticsLevel::Warning, DiagnosticsCategory::Task,
                QStringLiteral("BackendClient"),
                QStringLiteral("This backend has no /v1/tasks/linewidth route; computing with "
                               "the synchronous request (no cancel)."),
                datasetId, m_sessionId, QStringLiteral("linewidth"));
        return fetchLinewidthBinary(datasetId, channelStart, channelEnd, maskEnabled, threshold,
                                    restFreqHz, fast);
    }
    BackendLinewidthResult result;
    result.error = followed.error;
    result.cancelled = followed.stoppedByUser();
    return result;
}

BackendCubeStatsResult BackendClient::fetchCubeStats(const QString &datasetId)
{
    BackendCubeStatsResult result;
    QString error;
    const QUrl url(m_baseUrl + QStringLiteral("/v1/analysis/cube-stats/") + datasetId);
    const QByteArray raw = performGet(url, error);
    if (!error.isEmpty()) {
        result.error = error;
        return result;
    }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    if (!obj.value(QStringLiteral("valid")).toBool(true)) {
        result.error = obj.value(QStringLiteral("error")).toString();
        return result;
    }
    result.valid        = true;
    result.validCount   = static_cast<long>(obj.value(QStringLiteral("valid_count")).toDouble());
    result.blankedCount = static_cast<long>(obj.value(QStringLiteral("blanked_count")).toDouble());
    result.min          = obj.value(QStringLiteral("min")).toDouble();
    result.max          = obj.value(QStringLiteral("max")).toDouble();
    result.mean         = obj.value(QStringLiteral("mean")).toDouble();
    result.median       = obj.value(QStringLiteral("median")).toDouble();
    result.std          = obj.value(QStringLiteral("std")).toDouble();
    result.rms          = obj.value(QStringLiteral("rms")).toDouble();
    result.sum          = obj.value(QStringLiteral("sum")).toDouble();
    result.medianExact  = obj.value(QStringLiteral("median_exact")).toBool();
    result.bunit        = obj.value(QStringLiteral("bunit")).toString();
    result.histogramCounts = visivo::parseHistogramCounts(obj);
    result.histogramMin = result.min;
    result.histogramMax = result.max;
    result.histogramPositiveP1 = obj.value(QStringLiteral("histogram_positive_p1")).toDouble();
    // A simulation volume shown in physical units (issue #524), a radio cube in
    // another brightness unit (#582): the statistics are linear in the values, and
    // the histogram's axis is one of them (the 3-D view's numbers are all in the
    // unit shown, so the colour editor's axis must be too).
    if (const double scale = displayValueScale(datasetId); scale != 1.0) {
        for (double *v : { &result.min, &result.max, &result.mean, &result.median, &result.std,
                           &result.rms, &result.sum, &result.histogramMin, &result.histogramMax,
                           &result.histogramPositiveP1 })
            *v *= scale;
    }
    return result;
}

BackendBaselineResult BackendClient::requestBaseline(const QString &datasetId,
                                                      int channelStart, int channelEnd,
                                                      int polyOrder,
                                                      const QString &method,
                                                      const QVector<QPair<int,int>> &lineFreeRanges)
{
    BackendBaselineResult result;
    QString error;
    // Encode line-free ranges as [[start,end],...] pairs
    QJsonArray lfcArray;
    for (const auto &range : lineFreeRanges) {
        QJsonArray pair;
        pair.append(range.first);
        pair.append(range.second);
        lfcArray.append(pair);
    }
    const QJsonDocument body(QJsonObject{
            { QStringLiteral("session_id"),         m_sessionId },
            { QStringLiteral("dataset_id"),         datasetId },
            { QStringLiteral("channel_start"),      channelStart },
            { QStringLiteral("channel_end"),        channelEnd },
            { QStringLiteral("poly_order"),         polyOrder },
            { QStringLiteral("method"),             method },
            { QStringLiteral("line_free_channels"), lfcArray } });
    const QByteArray raw =
            performPost(QUrl(m_baseUrl
                             + QStringLiteral("/v1/spectral/baseline/")
                             + m_sessionId + QStringLiteral("/") + datasetId),
                        body, error);
    if (!error.isEmpty()) {
        result.error = error;
        return result;
    }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    result.valid         = obj.value(QStringLiteral("valid")).toBool();
    result.error         = obj.value(QStringLiteral("error")).toString();
    result.newDatasetId  = obj.value(QStringLiteral("new_dataset_id")).toString();
    visivo::SessionDatasetEvents::notifyIfNew(result.newDatasetId);   // #885
    result.width         = obj.value(QStringLiteral("width")).toInt();
    result.height        = obj.value(QStringLiteral("height")).toInt();
    result.depth         = obj.value(QStringLiteral("depth")).toInt();
    result.rangeMin      = obj.value(QStringLiteral("range_min")).toDouble();
    result.rangeMax      = obj.value(QStringLiteral("range_max")).toDouble();
    result.polyOrder     = obj.value(QStringLiteral("poly_order")).toInt();
    result.fitChannels   = obj.value(QStringLiteral("fit_channels")).toInt();
    result.outputPath    = obj.value(QStringLiteral("output_path")).toString();
    result.rmsBefore     = obj.value(QStringLiteral("rms_before")).toDouble();
    result.rmsAfter      = obj.value(QStringLiteral("rms_after")).toDouble();
    result.method        = obj.value(QStringLiteral("method")).toString(method);
    result.warning       = obj.value(QStringLiteral("warning")).toString();
    return result;
}

BackendDynspecDedisperseResult BackendClient::dedisperseDynspec(
        const QString &datasetId,
        double dmPcCm3,
        double refFreqMhz,
        const QString &outputBasename)
{
    BackendDynspecDedisperseResult result;
    QString error;
    const QJsonDocument body(QJsonObject{
            { QStringLiteral("dataset_id"),      datasetId },
            { QStringLiteral("dm_pc_cm3"),       dmPcCm3 },
            { QStringLiteral("ref_freq_mhz"),    refFreqMhz },
            { QStringLiteral("output_basename"), outputBasename } });
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/dynspec/dedisperse")),
                        body, error);
    if (!error.isEmpty()) { result.error = error; return result; }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    result.valid             = obj.value(QStringLiteral("valid")).toBool(false);
    result.error             = obj.value(QStringLiteral("error")).toString();
    result.newDatasetId      = obj.value(QStringLiteral("new_dataset_id")).toString();
    visivo::SessionDatasetEvents::notifyIfNew(result.newDatasetId);   // #885
    result.outputPath        = obj.value(QStringLiteral("output_path")).toString();
    result.workspaceFilename = obj.value(QStringLiteral("workspace_filename")).toString();
    result.width             = obj.value(QStringLiteral("width")).toInt();
    result.height            = obj.value(QStringLiteral("height")).toInt();
    result.rangeMin          = obj.value(QStringLiteral("range_min")).toDouble();
    result.rangeMax          = obj.value(QStringLiteral("range_max")).toDouble();
    result.dmPcCm3           = obj.value(QStringLiteral("dm_pc_cm3")).toDouble();
    result.refFreqMhz        = obj.value(QStringLiteral("ref_freq_mhz")).toDouble();
    result.maxShiftSamples   = obj.value(QStringLiteral("max_shift_samples")).toInt();
    return result;
}

BackendDynspecPulseProfileResult BackendClient::pulseProfile(
        const QString &datasetId,
        double periodS,
        int nBins,
        double dmPcCm3,
        double freqStartMhz,
        double freqEndMhz)
{
    BackendDynspecPulseProfileResult result;
    QString error;
    const QJsonDocument body(QJsonObject{
            { QStringLiteral("dataset_id"),     datasetId },
            { QStringLiteral("period_s"),       periodS },
            { QStringLiteral("n_bins"),         nBins },
            { QStringLiteral("dm_pc_cm3"),      dmPcCm3 },
            { QStringLiteral("freq_start_mhz"), freqStartMhz },
            { QStringLiteral("freq_end_mhz"),   freqEndMhz } });
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/dynspec/pulse_profile")),
                        body, error);
    if (!error.isEmpty()) { result.error = error; return result; }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    result.valid    = obj.value(QStringLiteral("valid")).toBool(false);
    result.error    = obj.value(QStringLiteral("error")).toString();
    const QJsonArray phaseArr = obj.value(QStringLiteral("phase")).toArray();
    const QJsonArray profArr  = obj.value(QStringLiteral("profile")).toArray();
    const QJsonArray cntArr   = obj.value(QStringLiteral("counts")).toArray();
    result.phase.reserve(phaseArr.size());
    result.profile.reserve(profArr.size());
    result.counts.reserve(cntArr.size());
    for (const auto &v : phaseArr) result.phase.append(v.toDouble());
    for (const auto &v : profArr)  result.profile.append(v.toDouble());
    for (const auto &v : cntArr)   result.counts.append(v.toInt());
    result.peak      = obj.value(QStringLiteral("peak")).toDouble();
    result.sigmaMad  = obj.value(QStringLiteral("sigma_mad")).toDouble();
    result.snrPeak   = obj.value(QStringLiteral("snr_peak")).toDouble();
    result.periodS   = obj.value(QStringLiteral("period_s")).toDouble();
    result.dmPcCm3   = obj.value(QStringLiteral("dm_pc_cm3")).toDouble();
    result.nBins     = obj.value(QStringLiteral("n_bins")).toInt();
    result.nSamples  = obj.value(QStringLiteral("n_samples")).toInt();
    return result;
}

BackendDynspecRfiMaskResult BackendClient::rfiMask(
        const QString &datasetId,
        double nSigma,
        const QString &axis,
        const QString &outputBasename)
{
    BackendDynspecRfiMaskResult result;
    QString error;
    const QJsonDocument body(QJsonObject{
            { QStringLiteral("dataset_id"),      datasetId },
            { QStringLiteral("n_sigma"),         nSigma },
            { QStringLiteral("axis"),            axis },
            { QStringLiteral("output_basename"), outputBasename } });
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/dynspec/rfi_mask")),
                        body, error);
    if (!error.isEmpty()) { result.error = error; return result; }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    result.valid             = obj.value(QStringLiteral("valid")).toBool(false);
    result.error             = obj.value(QStringLiteral("error")).toString();
    result.newDatasetId      = obj.value(QStringLiteral("new_dataset_id")).toString();
    visivo::SessionDatasetEvents::notifyIfNew(result.newDatasetId);   // #885
    result.outputPath        = obj.value(QStringLiteral("output_path")).toString();
    result.workspaceFilename = obj.value(QStringLiteral("workspace_filename")).toString();
    result.width             = obj.value(QStringLiteral("width")).toInt();
    result.height            = obj.value(QStringLiteral("height")).toInt();
    result.flaggedFraction   = obj.value(QStringLiteral("flagged_fraction")).toDouble();
    result.nSigma            = obj.value(QStringLiteral("n_sigma")).toDouble();
    result.axis              = obj.value(QStringLiteral("axis")).toString();
    return result;
}

static QJsonDocument stackBody(const QStringList &datasetIds, const QString &method,
                               const QVector<double> &weights, const QString &weightBy)
{
    QJsonArray idsArray;
    for (const QString &id : datasetIds)
        idsArray.append(id);
    QJsonArray wArray;
    for (double w : weights)
        wArray.append(w);
    return QJsonDocument(QJsonObject{
            { QStringLiteral("dataset_ids"), idsArray },
            { QStringLiteral("method"),      method },
            { QStringLiteral("weights"),     wArray },
            { QStringLiteral("weight_by"),   weightBy } });
}

BackendStackResult BackendClient::fetchStack(const QStringList &datasetIds,
                                              const QString &method,
                                              const QVector<double> &weights,
                                              const QString &weightBy)
{
    BackendStackResult result;
    QString error;
    const QByteArray payload = performPostRetryingBackpressure(
            QUrl(m_baseUrl + QStringLiteral("/v1/spectral/stack")),
            stackBody(datasetIds, method, weights, weightBy), error);
    if (!error.isEmpty()) {
        // A refusal (cubes in different brightness units, 422) says why in the body; the
        // error is only Qt's HTTP phrase. 400 stands for "an HTTP refusal" to refusalText.
        result.error = visivo::refusalText(400, payload, error);
        return result;
    }
    const QJsonObject o = QJsonDocument::fromJson(payload).object();
    if (!o.value(QStringLiteral("valid")).toBool(false)) {
        result.error = o.value(QStringLiteral("error")).toString();
        return result;
    }
    // float32 samples, as the binary route sent them.
    const QByteArray data =
            QByteArray::fromBase64(o.value(QStringLiteral("data_base64")).toString().toLatin1());
    result.spectrum.rows = o.value(QStringLiteral("rows")).toInt(1);
    result.spectrum.cols = o.value(QStringLiteral("cols")).toInt();
    result.spectrum.data = data;
    if (data.size() != result.spectrum.rows * result.spectrum.cols * int(sizeof(float))) {
        result.error = QStringLiteral("The server's stacked spectrum is malformed.");
        return result;
    }
    result.valid  = true;
    result.method = method;
    result.nCubes = datasetIds.size();
    for (const QJsonValue &v : o.value(QStringLiteral("spectral_axis")).toArray())
        result.spectralAxis.append(v.isNull() ? std::numeric_limits<double>::quiet_NaN()
                                              : v.toDouble());
    result.spectralUnit = o.value(QStringLiteral("spectral_unit")).toString();
    result.spectralType = o.value(QStringLiteral("spectral_type")).toString();
    result.bunit        = o.value(QStringLiteral("bunit")).toString();
    result.note         = o.value(QStringLiteral("note")).toString();
    return result;
}

BackendTaskCreateResult BackendClient::createStackCubeTask(const QStringList &datasetIds,
                                                           const QString &method,
                                                           const QVector<double> &weights,
                                                           const QString &weightBy) const
{
    BackendTaskCreateResult result;
    // Not while quitting: the quit would have to cancel it (TaskQuitDrain.h).
    if (visivo::refuseTaskWhileQuitting(result.error))
        return result;
    QString error;
    const QByteArray payload =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/tasks/stack_cube")),
                        stackBody(datasetIds, method, weights, weightBy), error, nullptr,
                        &result.httpStatus);
    if (!error.isEmpty()) {
        // A refusal (shape or grid that differs, 422) says why in the body; performPost's error
        // is only Qt's HTTP phrase.
        result.error = visivo::refusalText(result.httpStatus, payload, error);
        return result;
    }
    const QJsonObject object = QJsonDocument::fromJson(payload).object();
    result.valid = object.value(QStringLiteral("valid")).toBool(false);
    result.error = object.value(QStringLiteral("error")).toString();
    result.taskId = object.value(QStringLiteral("task_id")).toString();
    result.status = object.value(QStringLiteral("status")).toString();
    return result;
}

BackendStackCubeResult BackendClient::stackCubeFollowingTask(const QStringList &datasetIds,
                                                             const QString &method,
                                                             const QVector<double> &weights,
                                                             const QString &weightBy,
                                                             visivo::BackendTaskControl *control)
{
    BackendStackCubeResult result;
    const BackendTaskCreateResult created =
            createStackCubeTask(datasetIds, method, weights, weightBy);
    const visivo::TaskFollowResult followed = visivo::followBackendTask(
            *this, created, QStringLiteral("[stack_cube][task]"), control);
    if (followed.fallBackToSync()) {
        result.error = QStringLiteral(
                "This backend has no cube stack (POST /v1/tasks/stack_cube): update the backend "
                "to combine cubes, or stack to a spectrum.");
        return result;
    }
    if (followed.outcome != visivo::TaskOutcome::Completed) {
        result.error = followed.error;
        result.cancelled = followed.stoppedByUser();
        return result;
    }
    const QJsonObject o = followed.status.resultObject;
    result.valid = o.value(QStringLiteral("valid")).toBool(false);
    result.error = o.value(QStringLiteral("error")).toString();
    result.newDatasetId = o.value(QStringLiteral("new_dataset_id")).toString();
    visivo::SessionDatasetEvents::notifyIfNew(result.newDatasetId);
    result.outputPath = o.value(QStringLiteral("output_path")).toString();
    result.workspaceFilename = o.value(QStringLiteral("workspace_filename")).toString();
    result.width = o.value(QStringLiteral("width")).toInt();
    result.height = o.value(QStringLiteral("height")).toInt();
    result.depth = o.value(QStringLiteral("depth")).toInt();
    result.rangeMin = o.value(QStringLiteral("range_min")).toDouble();
    result.rangeMax = o.value(QStringLiteral("range_max")).toDouble();
    result.method = o.value(QStringLiteral("method")).toString(method);
    result.nCubes = o.value(QStringLiteral("n_cubes")).toInt(datasetIds.size());
    for (const QJsonValue &v : o.value(QStringLiteral("weights")).toArray())
        result.weights.append(v.toDouble());
    result.note = o.value(QStringLiteral("note")).toString();
    return result;
}

BackendSpectrumResult BackendClient::spectralProbe(const QString &datasetId,
                                                     double x, double y) const
{
    QJsonObject body{
        { QStringLiteral("dataset_id"), datasetId },
        { QStringLiteral("x"), x },
        { QStringLiteral("y"), y },
    };
    QString error;
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/spectral/probe")),
                        QJsonDocument(body), error);
    return parseSpectrum(raw, error, displayValueScale(datasetId));
}

BackendSpectrumResult BackendClient::spectralAperture(const QString &datasetId,
                                                        double x, double y,
                                                        double radiusPixels) const
{
    QJsonObject body{
        { QStringLiteral("dataset_id"), datasetId },
        { QStringLiteral("x"), x },
        { QStringLiteral("y"), y },
        { QStringLiteral("radius"), radiusPixels },
    };
    QString error;
    const QByteArray raw =
            performPost(QUrl(m_baseUrl + QStringLiteral("/v1/spectral/aperture")),
                        QJsonDocument(body), error);
    return parseSpectrum(raw, error, displayValueScale(datasetId));
}

BackendSpectralAxisResult BackendClient::spectralAxisTable(const QString &datasetId,
                                                          const QString &quantity,
                                                          const QString &frame,
                                                          double restFreqHz,
                                                          const QString &unit) const
{
    QJsonObject body{ { QStringLiteral("dataset_id"), datasetId },
                      { QStringLiteral("quantity"), quantity },
                      { QStringLiteral("frame"), frame },
                      { QStringLiteral("unit"), unit.isEmpty() ? QStringLiteral("native") : unit } };
    if (restFreqHz > 0.0)
        body.insert(QStringLiteral("rest_freq_hz"), restFreqHz);
    QString error;
    const QByteArray raw = performPost(
            QUrl(m_baseUrl + QStringLiteral("/v1/spectral/axis")), QJsonDocument(body), error);
    BackendSpectralAxisResult r;
    const QJsonObject o = QJsonDocument::fromJson(raw).object();
    if (!error.isEmpty()) {
        // A 422 carries the reason ("the header lacks the observation date…").
        const QString detail = o.value(QStringLiteral("detail")).toString();
        r.error = detail.isEmpty() ? error : detail;
        return r;
    }
    r.valid = o.value(QStringLiteral("valid")).toBool();
    r.error = o.value(QStringLiteral("error")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("values")).toArray())
        r.values.append(v.toDouble(std::numeric_limits<double>::quiet_NaN()));
    r.unit = o.value(QStringLiteral("unit")).toString();
    r.ctype = o.value(QStringLiteral("ctype")).toString();
    r.frame = o.value(QStringLiteral("frame")).toString();
    r.nativeFrame = o.value(QStringLiteral("native_frame")).toString();
    r.restFreqHz = o.value(QStringLiteral("rest_freq_hz")).toDouble(0.0);
    r.headerRestFreqHz = o.value(QStringLiteral("header_rest_freq_hz")).toDouble(0.0);
    r.note = o.value(QStringLiteral("note")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("unit_options")).toArray())
        r.unitOptions.append(v.toString());
    return r;
}

BackendSpectrumResult BackendClient::spectralRegion(const QString &datasetId,
                                                    const QJsonObject &region) const
{
    const QJsonObject body{ { QStringLiteral("dataset_id"), datasetId },
                            { QStringLiteral("region"), region } };
    QString error;
    const QByteArray raw = performPost(
            QUrl(m_baseUrl + QStringLiteral("/v1/spectral/region")), QJsonDocument(body), error);
    return parseSpectrum(raw, error, displayValueScale(datasetId));
}

QJsonObject BackendClient::fitSpectralComponents(const QJsonObject &body) const
{
    QString error;
    const QByteArray payload = performPost(
            QUrl(m_baseUrl + QStringLiteral("/v1/spectral/linefit")), QJsonDocument(body), error);
    if (!error.isEmpty())
        return { { QStringLiteral("valid"), false }, { QStringLiteral("error"), error } };
    return QJsonDocument::fromJson(payload).object();
}

BackendLineFitResult BackendClient::fitSpectralLine(const QVector<double> &values,
                                                    const QVector<double> &axis,
                                                    bool withBaseline, double xMin,
                                                    double xMax) const
{
    visivo::linefit::FitWindow window;
    window.active = std::isfinite(xMin) && std::isfinite(xMax);
    window.xMin = xMin;
    window.xMax = xMax;
    QString error;
    const QByteArray payload = performPost(
            QUrl(m_baseUrl + QStringLiteral("/v1/spectral/linefit")),
            QJsonDocument(visivo::linefit::requestBody(values, axis, withBaseline, window)),
            error);
    if (!error.isEmpty()) {
        BackendLineFitResult result;
        result.error = error;
        return result;
    }
    return visivo::linefit::parseResponse(QJsonDocument::fromJson(payload).object());
}
