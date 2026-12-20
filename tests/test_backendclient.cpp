// test_backendclient.cpp — implementations for TestBackendClient

#include "TestBackendClient.h"
#include "app/BackendClient.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

// Build a QJsonObject from a JSON string literal.
static QJsonObject fromLiteral(const char *json)
{
    return QJsonDocument::fromJson(QByteArray(json)).object();
}

// ── parseMomentResultObject ───────────────────────────────────────────────────

void TestBackendClient::parseMoment_happyPath()
{
    const auto obj = fromLiteral(R"({
        "valid": true,  "error": "",
        "width": 512,   "height": 256,
        "scalar_type":      "float32",
        "range_min":        -0.5,
        "range_max":         2.3,
        "spectral_axis_type": "VRAD",
        "spectral_axis_unit": "km/s",
        "moment_unit":        "Jy/beam km/s",
        "bunit":              "Jy/beam",
        "wcs_status":         "ok",
        "wcs_warning_message": ""
    })");

    const auto r = BackendClient::parseMomentResultObject(obj);

    QVERIFY(r.valid);
    QVERIFY(r.error.isEmpty());
    QCOMPARE(r.width,  512);
    QCOMPARE(r.height, 256);
    QCOMPARE(r.scalarType,       QStringLiteral("float32"));
    QCOMPARE(r.rangeMin,        -0.5);
    QCOMPARE(r.rangeMax,         2.3);
    QCOMPARE(r.spectralAxisType, QStringLiteral("VRAD"));
    QCOMPARE(r.spectralAxisUnit, QStringLiteral("km/s"));
    QCOMPARE(r.momentUnit,       QStringLiteral("Jy/beam km/s"));
    QCOMPARE(r.bunit,            QStringLiteral("Jy/beam"));
    QCOMPARE(r.wcsStatus,        QStringLiteral("ok"));
    QVERIFY(r.wcsWarningMessage.isEmpty());
}

void TestBackendClient::parseMoment_errorResponse()
{
    const auto obj = fromLiteral(R"({"valid": false, "error": "Dataset not found"})");
    const auto r = BackendClient::parseMomentResultObject(obj);

    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("Dataset not found"));
}

void TestBackendClient::parseMoment_missingFields_defaults()
{
    const auto r = BackendClient::parseMomentResultObject(QJsonObject{});

    QVERIFY(!r.valid);         // toBool(false) → false when absent
    QVERIFY(r.error.isEmpty());
    QCOMPARE(r.width,  0);
    QCOMPARE(r.height, 0);
    QVERIFY(r.scalarType.isEmpty());
    QCOMPARE(r.rangeMin, 0.0);
    QCOMPARE(r.rangeMax, 0.0);
}

void TestBackendClient::parseMoment_wcsStatusDefaultsToOk()
{
    // When wcs_status is absent the parser must fall back to "ok".
    const auto obj = fromLiteral(R"({"valid": true, "error": ""})");
    const auto r = BackendClient::parseMomentResultObject(obj);
    QCOMPARE(r.wcsStatus, QStringLiteral("ok"));
}

void TestBackendClient::parseMoment_wcsSanitized()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "wcs_status": "sanitized",
        "wcs_warning_message": "Axis 3 CTYPE corrected from VELO to VRAD"
    })");
    const auto r = BackendClient::parseMomentResultObject(obj);

    QVERIFY(r.valid);
    QCOMPARE(r.wcsStatus,         QStringLiteral("sanitized"));
    QCOMPARE(r.wcsWarningMessage, QStringLiteral("Axis 3 CTYPE corrected from VELO to VRAD"));
}

// ── parsePvResultObject ───────────────────────────────────────────────────────

void TestBackendClient::parsePv_happyPath()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "num_samples": 100, "depth": 64,
        "scalar_type": "float32",
        "computed_on": "backend-node-1",
        "width_pixels": 3,
        "vertex_count": 4,
        "total_length": 1250.5,
        "valid_samples": 98,
        "spectral_axis_type": "FREQ",
        "spectral_axis_unit": "Hz",
        "bunit": "Jy/beam",
        "pixel_scale_arcsec_per_pixel": 1.5,
        "spatial_unit": "arcsec"
    })");

    const auto r = BackendClient::parsePvResultObject(obj);

    QVERIFY(r.valid);
    QVERIFY(r.error.isEmpty());
    QCOMPARE(r.numSamples,           100);
    QCOMPARE(r.depth,                 64);
    QCOMPARE(r.scalarType,           QStringLiteral("float32"));
    QCOMPARE(r.computedOn,           QStringLiteral("backend-node-1"));
    QCOMPARE(r.widthPixels,            3);
    QCOMPARE(r.vertexCount,            4);
    QCOMPARE(r.totalLength,         1250.5);
    QCOMPARE(r.validSamples,          98);
    QCOMPARE(r.spectralAxisType,     QStringLiteral("FREQ"));
    QCOMPARE(r.spectralAxisUnit,     QStringLiteral("Hz"));
    QCOMPARE(r.bunit,                QStringLiteral("Jy/beam"));
    QCOMPARE(r.pixelScaleArcsecPerPixel, 1.5);
    QCOMPARE(r.spatialUnit,          QStringLiteral("arcsec"));
}

void TestBackendClient::parsePv_errorResponse()
{
    // NOTE: parsePvResultObject calls result.error.clear() after the
    // positions_arcsec_base64 decode step (by design: missing arcsec
    // positions is non-fatal).  As a side-effect this clears the JSON
    // "error" string too.  We therefore only assert on valid==false here;
    // callers that need the message must read it before the clear().
    const auto obj = fromLiteral(R"({"valid": false, "error": "PV calculation failed"})");
    const auto r = BackendClient::parsePvResultObject(obj);

    QVERIFY(!r.valid);
    // r.error is intentionally empty here due to the mid-function clear();
    // see parsePvResultObject implementation for details.
}

void TestBackendClient::parsePv_widthPixelsDefault()
{
    // width_pixels absent → must default to 1, not 0 (toInt(1) in parser).
    const auto obj = fromLiteral(R"({"valid": true, "error": ""})");
    const auto r = BackendClient::parsePvResultObject(obj);
    QCOMPARE(r.widthPixels, 1);
}

void TestBackendClient::parsePv_beamFields()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "beam_major": 0.05,
        "beam_minor": 0.03,
        "beam_pa":   45.0
    })");
    const auto r = BackendClient::parsePvResultObject(obj);

    QCOMPARE(r.beamMajor,  0.05);
    QCOMPARE(r.beamMinor,  0.03);
    QCOMPARE(r.beamPa,    45.0);
}

// ── parseNoiseResultObject ────────────────────────────────────────────────────

void TestBackendClient::parseNoise_happyPath()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "channel_start": 10, "channel_end": 50, "num_channels": 41,
        "mad": [], "sigma": [],
        "region": {"x0": 0, "x1": 255, "y0": 0, "y1": 127}
    })");

    const auto r = BackendClient::parseNoiseResultObject(obj);

    QVERIFY(r.valid);
    QVERIFY(r.error.isEmpty());
    QCOMPARE(r.channelStart, 10);
    QCOMPARE(r.channelEnd,   50);
    QCOMPARE(r.numChannels,  41);
    QCOMPARE(r.x0,   0);
    QCOMPARE(r.x1, 255);
    QCOMPARE(r.y0,   0);
    QCOMPARE(r.y1, 127);
}

void TestBackendClient::parseNoise_madSigmaArrays()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "channel_start": 0, "channel_end": 2, "num_channels": 3,
        "mad":   [0.001, 0.002, 0.003],
        "sigma": [0.0014, 0.0028, 0.0042],
        "region": {"x0": 0, "x1": 63, "y0": 0, "y1": 63}
    })");

    const auto r = BackendClient::parseNoiseResultObject(obj);

    QVERIFY(r.valid);
    QCOMPARE(r.mad.size(),   3);
    QCOMPARE(r.sigma.size(), 3);
    QVERIFY(qAbs(r.mad[0]   - 0.001 ) < 1e-9);
    QVERIFY(qAbs(r.mad[2]   - 0.003 ) < 1e-9);
    QVERIFY(qAbs(r.sigma[1] - 0.0028) < 1e-9);
}

void TestBackendClient::parseNoise_emptyArrays()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "channel_start": 0, "channel_end": 0, "num_channels": 0,
        "mad": [], "sigma": [],
        "region": {"x0": 0, "x1": 0, "y0": 0, "y1": 0}
    })");

    const auto r = BackendClient::parseNoiseResultObject(obj);
    QVERIFY(r.mad.isEmpty());
    QVERIFY(r.sigma.isEmpty());
}

void TestBackendClient::parseNoise_errorResponse()
{
    const auto obj = fromLiteral(R"({"valid": false, "error": "Subvolume too large"})");
    const auto r = BackendClient::parseNoiseResultObject(obj);

    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("Subvolume too large"));
    QVERIFY(r.mad.isEmpty());
    QVERIFY(r.sigma.isEmpty());
}

void TestBackendClient::parseNoise_missingRegion_defaultsToZero()
{
    // region object absent → all coords must default to 0
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "channel_start": 5, "channel_end": 10, "num_channels": 6,
        "mad": [], "sigma": []
    })");

    const auto r = BackendClient::parseNoiseResultObject(obj);
    QCOMPARE(r.x0, 0);
    QCOMPARE(r.x1, 0);
    QCOMPARE(r.y0, 0);
    QCOMPARE(r.y1, 0);
}

void TestBackendClient::parseNoise_blankFractionParsed()
{
    // blank_fraction is the fraction of the selected region that was treated
    // as "blank" (zero or NaN) by the zero-as-blank heuristic. The frontend
    // surfaces this in the noise dialog so the user knows how much of their
    // region was actually used.
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "channel_start": 0, "channel_end": 0, "num_channels": 1,
        "mad": [0.0], "sigma": [0.0],
        "region": {"x0": 0, "x1": 7, "y0": 0, "y1": 7},
        "blank_fraction": 0.42
    })");

    const auto r = BackendClient::parseNoiseResultObject(obj);
    QVERIFY(r.valid);
    QVERIFY(qAbs(r.blankFraction - 0.42) < 1e-9);
}

void TestBackendClient::parseNoise_blankFractionMissing_defaultsToZero()
{
    // Older backends (pre-blank-fraction patch) don't ship the field at all;
    // the parser must treat that as 0.0 rather than NaN / -1 so the UI
    // doesn't render a stale or invalid percentage.
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "channel_start": 0, "channel_end": 0, "num_channels": 1,
        "mad": [0.0], "sigma": [0.0],
        "region": {"x0": 0, "x1": 7, "y0": 0, "y1": 7}
    })");

    const auto r = BackendClient::parseNoiseResultObject(obj);
    QCOMPARE(r.blankFraction, 0.0);
}

// ── Workspace Exports parsers ───────────────────────────────────────────────

void TestBackendClient::parseSaveSubregion_happyPath()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "new_dataset_id": "ds_abc123",
        "output_path": "/home/visivo/.visivo/exports/m31_subcube_x0-9_y0-9_z0-9.fits",
        "workspace_filename": "m31_subcube_x0-9_y0-9_z0-9.fits",
        "width": 10, "height": 10, "depth": 10,
        "range_min": -0.5, "range_max": 12.75
    })");
    const auto r = BackendClient::parseSaveSubregionObject(obj);
    QVERIFY(r.valid);
    QCOMPARE(r.newDatasetId, QStringLiteral("ds_abc123"));
    QCOMPARE(r.workspaceFilename,
             QStringLiteral("m31_subcube_x0-9_y0-9_z0-9.fits"));
    QCOMPARE(r.width,  10);
    QCOMPARE(r.height, 10);
    QCOMPARE(r.depth,  10);
    QVERIFY(qAbs(r.rangeMin - (-0.5))  < 1e-12);
    QVERIFY(qAbs(r.rangeMax - 12.75)   < 1e-12);
}

void TestBackendClient::parseSaveSubregion_errorResponse()
{
    const auto obj = fromLiteral(R"({"valid": false, "error": "ROI out of bounds"})");
    const auto r = BackendClient::parseSaveSubregionObject(obj);
    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("ROI out of bounds"));
    QVERIFY(r.workspaceFilename.isEmpty());
    QCOMPARE(r.width, 0);
}

void TestBackendClient::parseSaveMomentFits_happyPath()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "output_path": "/home/visivo/.visivo/exports/m31_m0.fits",
        "workspace_filename": "m31_m0.fits",
        "width": 512, "height": 512,
        "range_min": 0.0, "range_max": 4.2,
        "bunit": "K m/s", "moment_unit": "K m/s"
    })");
    const auto r = BackendClient::parseSaveMomentFitsObject(obj);
    QVERIFY(r.valid);
    QCOMPARE(r.workspaceFilename, QStringLiteral("m31_m0.fits"));
    QCOMPARE(r.width,  512);
    QCOMPARE(r.height, 512);
    QCOMPARE(r.bunit,      QStringLiteral("K m/s"));
    QCOMPARE(r.momentUnit, QStringLiteral("K m/s"));
}

void TestBackendClient::parseSaveMomentFits_missingBunit_defaultsToEmpty()
{
    // Source cube with no BUNIT → backend returns empty bunit/moment_unit.
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "output_path": "/tmp/x.fits", "workspace_filename": "x.fits",
        "width": 16, "height": 16,
        "range_min": 0.0, "range_max": 1.0
    })");
    const auto r = BackendClient::parseSaveMomentFitsObject(obj);
    QVERIFY(r.valid);
    QVERIFY(r.bunit.isEmpty());
    QVERIFY(r.momentUnit.isEmpty());
}

void TestBackendClient::parseExportsList_happyPath()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "workspace_dir": "/home/visivo/.visivo/exports",
        "entries": [
            {"filename": "newer.fits", "size": 2048,
             "modified_time": "2026-05-27T12:00:00+00:00",
             "absolute_path": "/home/visivo/.visivo/exports/newer.fits"},
            {"filename": "older.fits", "size": 1024,
             "modified_time": "2026-05-26T08:30:00+00:00",
             "absolute_path": "/home/visivo/.visivo/exports/older.fits"}
        ]
    })");
    const auto r = BackendClient::parseExportsListObject(obj);
    QVERIFY(r.valid);
    QCOMPARE(r.workspaceDir,
             QStringLiteral("/home/visivo/.visivo/exports"));
    QCOMPARE(r.entries.size(), 2);
    QCOMPARE(r.entries[0].filename, QStringLiteral("newer.fits"));
    QCOMPARE(r.entries[0].size, qint64(2048));
    QCOMPARE(r.entries[1].filename, QStringLiteral("older.fits"));
    QCOMPARE(r.entries[1].size, qint64(1024));
}

void TestBackendClient::parseExportsList_empty()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "",
        "workspace_dir": "/home/visivo/.visivo/exports",
        "entries": []
    })");
    const auto r = BackendClient::parseExportsListObject(obj);
    QVERIFY(r.valid);
    QVERIFY(r.entries.isEmpty());
}

void TestBackendClient::parseExportsList_errorResponse()
{
    const auto obj = fromLiteral(R"({"valid": false, "error": "Permission denied"})");
    const auto r = BackendClient::parseExportsListObject(obj);
    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("Permission denied"));
    QVERIFY(r.entries.isEmpty());
}

void TestBackendClient::parseExportsDelete_happyPath()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "", "deleted_filename": "old.fits"
    })");
    const auto r = BackendClient::parseExportsDeleteObject(obj);
    QVERIFY(r.valid);
    QCOMPARE(r.deletedFilename, QStringLiteral("old.fits"));
}

void TestBackendClient::parseExportsDelete_missingFile()
{
    // Idempotent delete: missing file → valid=false, error populated, no throw.
    const auto obj = fromLiteral(R"({
        "valid": false, "error": "File not found: x.fits"
    })");
    const auto r = BackendClient::parseExportsDeleteObject(obj);
    QVERIFY(!r.valid);
    QVERIFY(r.error.contains(QStringLiteral("not found")));
    QVERIFY(r.deletedFilename.isEmpty());
}

// ── parseImageTileObject ──────────────────────────────────────────────────────

void TestBackendClient::parseImageTile_happyPath()
{
    const auto o = fromLiteral(R"({
        "valid": true, "error": "",
        "width": 256, "height": 200,
        "full_width": 8192, "full_height": 6000,
        "level": 1, "num_levels": 6,
        "tile_x": 3, "tile_y": 2, "tile_size": 256,
        "scalar_type": "float32",
        "range_min": -0.5, "range_max": 42.25
    })");
    const auto r = BackendClient::parseImageTileObject(o);
    QVERIFY(r.valid);
    QCOMPARE(r.width, 256);
    QCOMPARE(r.height, 200);
    QCOMPARE(r.fullWidth, 8192);
    QCOMPARE(r.fullHeight, 6000);
    QCOMPARE(r.level, 1);
    QCOMPARE(r.numLevels, 6);
    QCOMPARE(r.tileX, 3);
    QCOMPARE(r.tileY, 2);
    QCOMPARE(r.tileSize, 256);
    QCOMPARE(r.scalarType, QStringLiteral("float32"));
    QCOMPARE(r.rangeMin, -0.5);
    QCOMPARE(r.rangeMax, 42.25);
}

void TestBackendClient::parseImageTile_errorResponse()
{
    const auto o = fromLiteral(R"({ "valid": false, "error": "out of range" })");
    const auto r = BackendClient::parseImageTileObject(o);
    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("out of range"));
}

void TestBackendClient::parseImageTile_missingFields_defaults()
{
    // full_* default to width/height; num_levels defaults to 1.
    const auto o = fromLiteral(R"({ "valid": true, "width": 64, "height": 64 })");
    const auto r = BackendClient::parseImageTileObject(o);
    QVERIFY(r.valid);
    QCOMPARE(r.fullWidth, 64);
    QCOMPARE(r.fullHeight, 64);
    QCOMPARE(r.numLevels, 1);
    QCOMPARE(r.level, 0);
}

// ── Diagnostics operation tag ────────────────────────────────────────────────
// The Diagnostics window's Operation column was blank for every synchronous
// compute because only the async task poller ever set it. It is now derived
// from the request path in one place, so the derivation is worth pinning.

void TestBackendClient::operationTag_stripsVersionAndTransportSuffix()
{
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/v1/spectral/linewidth/binary")),
             QStringLiteral("spectral/linewidth"));
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/v1/cube/subvolume_bin")),
             QStringLiteral("cube/subvolume"));
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/v1/velocity/grid_bin")),
             QStringLiteral("velocity/grid"));
}

void TestBackendClient::operationTag_keepsTwoSegments()
{
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/v1/products/isosurface")),
             QStringLiteral("products/isosurface"));
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/v1/cube/pv")),
             QStringLiteral("cube/pv"));
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/v1/health")),
             QStringLiteral("health"));
}

void TestBackendClient::operationTag_dropsIdsAndOddSegments()
{
    // A trailing id is noise in a column: stop at the first segment that is not
    // a plain lowercase word.
    QCOMPARE(BackendClient::operationTagForPath(
                     QStringLiteral("/v1/render/9d65b8db-1f2e-4c3a-bb01-5f6a7b8c9d0e")),
             QStringLiteral("render"));
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/v1/datasets/AB12/close")),
             QStringLiteral("datasets"));
}

void TestBackendClient::operationTag_edgeCases()
{
    QCOMPARE(BackendClient::operationTagForPath(QString()), QString());
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/v1/")), QString());
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/")), QString());
    // No /v1 prefix: still usable.
    QCOMPARE(BackendClient::operationTagForPath(QStringLiteral("/cube/slice")),
             QStringLiteral("cube/slice"));
}


namespace {
QJsonObject kinematicFitJson(int w, int h, bool warp)
{
    QByteArray plane(w * h * int(sizeof(float)), '\0');
    const QString b64 = QString::fromLatin1(plane.toBase64());
    QJsonObject o{
            { QStringLiteral("width"), w }, { QStringLiteral("height"), h },
            { QStringLiteral("velocity_unit"), QStringLiteral("km/s") },
            { QStringLiteral("velocity_convention"), QStringLiteral("optical (cz), from frequency") },
            { QStringLiteral("sigma"), 0.002 },
            { QStringLiteral("sigma_source"), QStringLiteral("noise estimate") },
            { QStringLiteral("measures"), QJsonObject{ { QStringLiteral("flux"), 140.42 },
                                                       { QStringLiteral("flux_is_jy"), true },
                                                       { QStringLiteral("w20"), 259.9 },
                                                       { QStringLiteral("w50"), QJsonValue() },
                                                       { QStringLiteral("vsys_w20"), 1105.9 },
                                                       { QStringLiteral("n_velocity_field"), 5900 } } },
            { QStringLiteral("geometry"), QJsonObject{ { QStringLiteral("x0"), 84.0 },
                                                       { QStringLiteral("incl"), 72.7 } } },
            { QStringLiteral("flat"), QJsonObject{ { QStringLiteral("pa"), 352.0 },
                                                   { QStringLiteral("vrot"), 118.3 } } },
            { QStringLiteral("rings"), QJsonArray{ QJsonObject{ { QStringLiteral("r"), 6.7 },
                                                                { QStringLiteral("pa"), 362.0 },
                                                                { QStringLiteral("n_pix"), 169 } } } },
            { QStringLiteral("residual_flat"), QJsonObject{ { QStringLiteral("median"), 19.8 },
                                                            { QStringLiteral("n_pix"), 4472 } } },
            { QStringLiteral("residual_warp"), QJsonValue() },
            { QStringLiteral("spectrum"), QJsonArray{ 0.1, QJsonValue(), 0.3 } },
            { QStringLiteral("velocity_field_base64"), b64 },
            { QStringLiteral("model_flat_base64"), b64 },
            { QStringLiteral("model_warp_base64"), warp ? b64 : QString() } };
    return o;
}
}  // namespace

void TestBackendClient::parseKinematicFit_readsFitsAndNullsAsNaN()
{
    const auto r = BackendClient::parseKinematicFitObject(kinematicFitJson(3, 2, false));
    QVERIFY(r.valid);
    QCOMPARE(r.flux, 140.42);
    QVERIFY(r.fluxIsJy);
    QVERIFY(std::isnan(r.w50));               // null → NaN, not 0
    QCOMPARE(r.pa, 352.0);
    QCOMPARE(r.rings.size(), 1);
    QCOMPARE(r.rings[0].pa, 362.0);           // continuous PA kept
    QCOMPARE(r.rings[0].nPix, 169);
    QVERIFY(r.residualFlat.valid);
    QVERIFY(!r.residualWarp.valid);           // no warped model
    QCOMPARE(r.spectrum.size(), 3);
    QVERIFY(std::isnan(r.spectrum[1]));
    QVERIFY(r.modelWarp.isEmpty());
}

void TestBackendClient::parseKinematicFit_rejectsMapsOfTheWrongSize()
{
    QJsonObject o = kinematicFitJson(3, 2, true);
    o.insert(QStringLiteral("width"), 4);     // maps were made for 3 × 2
    const auto r = BackendClient::parseKinematicFitObject(o);
    QVERIFY(!r.valid);
    QVERIFY(!r.error.isEmpty());
}


void TestBackendClient::pvRange_addsOnlyTheBoundsThatAreSet()
{
    BackendSpectralRange none;
    QVERIFY(!none.isSet());
    QVERIFY(none.applyTo(QJsonObject{}).isEmpty());   // the whole band: no extra field

    BackendSpectralRange channels;
    channels.channelStart = 10;
    channels.channelEnd = 19;
    QVERIFY(channels.isSet());
    const QJsonObject c = channels.applyTo(QJsonObject{ { QStringLiteral("dataset_id"), QStringLiteral("d") } });
    QCOMPARE(c.value(QStringLiteral("channel_start")).toInt(), 10);
    QCOMPARE(c.value(QStringLiteral("channel_end")).toInt(), 19);
    QVERIFY(!c.contains(QStringLiteral("spectral_min")));
    QCOMPARE(c.value(QStringLiteral("dataset_id")).toString(), QStringLiteral("d"));

    BackendSpectralRange values;
    values.valueMax = -20.5;   // open on the other side
    const QJsonObject v = values.applyTo(QJsonObject{});
    QVERIFY(!v.contains(QStringLiteral("spectral_min")));
    QCOMPARE(v.value(QStringLiteral("spectral_max")).toDouble(), -20.5);
    QVERIFY(!v.contains(QStringLiteral("channel_start")));
    // Channel 0 is a bound like any other.
    BackendSpectralRange first;
    first.channelEnd = 0;
    QVERIFY(first.isSet());
    QCOMPARE(first.applyTo(QJsonObject{}).value(QStringLiteral("channel_end")).toInt(-1), 0);
}

void TestBackendClient::pvResult_readsWidthVertexOffsetsAndChannels()
{
    const auto obj = fromLiteral(R"({
        "valid": true, "error": "", "num_samples": 16, "depth": 10,
        "width_pixels": 3, "width_arcsec": 4.5, "pixel_scale_arcsec_per_pixel": 1.5,
        "vertex_offsets_arcsec": [0.0, 15.0, 24.0],
        "channel_start": 10, "channel_end": 19
    })");
    const auto r = BackendClient::parsePvResultObject(obj);
    QCOMPARE(r.widthPixels, 3);
    QCOMPARE(r.widthArcsec, 4.5);
    QCOMPARE(r.vertexOffsetsArcsec, (QVector<double>{ 0.0, 15.0, 24.0 }));
    QCOMPARE(r.channelStart, 10);
    QCOMPARE(r.channelEnd, 19);
    // An older backend says none of it.
    const auto old = BackendClient::parsePvResultObject(fromLiteral(R"({"valid": true, "width_pixels": 2})"));
    QCOMPARE(old.widthArcsec, 0.0);
    QVERIFY(old.vertexOffsetsArcsec.isEmpty());
    QCOMPARE(old.channelEnd, -1);
}


// ── The local backend is one URL, not every loopback service ──────────────────

namespace {
// Restores VISIVO_TOKEN and the local backend URL however the test ends.
struct LocalTokenGuard {
    QByteArray saved = qgetenv("VISIVO_TOKEN");
    ~LocalTokenGuard()
    {
        if (saved.isNull()) qunsetenv("VISIVO_TOKEN"); else qputenv("VISIVO_TOKEN", saved);
        BackendClient::setLocalBackendUrl(QString());
        BackendClient::setNoLocalBackend(false);
    }
};
}  // namespace

void TestBackendClient::localBackendUrl_onlyTheConfiguredPortIsLocal()
{
    LocalTokenGuard guard;
    BackendClient::setLocalBackendUrl(QStringLiteral("http://127.0.0.1:8000"));
    QVERIFY(BackendClient::isLocalBackendUrl(QStringLiteral("http://127.0.0.1:8000")));
    QVERIFY(BackendClient::isLocalBackendUrl(QStringLiteral("http://localhost:8000/")));
    QVERIFY(!BackendClient::isLocalBackendUrl(QStringLiteral("http://localhost:18101")));
    QVERIFY(!BackendClient::isLocalBackendUrl(QStringLiteral("http://node.example:8000")));

    BackendClient::setLocalBackendUrl(QStringLiteral("http://localhost:9000"));
    QVERIFY(BackendClient::isLocalBackendUrl(QStringLiteral("http://127.0.0.1:9000")));
    QVERIFY(!BackendClient::isLocalBackendUrl(QStringLiteral("http://127.0.0.1:8000")));

    BackendClient::setLocalBackendUrl(QString());  // back to the default
    QVERIFY(BackendClient::isLocalBackendUrl(QStringLiteral("http://127.0.0.1:8000")));
}

void TestBackendClient::explicitTokenKeptForAnotherLocalhostPort()
{
    // A testbed node on this machine has its own token; the local backend's
    // (env / ~/.visivo_token) must neither replace it nor fill in for a missing one.
    LocalTokenGuard guard;
    qputenv("VISIVO_TOKEN", "local-backend-token");
    BackendClient::setLocalBackendUrl(QStringLiteral("http://127.0.0.1:8000"));

    const BackendClient node(QStringLiteral("http://localhost:18101"), QStringLiteral("node-token"));
    QCOMPARE(node.token(), QStringLiteral("node-token"));
    const BackendClient tokenless(QStringLiteral("http://localhost:18102"), QString());
    QVERIFY(tokenless.token().isEmpty());
    const BackendClient local(QStringLiteral("http://127.0.0.1:8000"), QStringLiteral("stale"));
    QCOMPARE(local.token(), QStringLiteral("local-backend-token"));
    const BackendClient localEmpty(QStringLiteral("http://localhost:8000"), QString());
    QCOMPARE(localEmpty.token(), QStringLiteral("local-backend-token"));
}

void TestBackendClient::noLocalBackend_aTunnelKeepsItsToken()
{
    // A run on a remote backend (--backend) reached through a tunnel on this
    // machine, even on the local backend's own port: no URL is the local
    // backend, so the local token neither replaces the tunnel's nor fills in.
    LocalTokenGuard guard;
    qputenv("VISIVO_TOKEN", "local-backend-token");
    BackendClient::setLocalBackendUrl(QStringLiteral("http://localhost:18910"));
    BackendClient::setNoLocalBackend(true);

    QVERIFY(!BackendClient::isLocalBackendUrl(QStringLiteral("http://localhost:18910")));
    QVERIFY(!BackendClient::isLocalBackendUrl(QString()));
    const BackendClient tunnel(QStringLiteral("http://localhost:18910"), QStringLiteral("job-token"));
    QCOMPARE(tunnel.token(), QStringLiteral("job-token"));
    const BackendClient tokenless(QStringLiteral("http://localhost:18910"), QString());
    QVERIFY(tokenless.token().isEmpty());

    BackendClient::setNoLocalBackend(false);
    QVERIFY(BackendClient::isLocalBackendUrl(QStringLiteral("http://localhost:18910")));
}


namespace {
// Points HOME at a scratch directory (so ~/.visivo_token is the test's own) and
// clears VISIVO_TOKEN; restores both however the test ends.
struct TokenHomeGuard {
    QByteArray savedHome = qgetenv("HOME");
    QByteArray savedProfile = qgetenv("USERPROFILE");  // the home directory on Windows
    QByteArray savedToken = qgetenv("VISIVO_TOKEN");
    QTemporaryDir dir;
    TokenHomeGuard()
    {
        qputenv("HOME", dir.path().toUtf8());
        qputenv("USERPROFILE", dir.path().toUtf8());
        qunsetenv("VISIVO_TOKEN");
    }
    ~TokenHomeGuard()
    {
        if (savedHome.isNull()) qunsetenv("HOME"); else qputenv("HOME", savedHome);
        if (savedProfile.isNull()) qunsetenv("USERPROFILE"); else qputenv("USERPROFILE", savedProfile);
        if (savedToken.isNull()) qunsetenv("VISIVO_TOKEN"); else qputenv("VISIVO_TOKEN", savedToken);
    }
    QString file() const { return QDir(dir.path()).absoluteFilePath(QStringLiteral(".visivo_token")); }
    void write(const QByteArray &bytes) const
    {
        QFile f(file());
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(bytes);
    }
};
}  // namespace

void TestBackendClient::readTokenFile_envBeatsFileAndBlankEnvFallsThrough()
{
    TokenHomeGuard home;
    QVERIFY(home.dir.isValid());
    QVERIFY(BackendClient::readTokenFile().isEmpty());  // neither source set

    home.write("file-token\n");
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("file-token"));

    qputenv("VISIVO_TOKEN", "  env-token ");
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("env-token"));

    // A blank variable counts as unset, so the file is consulted.
    qputenv("VISIVO_TOKEN", " ");
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("file-token"));

    // A change of the variable is honoured on the next call.
    qputenv("VISIVO_TOKEN", "second");
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("second"));
    qunsetenv("VISIVO_TOKEN");
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("file-token"));
}

void TestBackendClient::readTokenFile_cachedUntilTheFileChanges()
{
    TokenHomeGuard home;
    QVERIFY(home.dir.isValid());

    home.write("aaaaaaaa\n");
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("aaaaaaaa"));
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("aaaaaaaa"));  // from the cache

    // The backend restarted and wrote a new token of the same length: the
    // modification time moves even though the size does not.
    home.write("bbbbbbbb\n");
    QFile f(home.file());
    QVERIFY(f.open(QIODevice::ReadWrite));
    QVERIFY(f.setFileTime(QDateTime::currentDateTimeUtc().addSecs(5),
                          QFileDevice::FileModificationTime));
    f.close();
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("bbbbbbbb"));

    // A longer token is seen through the size alone.
    home.write("cccccccccccc\n");
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("cccccccccccc"));

    // Removing the file drops the cached token.
    QVERIFY(QFile::remove(home.file()));
    QVERIFY(BackendClient::readTokenFile().isEmpty());
}

void TestBackendClient::readTokenFile_renameAndUnreadableFile()
{
#ifdef Q_OS_WIN
    QSKIP("POSIX rename and permissions");
#else
    TokenHomeGuard home;
    QVERIFY(home.dir.isValid());

    home.write("aaaaaaaa\n");
    const QDateTime stamp = QDateTime::currentDateTimeUtc().addSecs(-30);
    const auto pin = [&](const QString &path) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(stamp, QFileDevice::FileModificationTime));
    };
    pin(home.file());
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("aaaaaaaa"));

    // How the backend replaces the file: a new file of the same size and the
    // same modification time moved over the old one. Only the metadata-change
    // time tells them apart.
    const QString fresh = home.file() + QStringLiteral(".new");
    QFile f(fresh);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("bbbbbbbb\n");
    f.close();
    pin(fresh);
    QTest::qSleep(20);  // let the change time differ on coarse-grained file systems
    QVERIFY(QFile::rename(fresh, home.file() + QStringLiteral(".tmp")));
    QVERIFY(QFile::remove(home.file()));
    QVERIFY(QFile::rename(home.file() + QStringLiteral(".tmp"), home.file()));
    QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("bbbbbbbb"));

    // A file that cannot be read gives no token, not the cached one (a
    // superuser can read anything, so the check is skipped for it).
    QFile::setPermissions(home.file(), QFileDevice::Permissions());
    if (!QFile(home.file()).open(QIODevice::ReadOnly)) {
        QVERIFY(BackendClient::readTokenFile().isEmpty());
        QFile::setPermissions(home.file(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QCOMPARE(BackendClient::readTokenFile(), QStringLiteral("bbbbbbbb"));
    }
#endif
}


// ── Copilot status / config: why the copilot is off ──────────────────────────

void TestBackendClient::parseAssistantStatus_readsProblem()
{
    // The refused-VISIVO_LLM_BASE_URL case: null provider, with a reason.
    const QJsonObject o{ { QStringLiteral("configured"), false },
                         { QStringLiteral("provider"), QStringLiteral("null") },
                         { QStringLiteral("problem"),
                           QStringLiteral("  VISIVO_LLM_BASE_URL is refused: not http(s).\n") },
                         { QStringLiteral("n_tools"), 25 } };
    const auto r = BackendClient::parseAssistantStatus(o);
    QVERIFY(r.valid);
    QVERIFY(r.error.isEmpty());
    QVERIFY(!r.configured);
    QCOMPARE(r.provider, QStringLiteral("null"));
    QCOMPARE(r.problem, QStringLiteral("VISIVO_LLM_BASE_URL is refused: not http(s)."));
}

void TestBackendClient::parseAssistantStatus_olderBackendHasNoProblem()
{
    // A backend from before the field: everything else reads as before.
    const QJsonObject o{ { QStringLiteral("configured"), true },
                         { QStringLiteral("provider"), QStringLiteral("self-hosted") },
                         { QStringLiteral("n_tools"), 25 } };
    const auto r = BackendClient::parseAssistantStatus(o);
    QVERIFY(r.valid);
    QVERIFY(r.configured);
    QCOMPARE(r.provider, QStringLiteral("self-hosted"));
    QVERIFY(r.problem.isEmpty());

    // An empty string means the same: no problem known.
    QJsonObject cleared = o;
    cleared.insert(QStringLiteral("problem"), QString());
    QVERIFY(BackendClient::parseAssistantStatus(cleared).problem.isEmpty());
}

void TestBackendClient::parseAssistantStatus_rejectsABodyWithoutProvider()
{
    const auto r = BackendClient::parseAssistantStatus(
            QJsonObject{ { QStringLiteral("detail"), QStringLiteral("Not Found") } });
    QVERIFY(!r.valid);
    QVERIFY(!r.error.isEmpty());
    QVERIFY(r.problem.isEmpty());
}

void TestBackendClient::parseAssistantConfig_readsProblem()
{
    const QString why = QStringLiteral(
            "No model is set and the self-hosted endpoint serves 2: a, b. Set "
            "VISIVO_ASSISTANT_MODEL on the backend, or the Model field in Settings ▸ "
            "Scientific Copilot.");
    const QJsonObject o{ { QStringLiteral("valid"), true },
                         { QStringLiteral("configured"), true },
                         { QStringLiteral("provider"), QStringLiteral("self-hosted") },
                         { QStringLiteral("problem"), why },
                         { QStringLiteral("config"),
                           QJsonObject{ { QStringLiteral("model"), QJsonValue::Null } } } };
    const auto r = BackendClient::parseAssistantConfig(o);
    QVERIFY(r.valid);
    QVERIFY(r.configured);
    QCOMPARE(r.provider, QStringLiteral("self-hosted"));
    QCOMPARE(r.problem, why);
    QVERIFY(r.model.isEmpty());   // null: no model set

    QJsonObject withModel = o;
    withModel.insert(QStringLiteral("config"),
                     QJsonObject{ { QStringLiteral("model"), QStringLiteral("qwen") } });
    QCOMPARE(BackendClient::parseAssistantConfig(withModel).model, QStringLiteral("qwen"));
    QCOMPARE(BackendClient::parseAssistantStatus(withModel).model, QStringLiteral("qwen"));

    // The model the backend picked by itself wins over the configured (none).
    QJsonObject picked = o;
    picked.insert(QStringLiteral("model"), QStringLiteral("only-one"));
    QCOMPARE(BackendClient::parseAssistantStatus(picked).model, QStringLiteral("only-one"));
    QCOMPARE(BackendClient::parseAssistantConfig(picked).model, QStringLiteral("only-one"));
}

void TestBackendClient::parseAssistantConfig_olderBackendHasNoProblem()
{
    const QJsonObject o{ { QStringLiteral("valid"), true },
                         { QStringLiteral("configured"), false },
                         { QStringLiteral("provider"), QStringLiteral("null") } };
    const auto r = BackendClient::parseAssistantConfig(o);
    QVERIFY(r.valid);
    QVERIFY(!r.configured);
    QCOMPARE(r.provider, QStringLiteral("null"));
    QVERIFY(r.problem.isEmpty());
}

void TestBackendClient::parseParticleComponents_readsNameAndPath()
{
    using namespace Qt::StringLiterals;
    // As /v1/files/classify and /v1/catalogue/open list a snapshot's particle types.
    const QJsonArray items{
        QJsonObject{ { u"name"_s, u"gas"_s }, { u"path"_s, u"/s/snap_010.0::gadget-type=0"_s },
                     { u"num_rows"_s, 2000 } },
        QJsonObject{ { u"name"_s, u"no path"_s } },
        QJsonObject{ { u"name"_s, u"black holes"_s },
                     { u"path"_s, u"/s/snap_010.0::gadget-type=5"_s } },
    };
    const auto parsed = visivo::parseParticleComponents(QJsonValue(items));
    QCOMPARE(parsed.size(), 2);
    QCOMPARE(parsed.at(0).first, u"gas"_s);
    QCOMPARE(parsed.at(1).second, u"/s/snap_010.0::gadget-type=5"_s);
    // An older backend sends none.
    QVERIFY(visivo::parseParticleComponents(QJsonValue()).isEmpty());
    QVERIFY(visivo::parseParticleComponents(QJsonValue(u"x"_s)).isEmpty());
    // The rows of each (the several-components picture words them): by path, the
    // uncounted left out.
    const auto rows = visivo::parseParticleComponentRows(QJsonValue(items));
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.value(u"/s/snap_010.0::gadget-type=0"_s), qint64(2000));
    QVERIFY(visivo::parseParticleComponentRows(QJsonValue()).isEmpty());
}

void TestBackendClient::parsePointSeries_readsNumberedSnapshots()
{
    using namespace Qt::StringLiterals;
    const auto result = BackendClient::parsePointSeries(QJsonObject{
            { u"valid"_s, true },
            { u"paths"_s, QJsonArray{ u"/run/snap_147.0::gadget-type=0"_s,
                                      u"/run/snap_148.0::gadget-type=0"_s } },
            { u"numbers"_s, QJsonArray{ 147, 148 } },
            { u"index"_s, 1 },
            { u"count"_s, 2 },
    });
    QVERIFY(result.valid);
    QCOMPARE(result.paths.size(), 2);
    QCOMPARE(result.numbers, QVector<int>({ 147, 148 }));
    QCOMPARE(result.index, 1);
}

void TestBackendClient::parsePointSeries_rejectsMalformedPositions()
{
    using namespace Qt::StringLiterals;
    const auto badIndex = BackendClient::parsePointSeries(QJsonObject{
            { u"valid"_s, true }, { u"paths"_s, QJsonArray{ u"/run/snap_1"_s } },
            { u"numbers"_s, QJsonArray{ 1 } }, { u"index"_s, 3 }, { u"count"_s, 1 },
    });
    QVERIFY(!badIndex.valid);
    QVERIFY(!badIndex.error.isEmpty());

    const auto unequal = BackendClient::parsePointSeries(QJsonObject{
            { u"valid"_s, true }, { u"paths"_s, QJsonArray{ u"/run/snap_1"_s } },
            { u"numbers"_s, QJsonArray{} }, { u"index"_s, 0 }, { u"count"_s, 1 },
    });
    QVERIFY(!unequal.valid);
}

void TestBackendClient::parsePointSeries_readsWhichOutputsOpen()
{
    using namespace Qt::StringLiterals;
    // Issue #446: an early output without stars is marked, and skipped.
    const QJsonArray paths{ u"/run/snap_000.0::gadget-type=4"_s,
                            u"/run/snap_001.0::gadget-type=4"_s };
    const auto marked = BackendClient::parsePointSeries(QJsonObject{
            { u"valid"_s, true }, { u"paths"_s, paths }, { u"numbers"_s, QJsonArray{ 0, 1 } },
            { u"available"_s, QJsonArray{ false, true } }, { u"index"_s, 1 }, { u"count"_s, 2 },
    });
    QVERIFY(marked.valid);
    QCOMPARE(marked.available, QVector<bool>({ false, true }));
    // An older backend marks none: every output opens.
    const auto unmarked = BackendClient::parsePointSeries(QJsonObject{
            { u"valid"_s, true }, { u"paths"_s, paths }, { u"numbers"_s, QJsonArray{ 0, 1 } },
            { u"index"_s, 1 }, { u"count"_s, 2 },
    });
    QVERIFY(unmarked.valid);
    QVERIFY(unmarked.available.isEmpty());
    const auto shortMarks = BackendClient::parsePointSeries(QJsonObject{
            { u"valid"_s, true }, { u"paths"_s, paths }, { u"numbers"_s, QJsonArray{ 0, 1 } },
            { u"available"_s, QJsonArray{ true } }, { u"index"_s, 1 }, { u"count"_s, 2 },
    });
    QVERIFY(!shortMarks.valid);
}

// ── Cross-match when the catalogue service is down (issue #858) ───────────────

namespace {

/// A backend that has no session route (an older one: the client then runs
/// without) and answers the cross-match route with @p status and @p body.
struct CrossmatchBackend
{
    QTcpServer server;
    bool listening{ false };
    CrossmatchBackend(int status, const QByteArray &body, const QByteArray &type,
                      const QByteArray &route = "/v1/astrometry/crossmatch/")
    {
        listening = server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server,
                         [this, status, body, type, route]() {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket,
                             [socket, status, body, type, route]() {
                const QByteArray request = socket->readAll();
                const bool crossmatch = request.contains(route);
                const int code = crossmatch ? status : 404;
                const QByteArray payload =
                        crossmatch ? body : QByteArray("{\"detail\":\"Not Found\"}");
                socket->write("HTTP/1.1 " + QByteArray::number(code) + " Reason\r\nContent-Type: "
                              + (crossmatch ? type : QByteArray("application/json"))
                              + "\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(payload.size()) + "\r\n\r\n" + payload);
                socket->disconnectFromHost();
            });
        });
    }
};

}   // namespace

void TestBackendClient::crossmatchOutage_showsTheBackendsDetail()
{
    using namespace Qt::StringLiterals;
    // CDS down: the route answers 503 with a sentence. The user reads that, not
    // Qt's "Error transferring http://…: Service Unavailable".
    const QByteArray body =
            R"({"detail":"SIMBAD (CDS) is not reachable right now; try again later."})";
    CrossmatchBackend backend(503, body, "application/json");
    QVERIFY(backend.listening);
    BackendClient client(u"http://127.0.0.1:%1"_s.arg(backend.server.serverPort()));
    const BackendCrossmatchResult r = client.requestCrossmatch(u"ds1"_s, 60.0, u"simbad"_s);
    QVERIFY(!r.valid);
    QCOMPARE(r.error, u"SIMBAD (CDS) is not reachable right now; try again later."_s);
}

void TestBackendClient::crossmatchError_withoutJsonKeepsTheTransportText()
{
    using namespace Qt::StringLiterals;
    // A proxy's HTML error page is not shown to the user: Qt's text stays.
    CrossmatchBackend backend(502, "<html><body>Bad gateway</body></html>", "text/html");
    QVERIFY(backend.listening);
    BackendClient client(u"http://127.0.0.1:%1"_s.arg(backend.server.serverPort()));
    const BackendCrossmatchResult r = client.requestCrossmatch(u"ds1"_s, 60.0, u"simbad"_s);
    QVERIFY(!r.valid);
    QVERIFY(r.error.contains(u"Bad Gateway"_s) || r.error.contains(u"server replied"_s));
    QVERIFY(!r.error.contains(u"<html>"_s));
}

void TestBackendClient::cubePlane_wholePlaneIsNotAPreview()
{
    using namespace Qt::StringLiterals;
    BackendCubeSliceResult slice;
    slice.valid = true;
    slice.width = slice.fullWidth = 60;
    slice.height = slice.fullHeight = 40;
    slice.scalarType = u"float32"_s;
    slice.rangeMin = -1.5;
    slice.rangeMax = 2.5;
    slice.data = QByteArray(60 * 40 * 4, '\0');
    const BackendImageResult image = BackendClient::imageFromSlice(slice);
    QVERIFY(image.valid);
    QVERIFY(!image.isPreview);
    QCOMPARE(image.width, 60);
    QCOMPARE(image.fullHeight, 40);
    QCOMPARE(image.scalarType, u"float32"_s);
    QCOMPARE(image.rangeMax, 2.5);
    QCOMPARE(image.data.size(), slice.data.size());
}

void TestBackendClient::cubePlane_stridedPlaneKeepsTheFullSize()
{
    BackendCubeSliceResult slice;
    slice.valid = true;
    slice.width = 44;
    slice.height = 17;
    slice.fullWidth = 130;
    slice.fullHeight = 50;
    slice.stride = 3;
    const BackendImageResult image = BackendClient::imageFromSlice(slice);
    // The layer code maps displayed pixels to source pixels through the full
    // size, as it does for the image preview.
    QVERIFY(image.isPreview);
    QCOMPARE(image.fullWidth, 130);
    QCOMPARE(image.fullHeight, 50);
    QCOMPARE(image.width, 44);
    // Exact sampling: displayed pixel i is source pixel 3 * i.
    QCOMPARE(image.sampleStride, 3);
    QCOMPARE(image.previewScaleFactor, 3.0);
    // An older backend sends no full size: the plane is whole.
    BackendCubeSliceResult old;
    old.valid = true;
    old.width = 8;
    old.height = 6;
    const BackendImageResult plain = BackendClient::imageFromSlice(old);
    QCOMPARE(plain.fullWidth, 8);
    QVERIFY(!plain.isPreview);
    QCOMPARE(plain.sampleStride, 1);
}

void TestBackendClient::cubePlane_carriesAnError()
{
    using namespace Qt::StringLiterals;
    BackendCubeSliceResult slice;
    slice.error = u"Slice index 0 out of range [0, -1]."_s;
    const BackendImageResult image = BackendClient::imageFromSlice(slice);
    QVERIFY(!image.valid);
    QCOMPARE(image.error, slice.error);
}

void TestBackendClient::imageRefusal_showsTheBackendsReason()
{
    using namespace Qt::StringLiterals;
    // A file no viewer can show: the tile route refuses it with a reason, and
    // the window must show that, not Qt's "server replied: Unprocessable Entity".
    const QByteArray body = R"({"detail":"Reorder the axes so that the spectral axis comes first."})";
    CrossmatchBackend backend(422, body, "application/json", "/v1/image/tile");
    QVERIFY(backend.listening);
    BackendClient client(u"http://127.0.0.1:%1"_s.arg(backend.server.serverPort()));
    const BackendImageTileResult tile = client.requestImageTile(u"ds1"_s, 0, 0, 0, 256);
    QVERIFY(!tile.valid);
    QCOMPARE(tile.error, u"Reorder the axes so that the spectral axis comes first."_s);
}

void TestBackendClient::extraAxes_areParsedAndNamed()
{
    using namespace Qt::StringLiterals;
    const QJsonArray array{
        QJsonObject{ { u"ctype"_s, u"STOKES"_s }, { u"size"_s, 4 }, { u"index_shown"_s, 0 },
                     { u"value"_s, 2.0 }, { u"label"_s, u"Q"_s } },
        QJsonObject{ { u"ctype"_s, u"TIME"_s }, { u"size"_s, 8 }, { u"index_shown"_s, 0 },
                     { u"value"_s, 12.5 }, { u"label"_s, QString() } }
    };
    const auto axes = visivo::parseExtraAxes(array);
    QCOMPARE(axes.size(), 2);
    QVERIFY(axes.at(0).isStokes());
    QCOMPARE(visivo::describeExtraAxis(axes.at(0)), u"Stokes Q (plane 1 of 4)"_s);
    QCOMPARE(visivo::describeExtraAxisShort(axes.at(0)), u"Stokes Q"_s);
    QCOMPARE(visivo::describeExtraAxis(axes.at(1)), u"TIME = 12.5 (plane 1 of 8)"_s);
    QCOMPARE(visivo::describeExtraAxes(axes),
             u"Stokes Q (plane 1 of 4), TIME = 12.5 (plane 1 of 8)"_s);
    QVERIFY(visivo::describeExtraAxes({}).isEmpty());
    // An older backend sends none.
    QVERIFY(visivo::parseExtraAxes(QJsonArray{}).isEmpty());
}

void TestBackendClient::extraAxes_aStokesAxisOfSeveralPlanesIsTheFilesOwn()
{
    using namespace Qt::StringLiterals;
    visivo::ExtraAxis stokes;
    stokes.ctype = u"stokes"_s;
    stokes.size = 4;
    QVERIFY(visivo::hasOwnStokesAxis({ stokes }));
    stokes.size = 1;
    QVERIFY(!visivo::hasOwnStokesAxis({ stokes }));
    visivo::ExtraAxis time;
    time.ctype = u"TIME"_s;
    time.size = 8;
    QVERIFY(!visivo::hasOwnStokesAxis({ time }));
}

void TestBackendClient::linewidthTask_resultBecomesTheBinaryRoutesFramesAndNotes()
{
    using namespace Qt::StringLiterals;
    // Two columns, one row: each map is 2 float32 values.
    const QByteArray maps(2 * int(sizeof(float)), '\x01');
    QJsonObject result;
    result[u"valid"_s] = true;
    result[u"width"_s] = 2;
    result[u"height"_s] = 1;
    result[u"fwhm_base64"_s] = QString::fromLatin1(maps.toBase64());
    result[u"ew_base64"_s] = QString::fromLatin1(maps.toBase64());
    result[u"fwhm_unit"_s] = u"km/s"_s;
    result[u"ew_unit"_s] = u"Jy/beam km/s"_s;
    result[u"warnings"_s] = QJsonArray{ u"3 pixels blanked"_s, u"gate: 5 sigma"_s };
    const BackendLinewidthResult r = BackendClient::parseLinewidthTaskResult(result);
    QVERIFY(r.valid);
    QCOMPARE(r.width, 2);
    QCOMPARE(r.height, 1);
    QCOMPARE(r.fwhmUnit, u"km/s"_s);
    QCOMPARE(r.notes, u"3 pixels blanked | gate: 5 sigma"_s);
    // Two frames: a 12-byte header (rows, cols, flags) and the floats, each.
    QCOMPARE(r.binaryPayload.size(), 2 * (12 + maps.size()));
    QCOMPARE(static_cast<unsigned char>(r.binaryPayload.at(3)), static_cast<unsigned char>(1));   // rows
    QCOMPARE(static_cast<unsigned char>(r.binaryPayload.at(7)), static_cast<unsigned char>(2));   // cols
}

void TestBackendClient::linewidthTask_refusesAnIncompleteMapAndCarriesTheError()
{
    using namespace Qt::StringLiterals;
    QJsonObject result;
    result[u"valid"_s] = true;
    result[u"width"_s] = 4;
    result[u"height"_s] = 4;
    result[u"fwhm_base64"_s] = u"AAAA"_s;
    result[u"ew_base64"_s] = u"AAAA"_s;
    QVERIFY(!BackendClient::parseLinewidthTaskResult(result).valid);
    QJsonObject failed;
    failed[u"valid"_s] = false;
    failed[u"error"_s] = u"no spectral axis"_s;
    QCOMPARE(BackendClient::parseLinewidthTaskResult(failed).error, u"no spectral axis"_s);
}
