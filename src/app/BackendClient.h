#ifndef BackendClient_h
#define BackendClient_h

#include "AlmaArchive.h"
#include "DatasetBeam.h"
#include "ExtraAxes.h"
#include "PhysicalUnits.h"
#include "AmrView.h"
#include "PlutoCartesianView.h"
#include "PlutoCompanions.h"
#include "FilePreview.h"
#include "ImageFitRequest.h"
#include "MassFunctions.h"
#include "BlackHoleHistory.h"
#include "RunLog.h"
#include "ObjectProperties.h"
#include "ParticleProfiles.h"
#include "ParticleSmooth.h"
#include "SnapshotCrop.h"
#include "SnapshotState.h"
#include "VbtByteOrder.h"
#include "VolumeSeries.h"

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QMutex>
#include <QWaitCondition>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QVector>
#include <QList>
#include <QPair>
#include <QNetworkRequest>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <chrono>

#include <array>
#include <functional>
#include <atomic>
#include <limits>
#include <map>
#include <optional>
#include <vector>

namespace visivo {
struct BackendTaskControl;

/// A snapshot's particle types as the classifier and the catalogue open list
/// them (issue #31): `[{name, path, num_rows}]` -> (name, path) pairs, the
/// shape DatasetName's rememberFieldNames takes. Entries without a path are
/// left out; anything else than an array is none.
inline QList<QPair<QString, QString>> parseParticleComponents(const QJsonValue &value)
{
    QList<QPair<QString, QString>> out;
    const QJsonArray items = value.toArray();
    for (const QJsonValue &item : items) {
        const QJsonObject object = item.toObject();
        const QString path = object.value(QStringLiteral("path")).toString();
        if (!path.isEmpty())
            out.append({ object.value(QStringLiteral("name")).toString(), path });
    }
    return out;
}

/// The rows of each of those components, by path (`num_rows`); one the backend
/// did not count is left out (the several-components view words it without a
/// count, issue #394).
inline QHash<QString, qint64> parseParticleComponentRows(const QJsonValue &value)
{
    QHash<QString, qint64> out;
    const QJsonArray items = value.toArray();
    for (const QJsonValue &item : items) {
        const QJsonObject object = item.toObject();
        const QString path = object.value(QStringLiteral("path")).toString();
        const QJsonValue rows = object.value(QStringLiteral("num_rows"));
        if (!path.isEmpty() && rows.isDouble())
            out.insert(path, static_cast<qint64>(rows.toDouble()));
    }
    return out;
}
} // namespace visivo

struct BackendFileEntry
{
    QString name;
    QString path;
    QString type;
    qint64 size{ 0 };
    QString modifiedTime;
    bool isFits{ false };
    /// A directory that is one image: "casa" (a CASA image) or "miriad" (a
    /// MIRIAD dataset). Opened like a file; the backend converts it to FITS
    /// (issue #495). Empty for anything else.
    QString dataset;
};

// One finished task as reported by /v1/health (newest first). Used to render
// the "Recent operations" trail in the DataHub System Insights panel.
struct BackendRecentTask
{
    QString operation;        // "moment", "pv", "image_full", …
    QString status;           // "done" | "failed" | "cancelled"
    double durationSeconds{ 0.0 };
    double ageSeconds{ 0.0 }; // seconds since the task finished
    bool cacheHit{ false };
};

struct BackendHealthResult
{
    bool ok{ false };
    QString error;
    int workers{ 0 };
    int activeSessions{ 0 };
    int productCacheEntries{ 0 };
    int productCacheCapacity{ 0 };
    int taskRegistryEntries{ 0 };
    int queuedTasks{ 0 };   ///< tasks not started yet (health 'queued_tasks')
    bool taskTtlEnabled{ false };
    int taskTtlSeconds{ 0 };
    // Live activity, populated from the new /v1/health snapshot fields.
    int runningTasks{ 0 };
    std::vector<BackendRecentTask> recentTasks;
};

/// What one file is, as answered by POST /v1/files/classify.
///
/// The Data Hub used to ask the user to choose the *kind* of file before the
/// file: three "Open …" entries, two of which accepted `.fits`. This result is
/// what replaced that question — the backend looks at the bytes, and the client
/// only asks when the content genuinely is ambiguous (`opener == "ask"`).
struct BackendClassifyResult
{
    bool valid{ false };
    QString error;
    QString path;
    /// The path to hand the opener when it differs from `path` — a VBT chosen
    /// by its `.bin` opens by its `.head` sidecar. Empty means "use `path`".
    QString openPath;
    /// image | cube | dynspec | fits-table | catalogue | vbt | compressed |
    /// directory | unknown
    QString kind;
    /// dataset | catalogue | vbt | ask | unsupported
    QString opener;
    /// False when the client should ask the user rather than dispatch.
    bool confident{ false };
    /// One sentence naming what was found, for the prompt when we do ask.
    QString detail;
    /// A particle snapshot's particle types, (name, path to open), when it
    /// has several (issue #31); `openPath` is the first.
    QList<QPair<QString, QString>> components;
    /// A PLUTO output that does not open as it stands (issue #585): the files
    /// it needs and where they were found. Empty rows for every other file.
    visivo::plutocompanions::Status plutoCompanions;
};

struct BackendListFilesResult
{
    bool valid{ false };
    QString error;
    QString currentPath;
    std::vector<BackendFileEntry> entries;
};

struct BackendSessionDatasetEntry
{
    QString datasetId;
    QString kind;        ///< "cube" | "image" | "" if unknown
    QString path;
    int width{ 0 };
    int height{ 0 };
    int depth{ 0 };
    QString bunit;               ///< brightness unit; empty when unknown
    QString spectralAxisType;    ///< "VRAD", "FREQ"...; empty without a spectral axis
    QString spectralAxisUnit;
    int etaMbFromHeader{ -1 };   ///< 1 the header gives a main-beam efficiency, 0 it does not, -1 unknown
};

struct BackendSessionDatasetsResult
{
    bool valid{ false };
    QString error;
    QString sessionId;
    std::vector<BackendSessionDatasetEntry> datasets;
};

/// One diagnostics event mirrored from the backend's in-process ring buffer.
/// Same shape as the Python ``DiagnosticsEvent`` schema; consumed by the
/// client poller that re-publishes events into ``DiagnosticsManager``.
struct BackendDiagnosticsEvent
{
    qint64  id{ 0 };
    double  ts{ 0. };               ///< UNIX epoch seconds
    QString level;                  ///< "debug" | "info" | "warning" | "error"
    QString category;               ///< Scientific / Backend / Task / WCS / Remote / …
    QString source;
    QString message;
    QString datasetId;
    QString sessionId;
    QString operationTag;
};

struct BackendDiagnosticsEventsResult
{
    bool valid{ false };
    QString error;
    qint64 lastId{ 0 };             ///< Highest id present in the backend buffer
    std::vector<BackendDiagnosticsEvent> events;
};

struct BackendOpenDatasetResult
{
    bool valid{ false };
    QString error;
    QString datasetId;
    QString sessionId;   // R3: echo as X-Visivo-Session in subsequent requests
    QString kind;
    int activeAxes{ 0 };
    int width{ 0 };
    int height{ 0 };
    int depth{ 0 };
    QString degenerateAxesSummary;
    /// The axes past the three of a cube, each at the plane shown (#875).
    QList<visivo::ExtraAxis> extraAxes;
    /// Why no viewer can show the file (it opened as neither image nor cube);
    /// empty for every file one can. The window is not opened when it is set.
    QString notDisplayableReason;
    QString wcsStatus{ QStringLiteral("ok") };
    QString wcsWarningMessage;
    QList<int> wcsSanitizedAxes;
    QString spectralAxisType;
    QString spectralAxisUnit;
    /// Header RESTFRQ/RESTFREQ in Hz; 0 when the header carries neither. Needed
    /// to place a spectral-line list on a velocity axis (rest freq ↔ velocity).
    double restFreqHz{ 0.0 };
    /// The backend can render server-side (it probed an EGL context). False on
    /// a CPU-only or macOS backend, where "Switch to Remote" cannot work at all
    /// — /v1/render/* refuses it.
    bool serverSideRenderingAvailable{ false };
    std::array<double, 3> spacing{ 1.0, 1.0, 1.0 };
    std::array<double, 3> origin{ 0.0, 0.0, 0.0 };
    QString bunit;   ///< raw BUNIT from the FITS header (physical value unit)
    std::array<QString, 3> ctype{ QString(), QString(), QString() };
    /// The header's RADESYS ("" when absent) and EQUINOX (NaN when absent): with
    /// the CTYPEs they say which celestial frame the sky axes are in.
    QString radesys;
    double equinox{ std::numeric_limits<double>::quiet_NaN() };
    std::array<QString, 3> cunit{ QString(), QString(), QString() };
    std::array<double, 3> crval{ 0.0, 0.0, 0.0 };
    std::array<double, 3> crpix{ 1.0, 1.0, 1.0 };
    std::array<double, 3> cdelt{ 1.0, 1.0, 1.0 };
    /// Pixel scale in arcsec from astropy (handles CD matrix / PC matrix).
    /// Prefer over sqrt(|CDELT1*CDELT2|)*3600 for layer alignment.
    double pixelScaleArcsec{ 0.0 };
    /// Effective per-axis CDELT in deg/pix WITH CORRECT SIGN, derived from a
    /// 1-pixel perturbation at CRPIX via astropy WCS.  Valid when effectiveCdeltValid=true.
    /// Unlike the raw cdelt field, this is correct even for CD-matrix-only FITS.
    std::array<double, 3> effectiveCdelt{ 1.0, 1.0, 1.0 };
    bool effectiveCdeltValid{ false };
    /// Sky coordinates (native WCS frame, degrees) of image pixels (0,0) and (0,100).
    /// Computed server-side by astropy to bypass CDELT limitations.
    std::array<double, 2> wcsRefSky00{ 0.0, 0.0 };
    std::array<double, 2> wcsRefSky0100{ 0.0, 0.0 };
    bool wcsRefSkyValid{ false };
    /// Synthesised beam (from BMAJ/BMIN/BPA FITS keywords). Values are in
    /// degrees (major/minor) and degrees E of N (PA). NaN means absent.
    double beamMajorDeg{ std::numeric_limits<double>::quiet_NaN() };
    double beamMinorDeg{ std::numeric_limits<double>::quiet_NaN() };
    double beamPaDeg{ 0.0 };
    /// The cube has one beam per channel (a BEAMS table); the beam above is
    /// the header's (issue #401).
    bool beamPerChannel{ false };
    /// Where the beam above came from: "header", "user" (typed with
    /// setDatasetBeam) or "none"; empty from a backend older than #416.
    QString beamSource;
    /// The values' unit, inferred from TEMPSCAL/BTYPE/LABEL when BUNIT is
    /// missing (see visivo::beam::intensityUnit), and the note saying how.
    QString intensityUnit;
    QString intensityUnitNote;
    /// "header", "user" (typed with setDatasetIntensityUnit), "inferred" or
    /// "none"; empty from a backend older than #742.
    QString intensityUnitSource;
    /// Size-aware loading policy (added for Pattern B).
    /// ``recommendedLoadMode`` is "auto_full" when the cube fits the
    /// laptop's RAM/VTK budget comfortably, or "preview_only" when the
    /// client should default to the downsampled preview and let the user
    /// opt into full-resolution or a ROI crop explicitly. Threshold is
    /// controlled by the backend (VISIVO_FULL_RES_THRESHOLD_BYTES env,
    /// default 4 GiB). For datasets older than this field (legacy
    /// backend) it defaults to "auto_full" so behaviour is unchanged.
    qint64 fileSizeBytes{ 0 };
    qint64 fullResThresholdBytes{ qint64(4) << 30 };
    QString recommendedLoadMode{ QStringLiteral("auto_full") };
    /// A VisIVO Binary Table volume opens one field as a cube (issue #83):
    /// the field shown, and every field of the file with the path that opens
    /// it (empty for any other dataset).
    QString fieldName;
    QList<QPair<QString, QString>> fields;   ///< (name, path)
    /// A VBT volume (issue #165): the byte order its values are read in, the
    /// one its header declares, and the warning when they look like the other.
    QString byteOrder;
    QString byteOrderDeclared;
    visivo::VbtByteOrderWarning byteOrderWarning;
    /// A volume of a simulation (issue #524): its slice may be taken along x, y
    /// or z, and its values and coordinates may have physical units.
    bool simulationVolume{ false };
    visivo::units::PhysicalUnits physicalUnits;
};

/// A small text file of the backend's filesystem, read whole (POST /v1/files/read_text).
struct BackendTextFileResult
{
    bool valid{ false };
    QString error;      ///< the backend's own reason (too large, binary, not accessible)
    QString text;
};

/// The answer of a JSON POST to a route named at run time (a replayed recipe step).
struct BackendRouteAnswer
{
    bool ok{ false };
    QString error;        ///< the backend's own reason, or the transport's
    QJsonObject answer;   ///< the reply, when it is a JSON object
};

struct BackendFileHeaderResult
{
    bool valid{ false };
    QString error;
    QStringList cards;
};

/// The spectral axis a product (moment, PV) is computed on (issue #496): the
/// window's choice from WCS > Spectral Axis. The default is the file's own
/// axis, and a request for it carries no extra field.
struct BackendSpectralChoice
{
    QString quantity{ QStringLiteral("native") };   ///< native, frequency, vrad, vopt
    QString frame{ QStringLiteral("native") };      ///< native or a SPECSYS name
    double restFreqHz{ 0.0 };                       ///< 0: the header's
    /// The unit the axis is shown in (issue #582): m/s, km/s, Hz, kHz, MHz, GHz;
    /// native is the quantity's own.
    QString unit{ QStringLiteral("native") };
    /// The brightness unit the values are shown in (issue #582), one of the
    /// file's offers; empty is the file's own. The moments and the PV diagram
    /// come out in it, and a mask threshold sent with them is in it.
    QString displayUnit;

    bool isNative() const
    {
        return (quantity.isEmpty() || quantity == QLatin1String("native"))
                && (frame.isEmpty() || frame == QLatin1String("native"))
                && (unit.isEmpty() || unit == QLatin1String("native"));
    }

    /// @p body with spectral_quantity / spectral_frame / rest_freq_hz /
    /// spectral_unit added for a choice that is not the file's own axis, and
    /// display_unit for a brightness shown in another unit.
    QJsonObject applyTo(QJsonObject body) const
    {
        if (!displayUnit.isEmpty())
            body.insert(QStringLiteral("display_unit"), displayUnit);
        if (isNative())
            return body;
        body.insert(QStringLiteral("spectral_quantity"), quantity);
        body.insert(QStringLiteral("spectral_frame"), frame);
        if (restFreqHz > 0.0)
            body.insert(QStringLiteral("rest_freq_hz"), restFreqHz);
        if (!unit.isEmpty() && unit != QLatin1String("native"))
            body.insert(QStringLiteral("spectral_unit"), unit);
        return body;
    }
};

struct BackendMomentResult
{
    bool valid{ false };
    QString error;
    int width{ 0 };
    int height{ 0 };
    QString scalarType;
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    QString spectralAxisType; // CTYPE3 value, e.g. "FREQ", "VRAD"
    QString spectralAxisUnit; // CUNIT3 value, e.g. "Hz", "km/s"
    /// The axis the moment was computed on (a backend before #496 leaves them empty).
    QString spectralQuantity; // frequency, vrad, vopt
    QString spectralFrame;    // SPECSYS name
    double restFreqHz{ 0.0 }; // rest frequency of the velocities, Hz
    QString momentUnit;       // e.g. "Jy/beam Hz", "km/s", "km^2/s^2"
    QString bunit;            // raw BUNIT from the FITS header
    QString wcsStatus{ QStringLiteral("ok") }; // "ok", "sanitized", or "degraded"
    QString wcsWarningMessage;                  // human-readable WCS warning, empty when ok
    QByteArray data;
};

/// Raw binary array result from the /binary transport endpoints.
/// \c data holds \c rows*cols*4 bytes of float32 LE pixel values, row-major.
/// NaN encodes masked / invalid pixels.
struct BinaryArrayResult
{
    int rows{ 0 };
    int cols{ 0 };
    QByteArray data;   // raw float32 bytes, rows*cols*4 bytes
    QString error;
};

struct BackendTaskCreateResult
{
    bool valid{ false };
    QString error;
    QString taskId;
    QString status;
    bool cacheHit{ false };
    /// HTTP status of the create request (0 = no answer). 404/405 means the
    /// backend has no such task route, the one case for the sync fallback
    /// (visivo::isMissingTaskRoute); from createSourceFindTask, 503 means
    /// "finder not installed here".
    int httpStatus{ 0 };
    /// The reply's body on an HTTP error (createRenderTask): the reason, or
    /// an older backend's bare "Not Found" (visivo::isMissingRouteReply).
    QByteArray errorBody;
};

/// POST /v1/sofia2/suggest/{id}: the body as it came (valid only on 200),
/// the HTTP status, and on a refusal the service's reason in words.
struct BackendSofiaSuggestResult
{
    int httpStatus{ 0 };      ///< 0 = no answer
    QString error;
    QJsonObject body;
};

/// One answer of the headset pairing routes (/v1/vr/pair, issue #214), raw:
/// app/VrPair.h reads it, so the meaning of each status is unit-tested there.
struct BackendVrPairReply
{
    int httpStatus{ 0 };      ///< 0 = no answer
    QString error;            ///< Qt's words when there was no answer
    QByteArray body;
    QString date;             ///< the reply's Date header, to place expires_at on our clock
    /// The token the client ended up sending (a 401 retry may adopt the local
    /// token file's): for the caller to keep. Never shown or logged.
    QString token;
    /// Filled by the pairing dialog, not by BackendClient: the GET /v1/vr/pair
    /// body read just before the code was asked for (empty if it failed).
    QByteArray statusBefore;
};

/// One answer of the headset hub (/v1/vr/headset, /v1/vr/activity, issue
/// #238), raw: app/VrHeadsetHub.h reads it, so its meaning is unit-tested there.
struct BackendVrHubReply
{
    int httpStatus{ 0 };      ///< 0 = no answer
    QString error;            ///< Qt's words when there was no answer
    QByteArray body;
};

/// A source finder the backend can run (GET /v1/finders): SoFiA-2 for cubes,
/// photutils for images; ``parameters`` names what a caller may set.
struct BackendFinderInfo
{
    QString name;
    QStringList kinds;              ///< "cube", "image"
    QString description;
    QMap<QString, QString> parameters;   ///< name → what it means
    bool available{ false };
    QString reason;                 ///< why not available (no executable)
};

struct BackendFindersResult
{
    bool valid{ false };
    QString error;
    QVector<BackendFinderInfo> finders;
};

struct BackendTaskStatusResult
{
    bool valid{ false };
    QString error;
    QString taskId;
    QString operation;
    QString status;
    double progress{ 0.0 };
    bool cacheHit{ false };
    QJsonObject resultObject;
};

struct BackendCubePreviewResult
{
    bool valid{ false };
    QString error;
    int width{ 0 };
    int height{ 0 };
    int depth{ 0 };
    QString scalarType;
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    /// The cube's default 3-D threshold, from its noise (issue #93); absent
    /// from an older backend.
    bool hasDefaultThreshold{ false };
    double defaultThreshold{ 0. };
    /// Where isolated spikes would stretch the data range, the colour range to
    /// start with (issue #755); absent otherwise and from an older backend.
    bool hasDefaultRange{ false };
    double defaultRangeLow{ 0. };
    double defaultRangeHigh{ 0. };
    /// Which preview it is (#320): "pyramid" (block means of a pyramid level)
    /// or "strided" (every stride-th voxel); empty from an older backend,
    /// which only made strided ones.
    /// The default line mask of a spectral-line cube (#755): the answer's
    /// ``default_mask`` object without its payload, and the mask itself, one
    /// byte per preview voxel (the preview's grid, x fastest), decompressed.
    /// Both empty for any other cube and from an older backend.
    QJsonObject defaultMask;
    QByteArray defaultMaskData;
    QString source;
    int level{ -1 };          ///< the pyramid level read, -1 when strided
    int stride{ 0 };          ///< cube voxels per preview voxel (factors); 0 when not sent
    /// Preview voxel i stands for cube voxel i * stride + voxelOffset.
    double voxelOffset{ 0. };
    QByteArray data;
};

/// POST /v1/cube/pyramid_status (#321): the cube's brick pyramid and the
/// levels a region of the cube can be read at.
struct BackendPyramidStatus
{
    bool valid{ false };
    QString error;
    int httpStatus{ 0 };      ///< 404: a backend without the route
    /// ready, building, missing, failed or unsupported.
    QString state;
    double progress{ 0. };
    int levels{ 0 };
    int brick{ 0 };
    /// Level shapes, level 0 first, as x, y, z (the backend sends z, y, x).
    QVector<std::array<int, 3>> shapes;
    qint64 bytesEstimate{ 0 };

    bool ready() const { return valid && state == QLatin1String("ready"); }
};

/// POST /v1/cube/region_level_bin (#321): one box of one level of the cube,
/// with its ghost samples.
struct BackendRegionLevelResult
{
    bool valid{ false };
    QString error;
    int httpStatus{ 0 };
    int width{ 0 };           ///< samples along x, ghosts included
    int height{ 0 };
    int depth{ 0 };
    int level{ 0 };
    /// cube (level 0), pyramid (block means) or strided.
    QString source;
    /// The level index of sample 0 (ghost included), x, y, z.
    std::array<int, 3> levelOrigin{ 0, 0, 0 };
    /// Level voxel i stands for cube voxel i * 2^level + voxelOffset.
    double voxelOffset{ 0. };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    QByteArray data;          ///< float32, x fastest, NaN for blanks
};

struct BackendCubeSliceResult
{
    bool valid{ false };
    QString error;
    int width{ 0 };
    int height{ 0 };
    QString scalarType;
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    QByteArray data;
    /// Sample (i, j) is plane pixel (x0 + i * stride, y0 + j * stride) of a
    /// fullWidth x fullHeight plane (issue #381). A backend before it sends
    /// none of these and answers every pixel: the defaults say so.
    int fullWidth{ 0 };
    int fullHeight{ 0 };
    int x0{ 0 };
    int y0{ 0 };
    int stride{ 1 };
    /// The plane served (issue #524): its axis ("x", "y" or "z"), its index
    /// along it and the number of planes the axis has. 0 planes: an older
    /// backend, which only serves z planes.
    QString axis;
    int index{ 0 };
    int planes{ 0 };
};

struct BackendCubeSubvolumeResult
{
    bool valid{ false };
    QString error;
    int width{ 0 };
    int height{ 0 };
    int depth{ 0 };
    QString scalarType;
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    QString spectralAxisType;
    QString spectralAxisUnit;
    QString bunit;
    QByteArray data;
    /// The Z-slabs as fetched, in Z order, when the caller asked to keep them
    /// (``keepSlabs``): the volume can then be assembled straight into its final
    /// buffer, slab by slab, instead of through a stitched copy that doubles the
    /// transient memory of a multi-GB load. ``data`` is empty in that case.
    QList<QByteArray> slabs;
};

/// The part of the band a PV diagram covers (issue #520): channels (0-based,
/// inclusive) and/or values of the chosen spectral axis, every bound optional.
/// Nothing set: the whole band, and the request carries no extra field.
struct BackendSpectralRange
{
    int channelStart{ -1 };   ///< < 0: not set
    int channelEnd{ -1 };
    std::optional<double> valueMin;   ///< in the axis' unit (km/s, Hz, ...)
    std::optional<double> valueMax;

    bool isSet() const
    {
        return channelStart >= 0 || channelEnd >= 0 || valueMin.has_value() || valueMax.has_value();
    }
    bool operator==(const BackendSpectralRange &o) const
    {
        return channelStart == o.channelStart && channelEnd == o.channelEnd
                && valueMin == o.valueMin && valueMax == o.valueMax;
    }

    /// @p body with channel_start / channel_end / spectral_min / spectral_max
    /// added for the bounds that are set.
    QJsonObject applyTo(QJsonObject body) const
    {
        if (channelStart >= 0)
            body.insert(QStringLiteral("channel_start"), channelStart);
        if (channelEnd >= 0)
            body.insert(QStringLiteral("channel_end"), channelEnd);
        if (valueMin)
            body.insert(QStringLiteral("spectral_min"), *valueMin);
        if (valueMax)
            body.insert(QStringLiteral("spectral_max"), *valueMax);
        return body;
    }
};

struct BackendCubePvResult
{
    bool valid{ false };
    QString error;
    int numSamples{ 0 };
    int depth{ 0 };
    QString scalarType;
    QByteArray positions;        // pixel-distance offset along path (float32[N])
    QByteArray positionsArcsec;  // angular offset in arcseconds (float32[N])
    double pixelScaleArcsecPerPixel{ 0. };
    QString spatialUnit;         // "arcsec" when physical coords are available
    QByteArray data;
    QString computedOn;
    int widthPixels{ 1 };
    double widthArcsec{ 0. };    ///< the band's width on the sky; 0 from an older backend
    /// Where each vertex lies on the offset axis (arcsec from the first); empty
    /// from an older backend.
    QVector<double> vertexOffsetsArcsec;
    int channelStart{ 0 };       ///< the channels covered (0-based, inclusive)
    int channelEnd{ -1 };        ///< -1: not reported (an older backend: the whole band)
    int vertexCount{ 0 };
    double totalLength{ 0. };
    int validSamples{ 0 };
    QString spectralAxisType;
    QString spectralAxisUnit;
    QString spectralFrame;       ///< SPECSYS of the coordinates (empty from an older backend)
    /// Channel coordinates in spectralAxisUnit, channel 0 first (may DEcrease:
    /// CDELT < 0). Empty from a backend that predates them.
    QVector<double> spectralCoordinates;
    /// Pixel offset → sky arcsec, row-major [a, b, c, d]: the geometry the cut was
    /// sampled in (non-square / skewed pixels). Empty from an older backend.
    QVector<double> skyMatrixArcsec;
    QString bunit;
    double beamMajor{ 0.0 };
    double beamMinor{ 0.0 };
    double beamPa{ 0.0 };
};

/// POST /v1/products/pv_fits — the PV diagram as a 2-D FITS in Workspace Exports.
struct BackendSavePvFitsResult
{
    bool valid{ false };
    QString error;
    QString outputPath;
    QString workspaceFilename;
    int width{ 0 };    ///< samples along the path
    int height{ 0 };   ///< channels
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    QString bunit;
};

struct BackendCubeNoiseResult
{
    bool valid{ false };
    QString error;
    int channelStart{ 0 };
    int channelEnd{ 0 };
    int numChannels{ 0 };
    QVector<double> mad;
    QVector<double> sigma;
    int x0{ 0 };
    int x1{ 0 };
    int y0{ 0 };
    int y1{ 0 };
    // Fraction (0..1) of finite pixels in the region that were exactly 0.
    // High values typically mean the region overlaps off-source blanked
    // area; the dialog surfaces a warning when this is the case.
    double blankFraction{ 0.0 };
};

struct BackendCatalogueFieldInfo
{
    QString name;
    QString type;
};

struct BackendCatalogueInfo
{
    bool valid{ false };
    QString error;
    QString datasetId;
    QString sessionId;
    int numRows{ 0 };
    std::vector<BackendCatalogueFieldInfo> fields;
    QString raField;
    QString decField;
    // Cartesian (3-D) catalogues (.speck / XYZ): positions are the X/Y/Z fields.
    QString xField;
    QString yField;
    QString zField;
    // Galactic catalogues (the VLKB's): positions are l/b columns, not RA/Dec.
    QString glonField;
    QString glatField;
    QString coordSystem{ QStringLiteral("sky") };   // "sky", "galactic" or "cartesian"
    /// What the backend did to the table on the way in (repeated rows merged),
    /// in words, for the user to read. Empty from an older backend.
    QStringList notes;
    /// The points can be drawn on the backend (/v1/render, issue #83): a VBT
    /// point table on a backend that renders server-side.
    bool serverSideRenderingAvailable{ false };
    /// A VBT point table (issue #165): as for BackendOpenDatasetResult.
    QString byteOrder;
    QString byteOrderDeclared;
    visivo::VbtByteOrderWarning byteOrderWarning;
    /// The format read: a particle snapshot is told by its content, whatever
    /// format was asked for (issue #31). Empty from an older backend.
    QString format;
    /// A simulation's particles read in place (a VBT of points, a snapshot's
    /// particle type): drawn as a point table, not as a catalogue's sources.
    bool particles{ false };
    /// The path the dataset is known by (a snapshot's particle-type
    /// reference); empty from an older backend: the path asked for.
    QString path;
    /// A snapshot's particle types, (name, path): each opens on its own.
    QList<QPair<QString, QString>> components;
    /// Their rows, by path (parseParticleComponentRows).
    QHash<QString, qint64> componentRows;
    /// Gadget snapshot and selected particle-type metadata. In particular,
    /// component contains the stored units and physical conversion factors.
    QJsonObject snapshot;
    QJsonObject component;
};

/// Numbered snapshot files surrounding an open particle table.
struct BackendPointSeriesResult
{
    bool valid{ false };
    QString error;
    QStringList paths;
    QVector<int> numbers;
    /// Per output: whether it can be opened with the particle type shown
    /// (issue #446). Empty from an older backend: every output can.
    QVector<bool> available;
    /// The outputs the window itself failed to open (not a reply field): they
    /// stay skipped across replies, unlike an output the backend marked
    /// unavailable because its snapshot was being written or broken.
    QStringList openFailures;
    int index{ -1 };
    int count{ 0 };
    /// Asked with state:true (issue #601): whether each output is whole, a
    /// running simulation's still being written. Empty when not asked, from an
    /// older backend, or when it did not line up with the paths.
    QVector<visivo::snapshot::State> states;
    /// The newest output that is whole (or not a Gadget snapshot); -1 when
    /// states were not asked for.
    int newestComplete{ -1 };
    /// When the backend looked, seconds since the epoch; 0 when not asked.
    double polledAt{ 0.0 };
};

struct BackendCatalogueSubset
{
    bool valid{ false };
    QString error;
    QList<QVariantMap> rows;
};

struct BackendSampSendResult
{
    bool valid{ false };
    QString error;
    QString jobId;
    bool sentDirect{ false };
    /// With returnMessage: the message for the client to send itself.
    QString mtype;
    QVariantMap params;
    qint64 rows{ -1 };       ///< rows of the table sent, when the backend read it
    qint64 sizeBytes{ 0 };   ///< size of the staged file
    /// send-catalogue staged only the rows asked for. A backend that predates
    /// row_indices says nothing, and has staged the whole table.
    bool subset{ false };
};

/// POST /v1/datasets/pixel_to_sky: a pixel's ICRS position from the file's
/// full WCS (SAMP coord.pointAt.sky).
struct BackendPixelSkyResult
{
    bool valid{ false };
    QString error;
    /// The backend has no such route (older than the client): the caller
    /// falls back to its own, simpler, conversion.
    bool routeMissing{ false };
    double raDeg{ 0.0 };
    double decDeg{ 0.0 };
    QString frame;   ///< the image's own celestial frame (icrs, fk5, galactic, …)
};

struct BackendSampImportResult
{
    bool valid{ false };
    QString error;
    QString token;
    QString backendPath;
    QString filename;
};

// ── Tabular query (shared for catalogue + VBT point) ─────────────────────────

struct BackendTabularFilter
{
    QString field;
    QString op;    // "=", "!=", ">", ">=", "<", "<=", "contains", "in"
    QString value;
    /// Empty for a field predicate; "box" or "sphere" for a spatial predicate.
    QString shape;
    QString name;
    QStringList fields;
    std::array<double, 3> minimum{ 0.0, 0.0, 0.0 };
    std::array<double, 3> maximum{ 0.0, 0.0, 0.0 };
    std::array<double, 3> centre{ 0.0, 0.0, 0.0 };
    double radius{ 0.0 };

    bool isSpatial() const { return shape == QStringLiteral("box")
                                    || shape == QStringLiteral("sphere"); }
};

struct BackendTabularQueryRequest
{
    QString datasetId;
    int limit{ 100000 };
    int offset{ 0 };
    /// Empty requests every field.  A first-paint query can project only the
    /// coordinates and initial visual quantity, then hydrate the same stable
    /// sample in the background.
    QStringList fields;
    std::vector<BackendTabularFilter> filters;
    QString sortField;
    QString sortDirection; // "asc" or "desc", empty = no sort
    /// More rows matching than ``limit``: an even sample of them, from the
    /// ``phase``-th, instead of a page (``offset`` unused); see the response's step.
    bool evenSample{ false };
    /// Stable random stratified pages spanning all matches, with disjoint phases.
    bool randomSample{ false };
    int phase{ 0 };
};

struct BackendTabularQueryResponse
{
    bool valid{ false };
    QString error;
    int totalRows{ 0 };
    int returnedRows{ 0 };
    int step{ 1 };   ///< an even sample: one matching row in this many
    // Catalogue: row-oriented
    QList<QVariantMap> rows;
    /// Catalogue: the 0-based position of each row in the table as opened
    /// (before filter, sort or sample). Empty when the backend does not say.
    QList<qint64> rowIndex;
    // VBT point: column-oriented, decoded float64
    std::map<QString, std::vector<double>> columns;
    QStringList fieldNames;
    int numRows{ 0 };
};

struct BackendCatalogueDiagnosticsRequest
{
    QString datasetId;
    QString field;
    QString weightField;
    int bins{ 64 };
    std::vector<BackendTabularFilter> filters;
    /// Percentiles (each between 0 and 100, exclusive) of the field's finite
    /// values over the selection, the median being 50; none asked, none read.
    QVector<double> percentiles;
};

/// One percentile of a selection's column (BackendCatalogueDiagnosticsResponse).
struct BackendPercentile
{
    double percentile{ 0.0 };
    double value{ 0.0 };
};

struct BackendCatalogueDiagnosticsResponse
{
    bool valid{ false };
    QString error;
    bool cancelled{ false };   ///< stopped by the user (catalogueDiagnosticsFollowingTask)
    QString field;
    QString fieldUnit;
    QString weightField;
    QString weightUnit;
    QString weighting;
    QStringList selection;
    qint64 selectedRows{ 0 };
    qint64 finiteRows{ 0 };
    double minimum{ 0.0 };
    double maximum{ 0.0 };
    double mean{ 0.0 };
    double sum{ 0.0 };   ///< of the finite values; an older backend does not say (NaN)
    double stddev{ 0.0 };
    QVector<BackendPercentile> percentiles;   ///< as asked, in the order asked
    std::optional<double> weightedMean;
    std::optional<double> weightSum;
    QVector<double> binEdges;
    QVector<double> counts;
};

// ── VBT (VisIVO Binary Table) ─────────────────────────────────────────────────

struct BackendVbtFieldInfo
{
    QString name;
    QString type; // "float32" or "float64"
};

struct BackendVbtOpenResult
{
    bool valid{ false };
    QString error;
    QString datasetId;
    QString sessionId;
    QString kind;        // "point" or "volume"
    std::vector<BackendVbtFieldInfo> fields;
    int numRows{ 0 };
    QString scalarType;  // "float32" or "float64"
    // volume only:
    std::array<int, 3> dimensions{ 0, 0, 0 };
    std::array<double, 3> spacing{ 1.0, 1.0, 1.0 };
    QString byteOrder;           // issue #165, as for BackendCatalogueInfo
    QString byteOrderDeclared;
    visivo::VbtByteOrderWarning byteOrderWarning;
};

struct BackendVbtSubsetResult
{
    bool valid{ false };
    QString error;
    QString kind;       // "point" or "volume"
    int numRows{ 0 };
    QStringList fieldNames;
    // point data: decoded float64 columns keyed by field name
    std::map<QString, std::vector<double>> columns;
    // volume data: single-field float32-LE block
    QString fieldName;
    QByteArray block;
    std::array<int, 3> dimensions{ 0, 0, 0 };
    std::array<double, 3> spacing{ 1.0, 1.0, 1.0 };
};

struct BackendImageResult
{
    bool valid{ false };
    QString error;
    int width{ 0 };
    int height{ 0 };
    int fullWidth{ 0 };
    int fullHeight{ 0 };
    QString scalarType;
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    bool isPreview{ false };
    double previewScaleFactor{ 1.0 };
    /// A plane read every N pixels (a cube plane, #875): displayed pixel i is source
    /// pixel i * N exactly. 0 for the image preview, whose cells are averaged
    /// positions (ImageLod::previewMapping).
    int sampleStride{ 0 };
    QByteArray data;
};

struct BackendImageTileResult
{
    bool valid{ false };
    QString error;
    int width{ 0 };        ///< actual tile pixel dims (≤ tileSize at edges)
    int height{ 0 };
    int fullWidth{ 0 };
    int fullHeight{ 0 };
    int level{ 0 };
    int numLevels{ 1 };
    int tileX{ 0 };
    int tileY{ 0 };
    int tileSize{ 256 };
    QString scalarType;
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    /// Issue #85: from the image's averaged pyramid (pixel i of level L is the
    /// mean of source pixels i*2^L .. (i+1)*2^L - 1) rather than sampled from
    /// the file (pixel i is source pixel i*2^L).
    bool averaged{ false };
    /// The image's pyramid: "none", "building", "ready" or "failed" (empty
    /// from an older backend).
    QString pyramidState;
    double pyramidProgress{ 0. };
    QByteArray data;       ///< float32 LE, row-major, width*height
};

/// One surface of an isosurface answer: the mesh at one level (issue #526).
struct BackendIsosurfaceSurface
{
    double value{ 0. };       ///< the level, in the cube's units
    int numPoints{ 0 };
    int numPolys{ 0 };
    QByteArray pointsData;    ///< float32 xyz, cube voxel coordinates
    QByteArray polysData;     ///< int32 VTK polygon connectivity
    QByteArray normalsData;   ///< int8 xyz per point, x127; empty from an older backend
};

struct BackendIsosurfaceResult
{
    bool valid{ false };
    QString error;
    /// The first (lowest) level's mesh, as before levels existed.
    int numPoints{ 0 };
    int numPolys{ 0 };
    QByteArray pointsData;
    QByteArray polysData;
    QByteArray normalsData;
    /// Every surface, ascending by level; one for a single threshold. An
    /// older backend sends none: the first-surface fields are then the only one.
    QVector<BackendIsosurfaceSurface> surfaces;
    /// Levels asked for that cut no voxels, so have no surface.
    QVector<double> skippedLevels;
    /// Sampling stride (z, y, x) of the extraction; empty or (1,1,1): the cube's own grid.
    QVector<int> stride;
    /// Why it was sampled: "size", "triangles" or both; empty from an older backend.
    QStringList sampledFor;
};

// ── HiPS (Hierarchical Progressive Survey) ────────────────────────────────────

struct BackendHiPSSurveyInfo
{
    bool valid{ false };
    QString error;
    QString surveyId;
    QString sessionId;
    QString baseUrl;
    QString title;
    QString frame;           // "equatorial", "galactic", "ecliptic"
    int maxOrder{ 9 };
    int minOrder{ 0 };
    int tileWidth{ 512 };
    QStringList tileFormats; // e.g. {"png"} or {"jpeg"}
};

struct BackendHiPSRegistryEntry
{
    QString id;
    QString title;
    QString url;
    QString category;
    QString regime;
    QString frame;
    QStringList tileFormats;
    QString kind;            // image | catalog | cube | spectral-cube | unknown
    int     maxOrder{ 0 };
};

struct BackendHiPSRegistryResult
{
    bool valid{ false };
    QString error;
    QVector<BackendHiPSRegistryEntry> surveys;
};

struct BackendHiPSTileInfo
{
    int pix{ 0 };
    int order{ 0 };
    double raCenterDeg{ 0.0 };
    double decCenterDeg{ 0.0 };
    std::array<double, 4> cornersRaDeg{};
    std::array<double, 4> cornersDecDeg{};
};

struct BackendHiPSViewResponse
{
    bool valid{ false };
    QString error;
    std::vector<BackendHiPSTileInfo> tiles;
};

// ── Milestone 2 additions ─────────────────────────────────────────────────────

struct BackendTargetResolveResult
{
    bool valid{ false };
    QString error;
    double raDeg{ 0.0 };
    double decDeg{ 0.0 };
    QString resolvedName;
    QString source;    // "sesame"
};

struct BackendHiPSCatalogueSource
{
    double raDeg{ 0.0 };
    double decDeg{ 0.0 };
};

// ── Cosmology ─────────────────────────────────────────────────────────────────

struct BackendCosmologyBatchResult
{
    bool valid{ false };
    QString error;
    QString model;
    // distancesMpc carries NaN where the backend reported null — a redshift it
    // refused (negative or non-finite). NOT 0.0: that is a real distance, and the
    // catalogue viewer already treats 0.0 as "no override".
    QVector<double> distancesMpc; // same order as the submitted redshifts
};

/// A custom ΛCDM for GET /v1/cosmology/distances (astropy LambdaCDM, Tcmb0 = 0).
struct BackendCosmologyParams
{
    double h0{ 70.0 };    ///< km/s/Mpc
    double om0{ 0.3 };
    double ode0{ 0.7 };
};

/// GET /v1/cosmology/distances: every distance and time the route computes for
/// one redshift, under Planck18 or a custom model. NaN for a field absent from
/// the answer (an older backend), never 0.
struct BackendCosmologyDistancesResult
{
    bool valid{ false };
    QString error;
    double z{ std::numeric_limits<double>::quiet_NaN() };
    double comovingMpc{ std::numeric_limits<double>::quiet_NaN() };
    double luminosityMpc{ std::numeric_limits<double>::quiet_NaN() };
    double angularDiameterMpc{ std::numeric_limits<double>::quiet_NaN() };
    double lookbackGyr{ std::numeric_limits<double>::quiet_NaN() };
    double ageGyr{ std::numeric_limits<double>::quiet_NaN() };
};

/// POST /v1/cosmology/distance: one redshift under a named preset. This route
/// is the one that gives the proper transverse scale; it has no D_A, lookback
/// time or age.
struct BackendCosmologyDistanceResult
{
    bool valid{ false };
    QString error;
    QString model;
    double z{ std::numeric_limits<double>::quiet_NaN() };
    double comovingMpc{ std::numeric_limits<double>::quiet_NaN() };
    double luminosityMpc{ std::numeric_limits<double>::quiet_NaN() };
    double kpcPerArcsec{ std::numeric_limits<double>::quiet_NaN() };
};

struct BackendHiPSCatalogueOverlayResult
{
    bool valid{ false };
    QString error;
    QVector<BackendHiPSCatalogueSource> sources;
    int totalInView{ 0 };
    bool truncated{ false };
};

struct BackendVlkbFetchResult
{
    bool valid{ false };
    QString error;
    /// Absolute path on the *backend* filesystem where the FITS file was saved.
    QString path;
};

/// Result of POST /v1/datasets/cutout with ``save_to_workspace=true``: a
/// SKAVA SODA subset computed on the node and saved into the backend's
/// Workspace Exports directory.
struct BackendSodaCutoutResult
{
    bool valid{ false };
    QString error;
    /// Absolute path on the *backend* filesystem of the saved cutout FITS.
    QString path;
    /// Comma-separated list of subsets that took effect, e.g. "pos,band".
    QString applied;
};

/// Result of the advanced 2-D product endpoints that write a FITS into the
/// backend Workspace Exports (UC 3.2 pixel math, UC 3.3 mosaic).
struct BackendProductFitsResult
{
    bool valid{ false };
    QString error;
    QString outputPath;           ///< Backend-side path of the produced FITS
    QString workspaceFilename;    ///< Basename within Workspace Exports
    int width{ 0 };
    int height{ 0 };
    double rangeMin{ 0.0 };
    double rangeMax{ 0.0 };
};

/// Result of POST /v1/products/publication_figure (UC 1.3).
struct BackendPublicationFigureResult
{
    bool valid{ false };
    QString error;
    QString outputPath;           ///< Backend-side path of the rendered PNG/PDF/SVG/EPS; empty for a preview
    QString workspaceFilename;    ///< Its name within Workspace Exports (what downloadExport() takes)
    QString format;               ///< png | pdf | svg | eps
    int width{ 0 };               ///< of the image, in pixels
    int height{ 0 };
    bool hasWcs{ false };
    QStringList notes;            ///< what was asked for and could not be drawn, and why
    int regionsDrawn{ 0 };
    QByteArray png;               ///< a preview's picture (the decoded PNG)
};

/// Answer of POST /v1/products/figure_colour_maps: the colour maps a publication
/// figure can set, each with whether it is the viewer's own table or only a close
/// matplotlib map, and matplotlib's own maps to offer after them.
struct BackendFigureColourMaps
{
    struct Map
    {
        QString name;             ///< as the viewer's registry spells it
        bool exact{ true };       ///< false: drawn with @ref drawnAs, close but not the same
        QString drawnAs;          ///< the matplotlib map used
    };
    bool valid{ false };          ///< false: the backend could not answer (an older one, a timeout)
    QList<Map> maps;
    QStringList extra;
};

/// Result of POST /v1/products/image_quality (UC 4.2). ``metrics`` carries the
/// raw metric map (blanked_fraction, dynamic_range, striping_metric, flags, …).
struct BackendImageQualityResult
{
    bool valid{ false };
    QString error;
    QVariantMap metrics;
};

/// Answer of POST /v1/products/lte_co (issue #416), kept as JSON: the dialog
/// reads it through app/LteCoRequest.h, where the unit tests can reach it.
struct BackendLteCoResult
{
    bool valid{ false };
    QString error;
    QJsonObject payload;
};

// ── S-02: Line-width maps ─────────────────────────────────────────────────────

struct BackendLinewidthResult
{
    bool valid{ false };
    QString error;
    int width{ 0 };
    int height{ 0 };
    QString fwhmUnit;
    QString ewUnit;
    /// What the map is and why pixels are blank: the count of each reason, and the
    /// caveats of the method (the fast path without a mask is biased), joined by " | ".
    QString notes;
    QString bunit;
    double fwhmRangeMin{ 0. };
    double fwhmRangeMax{ 0. };
    double ewRangeMin{ 0. };
    double ewRangeMax{ 0. };
    /// Two back-to-back binary frames: [FWHM frame][EW frame].
    /// Each frame: 12-byte big-endian header + float32 LE body.
    QByteArray binaryPayload;
    /// The user cancelled the task (nothing was computed for them): no error to report.
    bool cancelled{ false };
};

// ── Full-cube statistics (computed out-of-core on the full-res cube) ───────────

struct BackendCubeStatsResult
{
    bool valid{ false };
    QString error;
    long validCount{ 0 };
    long blankedCount{ 0 };
    double min{ 0. };
    double max{ 0. };
    double mean{ 0. };
    double median{ 0. };
    double std{ 0. };
    double rms{ 0. };
    double sum{ 0. };
    bool medianExact{ false };
    QString bunit;
    /// Counts of a sample of the values in equal bins over min..max (the
    /// colour map editor of a view drawn only on the backend plots them);
    /// empty from an older backend, or when every value is the same.
    std::vector<double> histogramCounts;
    /// What those counts span, and the 1st percentile of the positive values of
    /// the sample (0: none), in the displayed units like min, max and the rest
    /// above (a simulation's physical units, #524; a brightness unit, #582): the
    /// 3-D view, drawn on the backend or here, holds all its numbers in them.
    double histogramMin{ 0. };
    double histogramMax{ 0. };
    double histogramPositiveP1{ 0. };
};

// ── Scientific copilot (R-22) ─────────────────────────────────────────────────

struct BackendAssistantToolCall
{
    QString name;
    QString argumentsJson;   // compact JSON of the arguments
    QString resultJson;      // compact JSON of the result (or empty)
    QString error;           // non-empty if the tool call failed
};

struct BackendAssistantResult
{
    bool valid{ false };
    QString error;
    QString answer;
    QString provider;             // "null" / "anthropic" / …
    bool configured{ false };     // whether an LLM provider is wired
    bool toolCallsRecorded{ false };  // ≥1 tool call traced (NOT a grounding guarantee)
    QString reproducibilityScript;
    QList<BackendAssistantToolCall> toolCalls;
    // Visualisation directives the copilot asked for (from ACTION: tools). Each
    // object carries a "type" (set_colormap / set_threshold / goto_channel / …)
    // plus its parameters; the active viewer applies them in order (reversible).
    QList<QJsonObject> actions;
};

struct BackendAssistantConfigResult
{
    bool valid{ false };
    QString error;
    bool configured{ false };
    QString provider;             // active provider after the change
    QString problem;              // why the copilot cannot answer; "" if none is known
    QString model;                // model in use, incl. one the backend picked; "" = not known
};

/// GET /v1/assistant/status: the provider active for this session.
struct BackendAssistantStatusResult
{
    bool valid{ false };
    QString error;
    bool configured{ false };
    QString provider;
    /// Why the copilot cannot answer, when the backend knows: a refused
    /// VISIVO_LLM_BASE_URL, or a self-hosted server with no or several models.
    /// "" otherwise, and always "" from a backend older than the field.
    QString problem;
    QString model;                // model in use, incl. one the backend picked; "" = not known
};

// ── S-03: Baseline subtraction ────────────────────────────────────────────────

struct BackendBaselineResult
{
    bool valid{ false };
    QString error;
    QString newDatasetId;
    int width{ 0 };
    int height{ 0 };
    int depth{ 0 };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    int polyOrder{ 0 };
    int fitChannels{ 0 };
    QString outputPath;
    double rmsBefore{ 0. };  ///< RMS of the original cube over the fit channels
    double rmsAfter{ 0. };   ///< RMS of the baseline-subtracted cube
    QString method;          ///< "polynomial" or "median"
    /// Non-fatal caveats about a fit that SUCCEEDED — chiefly a polynomial
    /// extrapolated far beyond the line-free channels, whose far end is
    /// unconstrained and can carry a large false signal. Empty when there is
    /// nothing to say. Shown to the user, never swallowed.
    QString warning;
};

// ── Sub-cube extraction (crop ROI → new FITS dataset) ─────────────────────────

struct BackendSaveSubregionResult
{
    bool valid{ false };
    QString error;
    /// ID of the newly registered dataset on the backend session — open it
    /// directly with the dataset_id-aware open flow.
    QString newDatasetId;
    /// On-disk path of the saved FITS in the backend's Workspace Exports dir.
    QString outputPath;
    /// Basename of the artefact within the Workspace Exports dir, used for
    /// the list / delete / download endpoints.
    QString workspaceFilename;
    int width { 0 };
    int height{ 0 };
    int depth { 0 };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
};

// ── Kinematic fit of a selection (/v1/cube/kinematic_fit_bin) ────────────────

struct BackendKinematicRing
{
    double r{ 0. }, pa{ 0. }, incl{ 0. }, vrot{ 0. };
    int nPix{ 0 };
};

struct BackendKinematicResidual
{
    bool valid{ false };
    int nPix{ 0 };
    double median{ 0. }, p90{ 0. }, withinChannel{ 0. };   ///< km/s; fraction within one channel
};

/// Measures, geometry, flat and per-ring tilted-ring fit of a selection, on the
/// raw cube under the lasso's mask. Velocities are km/s (optical cz for a
/// frequency axis — the convention the kinematic model uses too). A measure the
/// backend could not make is NaN.
struct BackendKinematicFitResult
{
    bool valid{ false };
    QString error;
    int width{ 0 }, height{ 0 };
    QString velocityUnit, velocityConvention;
    double sigma{ 0. };
    QString sigmaSource;
    double beamAreaPx{ 0. };
    double flux{ 0. };   ///< Jy km/s when fluxIsJy, else (BUNIT × km/s) summed
    bool fluxIsJy{ false };
    double w20{ 0. }, w50{ 0. }, vsysW20{ 0. };
    int nVelocityField{ 0 };
    double x0{ 0. }, y0{ 0. }, paMorph{ 0. }, axisRatio{ 0. }, incl{ 0. }, rmax{ 0. };
    double pa{ 0. }, vsys{ 0. }, vrot{ 0. }, vrotSini{ 0. }, fitRms{ 0. };
    QVector<BackendKinematicRing> rings;
    double lineSigma{ 0. }, channelWidth{ 0. };
    BackendKinematicResidual residualFlat, residualWarp;
    QVector<double> spectrum, spectrumVelocity;
    QByteArray velocityField, modelFlat, modelWarp;   ///< float32 width × height, NaN = no data
};

/// Residual of a given model (fitted or edited) against a selection's velocity
/// field (/v1/cube/kinematic_residual_bin).
struct BackendKinematicResidualResult
{
    bool valid{ false };
    QString error;
    int width{ 0 }, height{ 0 };
    double sigma{ 0. };
    QString sigmaSource, velocityConvention;
    BackendKinematicResidual residual;
    QByteArray model, velocityField;   ///< float32 width × height, NaN = no data
};

// ── Dynamic-spectrum / beamformed analysis ───────────────────────────────────

struct BackendDynspecDedisperseResult
{
    bool valid{ false };
    QString error;
    QString newDatasetId;
    QString outputPath;
    QString workspaceFilename;
    int width{ 0 };
    int height{ 0 };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    double dmPcCm3{ 0. };
    double refFreqMhz{ 0. };
    int maxShiftSamples{ 0 };
};

struct BackendDynspecPulseProfileResult
{
    bool valid{ false };
    QString error;
    QVector<double> phase;     ///< Centre of each phase bin (0…1)
    QVector<double> profile;   ///< Mean intensity per phase bin
    QVector<int>    counts;    ///< Sample count per bin (NaN bins have count=0)
    double peak{ 0. };
    double sigmaMad{ 0. };
    double snrPeak{ 0. };
    double periodS{ 0. };
    double dmPcCm3{ 0. };
    int nBins{ 0 };
    int nSamples{ 0 };
};

struct BackendDynspecRfiMaskResult
{
    bool valid{ false };
    QString error;
    QString newDatasetId;
    QString outputPath;
    QString workspaceFilename;
    int width{ 0 };
    int height{ 0 };
    double flaggedFraction{ 0. };
    double nSigma{ 0. };
    QString axis;  ///< 'channel' or 'time'
};

// ── Single-channel 2-D FITS export from a cube ───────────────────────────────

struct BackendSaveChannel2dResult
{
    bool valid{ false };
    QString error;
    /// ID of the newly registered 2-D image dataset on the backend session.
    QString newDatasetId;
    /// On-disk path of the saved 2-D FITS in the Workspace Exports dir.
    QString outputPath;
    /// Basename of the artefact within the Workspace Exports dir.
    QString workspaceFilename;
    int width{ 0 };
    int height{ 0 };
    int channel{ 0 };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
};

// ── Moment map → standalone FITS export ──────────────────────────────────────

struct BackendSaveMomentFitsResult
{
    bool valid{ false };
    QString error;
    /// On-disk path of the 2-D moment FITS in the backend's Workspace Exports dir.
    QString outputPath;
    /// Basename within the Workspace Exports dir.
    QString workspaceFilename;
    int width { 0 };
    int height{ 0 };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    QString bunit;        ///< Moment unit copied into BUNIT
    QString momentUnit;   ///< Same value as bunit, kept for symmetry with /moment
    /// The user stopped the export (not a failure: report it quietly).
    bool cancelled{ false };
};

// ── VLKB catalogue queries (TAP) ─────────────────────────────────────────────

struct BackendVlkbPreset
{
    QString id;
    QString label;
    QString table;
};

struct BackendVlkbPresetsResult
{
    bool valid{ false };
    QString error;
    QList<BackendVlkbPreset> presets;
    QStringList bands;
    QString serviceUrl;
};

struct BackendVlkbTapResult
{
    bool valid{ false };
    QString error;
    QString url;
    /// The ADQL actually run — a preset is built on the backend, so this is how
    /// the user sees what it asked for.
    QString query;
    QStringList columns;
    QList<QStringList> rows;
    int totalRows{ 0 };
    bool truncated{ false };
    QString outputPath;
    QString workspaceFilename;
    /// The service stopped at the requested row limit, so there may be more.
    bool hitRowLimit{ false };
};

// ── hips2fits and cone search ────────────────────────────────────────────────

struct BackendHips2FitsResult
{
    bool valid{ false };
    QString error;
    QString outputPath;
    QString workspaceFilename;
    qint64 bytes{ 0 };
    bool isFits{ false };
    /// The request as sent, so what was asked for is reproducible outside the app.
    QString url;
};

struct BackendHips2FitsOptions
{
    bool valid{ false };
    QString error;
    QStringList surveys;
    QStringList projections;
    QStringList stretches;
    QString endpoint;
};

struct BackendConeSearchResult
{
    bool valid{ false };
    QString error;
    QString url;
    QStringList columns;
    QList<QStringList> rows;
    int totalRows{ 0 };
    bool truncated{ false };
    /// The whole result saved as CSV, ready to open as a catalogue.
    QString outputPath;
    QString workspaceFilename;
    QString raColumn;
    QString decColumn;
};

struct BackendConeSearchService
{
    QString name;
    QString url;
};

// ── FITS header editing ──────────────────────────────────────────────────────

struct BackendHeaderCardEdit
{
    QString key;
    QString value;
    /// Only sent when `commentProvided` is true. An empty comment that IS sent
    /// means "clear this card's comment"; not sending it means "leave it as it
    /// is". Without the distinction, editing a value would wipe a comment the
    /// user never touched.
    QString comment;
    bool commentProvided{ false };
};

struct BackendHeaderPatchResult
{
    bool valid{ false };
    QString error;
    QString outputPath;
    QString workspaceFilename;
    /// One line per edit, naming the old value as well as the new.
    QStringList changes;
    /// "celestial" | "degraded" | "none" | "unknown" — what the edited header
    /// now amounts to. The legacy reported success either way.
    QString wcsStatus;
    QString wcsMessage;
    bool wcsCelestial{ false };
};

// ── Filter FITS: smooth and/or regrid a file into the workspace ──────────────

struct BackendFilterFitsResult
{
    bool valid{ false };
    QString error;
    /// On-disk path of the new FITS in the backend's Workspace Exports dir.
    QString outputPath;
    QString workspaceFilename;
    int width{ 0 };
    int height{ 0 };
    int depth{ 1 };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    QString bunit;
    /// "mean" or "sum" — how each block was combined, decided from BUNIT when
    /// the request asked for "auto".
    QString combine;
    double smoothFwhmPixels{ 0. };
    double smoothFwhmArcsec{ 0. };
    int regridFactor{ 1 };
    /// 1.0 unless the beam grew under a per-beam unit, in which case the pixels
    /// were scaled with it so the integrated flux is unchanged.
    double fluxScale{ 1. };
    /// The unit is per beam, the map was smoothed, and the header carries no
    /// beam — the values could not be rescaled and are no longer comparable.
    bool beamMissing{ false };
};

// ── Workspace Exports listing ────────────────────────────────────────────────

struct BackendWorkspaceExportEntry
{
    QString filename;       ///< basename relative to the workspace dir
    qint64  size{ 0 };      ///< bytes
    QString modifiedTime;   ///< ISO-8601 UTC timestamp
    QString absolutePath;   ///< on-disk path (diagnostic)
};

struct BackendWorkspaceExportsList
{
    bool valid{ false };
    QString error;
    QString workspaceDir;
    QVector<BackendWorkspaceExportEntry> entries;
};

struct BackendWorkspaceDeleteResult
{
    bool valid{ false };
    QString error;
    QString deletedFilename;
    QString writtenUnit;   ///< copy_dataset: BUNIT of the copy
};

// ── S-04: Spectral stacking ───────────────────────────────────────────────────

struct BackendStackResult
{
    bool valid{ false };
    QString error;
    /// Stacked 1-D spectrum: rows=1, cols=n_chan.
    BinaryArrayResult spectrum;
    QString method;
    int nCubes{ 0 };
    /// The spectral axis and brightness unit of the first cube sent (the reference), one axis
    /// value per channel, so the spectrum can be drawn like a probe spectrum of that cube.
    QVector<double> spectralAxis;
    QString spectralUnit;
    QString spectralType;
    QString bunit;
    /// What the backend says of this stack (another beam; spectral axes that differ, in which
    /// case the axis above is the channel number). Empty when nothing.
    QString note;
};

/// The cube a stack to a cube made (POST /v1/tasks/stack_cube): a file in Workspace Exports,
/// registered as a dataset of the session.
struct BackendStackCubeResult
{
    bool valid{ false };
    QString error;
    /// The user stopped the run (not a failure: reported quietly).
    bool cancelled{ false };
    QString newDatasetId;
    QString outputPath;
    QString workspaceFilename;
    int width{ 0 };
    int height{ 0 };
    int depth{ 0 };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    QString method;
    int nCubes{ 0 };
    QVector<double> weights;   ///< the weights a weighted mean used, one per cube
    QString note;              ///< a caveat (cubes of another beam), also in the file's HISTORY
};

// ── S-05: SoFiA-2 source finding ──────────────────────────────────────────────

struct BackendSourceFindSource
{
    QVariantMap fields;   // all SoFiA catalogue columns as key→QVariant
};

struct BackendSourceFindResult
{
    bool valid{ false };
    QString error;
    int nSources{ 0 };
    QVector<BackendSourceFindSource> sources;
    /// Backend-side path of the SoFiA binary mask cube, when written. The
    /// desktop opens this as a 3D isosurface overlay on the HI cube.
    QString maskPath;
};

/// One channel of a spectrum extracted node-side (pixel probe or aperture).
struct BackendSpectrumResult
{
    bool valid{ false };
    QString error;
    QVector<double> spectralAxis;   ///< world values along the spectral axis
    QVector<double> values;         ///< flux per channel (NaN where blanked)
    QString spectralUnit;           ///< e.g. "Hz", "m", "pix"
    QString spectralType;           ///< CTYPE3, e.g. "FREQ", "VRAD"
    /// Pixels averaged (aperture or region): 0 when the answer does not say.
    qint64 nPix{ 0 };
};

/// The spectral axis in another quantity / frame (POST /v1/spectral/axis, #496).
struct BackendSpectralAxisResult
{
    bool valid{ false };
    QString error;
    QVector<double> values;   ///< one per channel
    QString unit;             ///< "Hz", "km/s", or the file's unit
    QString ctype;            ///< FREQ, VRAD, VOPT, or the file's
    QString frame;            ///< the frame the values are in (SPECSYS name)
    QString nativeFrame;      ///< the file's SPECSYS, empty when it has none
    double restFreqHz{ 0.0 };
    double headerRestFreqHz{ 0.0 };
    QString note;
    /// What this axis can be shown in (m/s and km/s, or Hz to GHz), empty when
    /// it is neither a velocity nor a frequency (issue #582).
    QStringList unitOptions;
};

// ── A-01: Aperture photometry ─────────────────────────────────────────────────

struct BackendAperturePhotometryResult
{
    bool valid{ false };
    QString error;
    /// NaN when the backend reports the value as unavailable (null): flux_jy /
    /// flux_err_jy need per-beam data with a known beam, the raw sum is
    /// unavailable when the aperture covers blanked pixels, and the error is
    /// unavailable when no background annulus was requested. Test with
    /// std::isnan before displaying — 0.0 would read as a measured zero.
    double fluxJy{ std::numeric_limits<double>::quiet_NaN() };
    double fluxErrJy{ std::numeric_limits<double>::quiet_NaN() };
    /// Raw background-subtracted sum in @ref fluxUnit (always in the data's own
    /// BUNIT·pixel, never relabelled Jy), and its uncertainty. NaN as above.
    double flux{ std::numeric_limits<double>::quiet_NaN() };
    double fluxErr{ std::numeric_limits<double>::quiet_NaN() };
    QString fluxUnit;
    double backgroundJyPerPix{ 0. };
    int nPixAperture{ 0 };
    /// Fractional pixel overlap area actually used for the background
    /// subtraction; @ref nPixAperture is its truncated whole-pixel count.
    double apertureAreaPix{ 0. };
    int channel{ -1 };          // -1 means "not set"
    double pixX{ 0. };
    double pixY{ 0. };
    double pixelScaleArcsec{ 0. };
};

// ── SED fitting (greybody + VLKB theoretical models) ──────────────────────────

/// One photometric point sent to the backend for a SED fit.
struct BackendSedPoint
{
    double wavelengthUm{ 0. };
    double fluxJy{ 0. };
    /// 0 when the catalogue gives no error. The backend then falls back to a
    /// Poisson-like χ² and says in its warnings that the interval is not a
    /// confidence interval.
    double errorJy{ 0. };
    bool upperLimit{ false };
};

/// What to fit and over which grid. Every range is [min, max, steps]; a range
/// with one step holds that parameter fixed at its minimum.
struct BackendSedFitRequest
{
    /// "thin", "thick" or "both".
    QString model{ QStringLiteral("thin") };
    QVector<BackendSedPoint> points;
    double distancePc{ 1000. };
    double kappaRef{ 0.1 };          ///< cm² g⁻¹ at @ref lambdaRefUm
    double lambdaRefUm{ 300. };
    bool colourCorrection{ true };   ///< PACS 70/100/160 colour corrections
    QVector<double> massRange;       ///< thin
    QVector<double> tempRange;
    QVector<double> betaRange;
    double sizeArcsec{ 0. };         ///< thick: the measured source size
    QVector<double> lambda0Range;
    QVector<double> scaleRange;
    QString sourceLabel;
};

/// One fitted model. @ref parameters and @ref uncertainties are keyed by the
/// backend's own names (mass_msun, temperature_k, beta, lambda0_um,
/// size_arcsec, luminosity_lsun, l_over_m).
struct BackendSedFit
{
    QString model;
    QMap<QString, double> parameters;
    QMap<QString, double> uncertainties;
    /// Parameters whose Δχ² = 1 interval ran off the end of the searched range:
    /// their uncertainty is a lower bound, not an interval.
    QStringList unbounded;
    /// Parameters whose best value sits on the edge of the search range.
    QStringList atBoundary;
    /// Parameters whose best value sits on an end of the range the user typed
    /// (the fit never leaves that range): widen it, or the data want more.
    QStringList atRangeEdge;
    /// One sentence for that wall and one for a fit the data reject, worded by
    /// the backend (also among @ref warnings); empty when there is none.
    QString rangeEdgeNote;
    QString poorFitNote;
    /// Whether χ² is a statistic: false when no flux errors were given.
    bool chi2IsStatistical{ false };
    /// P(χ² this large | dof); NaN when it is not defined.
    double chi2PValue{ std::numeric_limits<double>::quiet_NaN() };
    /// The distance the fit used (the backend assumes 1000 pc, and says so, when
    /// a caller sends none).
    double distancePc{ 0. };
    QStringList warnings;
    double chi2{ 0. };
    /// NaN when @ref dof is not positive: an under-determined fit has no
    /// reduced χ². Test with std::isnan before displaying or ranking on it.
    double chi2Reduced{ std::numeric_limits<double>::quiet_NaN() };
    /// N detections − N free parameters. Can be zero or negative.
    int dof{ 0 };
    int iterations{ 0 };
    bool converged{ false };
    double luminosityLsun{ 0. };
    int bandsUsed{ 0 };
    int bandsUpperLimit{ 0 };
    /// The model SED, densely sampled (5–2000 µm).
    QVector<double> modelWavelengthUm;
    QVector<double> modelFluxJy;
    /// The model evaluated at the input bands, in the order they were sent.
    QVector<double> bandWavelengthUm;
    QVector<double> fittedFluxJy;
};

struct BackendSedFitResult
{
    bool valid{ false };
    QString error;
    QVector<BackendSedFit> fits;
    /// Name of the model with the lower reduced χ² ("thin" or "thick").
    QString best;
};

/// One pre-computed theoretical model returned by the VLKB model service.
struct BackendSedModel
{
    /// Every physical column the service returned (clump_mass, dust_temp,
    /// bolometric_luminosity, chi2, …), by name.
    QMap<QString, QVariant> fields;
    double chi2{ 0. };
    QVector<double> wavelengthUm;
    QVector<double> fluxJy;
};

struct BackendSedModelsResult
{
    bool valid{ false };
    QString error;
    /// Column names in the service's own order, for the results table.
    QStringList columns;
    QVector<BackendSedModel> models;   ///< sorted by χ², best first
    int totalModels{ 0 };
    int skippedModels{ 0 };
    bool truncated{ false };
};

/// Fit ranges and constants the backend suggests, so the dialog does not carry
/// a second copy of the same numbers.
struct BackendSedDefaults
{
    bool valid{ false };
    QString error;
    QVector<double> massRange;
    QVector<double> tempRange;
    QVector<double> betaRange;
    QVector<double> lambda0Range;
    QVector<double> scaleRange;
    double kappaRef{ 0.1 };
    double lambdaRefUm{ 300. };
    QString modelsServiceUrl;
};

// ── VLKB multi-cutout (asynchronous batch) ───────────────────────────────────

/// One dataset of a batch request: what to cut, and where.
struct BackendMcutoutItem
{
    QString id;      ///< the archive's obs_publisher_did
    QString pos;     ///< "CIRCLE l b r" or "RANGE l1 l2 b1 b2"
    // Client-side only, never sent to the archive: how to open the result.
    QString type;    ///< "image" or "cube"; empty if unknown
    QString group;   ///< what the cutout belongs to (a source), for stacking layers
};

struct BackendMcutoutSubmitResult
{
    bool valid{ false };
    QString error;
    QString jobId;
    QString phase;
    int count{ 0 };
};

struct BackendMcutoutPhaseResult
{
    bool valid{ false };
    QString error;
    QString phase;
    /// The job has stopped, one way or another: COMPLETED, ABORTED or ERROR.
    bool terminal{ false };
};

/// What became of one dataset of the batch.
struct BackendMcutoutOutcome
{
    int index{ -1 };
    bool ok{ false };
    QString filename;
    /// Whatever the archive said about a failure — the only clue to why one
    /// dataset of twenty came back empty.
    QString detail;
};

struct BackendMcutoutReportResult
{
    bool valid{ false };
    QString error;
    QVector<BackendMcutoutOutcome> results;
};

struct BackendMcutoutFetchResult
{
    bool valid{ false };
    QString error;
    QString archivePath;      ///< the .tar.gz, on the BACKEND (removed once unpacked)
    QString directory;        ///< where the cutouts were unpacked, on the BACKEND
    QStringList files;        ///< the cutouts extracted from it (FITS only)
    qint64 bytes{ 0 };
};

// ── Simulation snapshots (AREPO) ──────────────────────────────────────────────

/// One node of a snapshot's HDF5 tree.
struct BackendArepoNode
{
    QString name;
    QString kind;                ///< "group" | "dataset"
    QVector<int> shape;          ///< dataset dimensions; empty for a group
    QString dtype;
    /// The node's HDF5 attributes, already reduced to displayable values.
    QList<QPair<QString, QString>> attributes;
    QVector<BackendArepoNode> children;
};

struct BackendArepoInspectResult
{
    bool valid{ false };
    QString error;
    QString path;
    BackendArepoNode tree;
    /// Side of the simulation box in kpc. NaN when the snapshot does not say.
    double boxSizeKpc{ std::numeric_limits<double>::quiet_NaN() };
    double unitLengthCm{ std::numeric_limits<double>::quiet_NaN() };
    /// Particle type ("PartType0"…) → the datasets it carries.
    QMap<QString, QStringList> particleTypes;
    /// Whether this backend can actually run an extraction (yt installed).
    bool ytAvailable{ false };
};

/// What an extraction would produce, worked out before anything is allocated.
struct BackendArepoPlan
{
    bool valid{ false };
    QString error;
    QVector<int> shape;
    QVector<double> cellSizePc;
    /// What was asked for…
    QVector<double> windowKpc;
    /// …and what will actually be extracted: the cell size is fixed by the
    /// level, so the window is rounded to a whole number of cells.
    QVector<double> extentKpc;
    QVector<double> offsetKpc;
    QVector<double> domainWidthKpc;
    int level{ 0 };
    qint64 cells{ 0 };
    qint64 bytesEstimate{ 0 };
};

struct BackendArepoCube
{
    QString field;
    QString particle;
    QString path;      ///< on the BACKEND's filesystem
    QString bunit;
    QVector<int> shape;
};

struct BackendArepoExtractResult
{
    bool valid{ false };
    QString error;
    BackendArepoPlan plan;
    QVector<BackendArepoCube> outputs;
};

// ── A-02: 2-D Gaussian source fitting ────────────────────────────────────────

struct BackendGaussFit2DResult
{
    bool valid{ false };
    QString error;
    double peakJyBeam{ 0. };
    double integratedFluxJy{ 0. };
    double majorArcsec{ 0. };
    double minorArcsec{ 0. };
    double paDeg{ 0. };
    double deconvolvedMajorArcsec{ std::numeric_limits<double>::quiet_NaN() };
    double deconvolvedMinorArcsec{ std::numeric_limits<double>::quiet_NaN() };
    double deconvolvedPaDeg{ std::numeric_limits<double>::quiet_NaN() };
    double fitRms{ 0. };
    double centerPixX{ 0. };
    double centerPixY{ 0. };
    double background{ 0. };
};

// ── A-03: WCS reprojection ────────────────────────────────────────────────────

struct BackendReprojectResult
{
    bool valid{ false };
    QString error;
    QString newDatasetId;
    int width{ 0 };
    int height{ 0 };
    double rangeMin{ 0. };
    double rangeMax{ 0. };
    /// Share of the target grid the source covers (0: no sky in common). -1
    /// when the backend did not say (an older one).
    double finiteFraction{ -1. };
    /// Share of the source's pixels that were blank, and how the resampling
    /// treated them (they carry no weight). -1 / empty from an older backend.
    double blankFraction{ -1. };
    QString blankNote;
    /// Planes the source file holds (only the first is reprojected); 0 when the
    /// backend did not say.
    int sourcePlanes{ 0 };
    QString bunit;
    QString outputPath;
    int order{ 1 };
};

// ── A-04: Catalogue cross-match ───────────────────────────────────────────────

struct BackendCrossmatchSource
{
    double raDeg{ 0. };
    double decDeg{ 0. };
    QString name;
    QString catalogueId;
    double separationArcsec{ 0. };
    /// The catalogue's other columns of this source, as (label, text) in the order of
    /// BackendCrossmatchResult::extraFields. Empty text where the catalogue has no value.
    QList<QPair<QString, QString>> extra;
};

struct BackendCrossmatchResult
{
    bool valid{ false };
    QString error;
    int nSources{ 0 };
    bool truncated{ false };
    double centreRaDeg{ 0. };
    double centreDecDeg{ 0. };
    double searchRadiusDeg{ 0. };
    /// Labels of the catalogue's own columns ("Jmag [mag]"); empty from an older backend.
    QStringList extraFields;
    QVector<BackendCrossmatchSource> sources;
};

// ── P-01: Stokes plane extraction ────────────────────────────────────────────

/// Dataset ids of the files that hold the Stokes planes a dataset lacks.
///
/// MeerKAT (MGCLS), ASKAP/POSSUM and anything produced by Obit MFImage publish
/// one FITS per Stokes plane, each with a degenerate STOKES axis, so the
/// dataset the user opened typically carries only I. The viewer opens the
/// sibling files as datasets of their own and names them here; an empty id
/// means "not loaded".
struct BackendStokesCompanionIds
{
    QString i, q, u, v;

    bool isEmpty() const { return i.isEmpty() && q.isEmpty() && u.isEmpty() && v.isEmpty(); }
};

struct BackendStokesPlaneResult
{
    bool valid{ false };
    QString error;
    QString plane;      ///< "I", "Q", "U", or "V"
    int channel{ 0 };
    int width{ 0 };
    int height{ 0 };
    float rangeMin{ 0.f };
    float rangeMax{ 0.f };
    QByteArray data;    ///< float32 LE, width × height, from binary endpoint
};

// ── P-02: Polarised intensity and position angle ──────────────────────────────

struct BackendPolarisationPiResult
{
    bool valid{ false };
    QString error;
    int width{ 0 };
    int height{ 0 };
    int channel{ 0 };
    double sigmaQu2{ 0. };         ///< variance estimate σ²_QU used for bias correction
    float piRangeMin{ 0.f };
    float piRangeMax{ 0.f };
    float paRangeMin{ 0.f };
    float paRangeMax{ 0.f };
    QString piDatasetId;
    QString paDatasetId;
    QByteArray piData;             ///< float32 LE PI map (from /binary endpoint)
    QByteArray paData;             ///< float32 LE PA map (from /binary endpoint)
};

/// JSON arrays of numbers as vectors, the way every backend payload carries them.
namespace BackendJson {
inline QVector<double> toDoubleVector(const QJsonArray &array)
{
    QVector<double> out;
    out.reserve(array.size());
    for (const QJsonValue &value : array)
        out.append(value.toDouble());
    return out;
}
inline QVector<int> toIntVector(const QJsonArray &array)
{
    QVector<int> out;
    out.reserve(array.size());
    for (const QJsonValue &value : array)
        out.append(value.toInt());
    return out;
}
} // namespace BackendJson

// ── P-03: Rotation Measure synthesis ─────────────────────────────────────────

struct BackendRmSynthesisResult
{
    bool valid{ false };
    QString error;
    int nPhi{ 0 };
    int nFreq{ 0 };               ///< sub-bands actually transformed
    QVector<int> droppedPlanes;   ///< file planes left out because they carry no data
    QVector<double> droppedFreqHz; ///< their frequencies, for the product record
    int width{ 0 };
    int height{ 0 };
    double phiMin{ 0. };
    double phiMax{ 0. };
    double dPhi{ 0. };
    QVector<double> phiGrid;      ///< φ sample points in rad/m²
    QVector<double> rmsf;         ///< RM spread function |R(φ)|
    float rangeMin{ 0.f };
    float rangeMax{ 0.f };
    QByteArray fdfData;           ///< float32 LE FDF cube (nPhi*height rows × width cols)
    /// Peak mode only: the φ of the |F(φ)| maximum per pixel — the RM map.
    /// Empty in cube mode, where fdfData holds the whole dispersion cube.
    QByteArray phiPeakData;
    float phiPeakMin{ 0.f };
    float phiPeakMax{ 0.f };
    /// Peak mode: 1.4826·MAD of the measured peak |F| — the noise a significance
    /// cut on the Faraday depth is counted in. NaN when the backend has none.
    double peakSigma{ std::numeric_limits<double>::quiet_NaN() };
    bool peakMode{ false };
};

// ── C-01: Angular power spectrum ─────────────────────────────────────────────

struct BackendAngularPowerResult
{
    bool valid{ false };
    QString error;
    int channel{ 0 };
    int width{ 0 };
    int height{ 0 };
    int nBins{ 0 };
    QVector<double> kBins;        ///< wavenumber bin centres (pixel⁻¹)
    QVector<double> power;        ///< mean power per bin (counts²), = cl
    /// Angular multipole per bin, 2π k / θ_pix — or k again when the map has no
    /// celestial pixel scale (ellIsAngular false).
    QVector<double> ell;
    /// Standard error per bin, corrected for the window's mode coupling; NaN
    /// where the backend sent null (fewer than 3 modes).
    QVector<double> clErr;
    QVector<int> nModes;          ///< unique Fourier modes per bin
    bool ellIsAngular{ false };
    double pixelScaleArcsec{ std::numeric_limits<double>::quiet_NaN() };
    double modeCoupling{ std::numeric_limits<double>::quiet_NaN() };
    bool calibrated{ false };     ///< always false today: a relative spectrum
    QString note;                 ///< the backend's own caveat, shown with the plot
    QString kUnit;
    QString powerUnit;
};

// ── C-03: Skeleton / void detection ──────────────────────────────────────────

/// The body of POST /v1/analysis/skeleton/{id}, under the route's own names
/// (SkeletonRequest in backend/app/routers/analysis.py).
struct BackendSkeletonRequest
{
    int channel{ 0 };
    bool thresholdAuto{ true };   ///< true: null, the server uses the map's mean
    double threshold{ 0.0 };
    QString mode{ QStringLiteral("skeleton") };   ///< "skeleton" or "void"
    double smoothSigmaPix{ 0.0 };                 ///< 0 = no pre-smoothing
    bool prune{ false };                          ///< false: persistence_threshold null
    double persistenceThreshold{ 0.0 };
};

struct BackendSkeletonResult
{
    bool valid{ false };
    QString error;
    QString install;              ///< non-empty when scikit-image is absent
    QString feature;
    int channel{ 0 };
    int width{ 0 };
    int height{ 0 };
    /// The threshold actually applied: the server's mean when none was sent.
    double threshold{ 0. };
    QString mode;                 ///< "skeleton" or "void"
    double smoothSigmaPix{ 0. };
    int nSkeletonPixels{ 0 };
    int nEndpoints{ 0 };          ///< filament ends (degree-1 skeleton pixels)
    float rangeMin{ 0.f };
    float rangeMax{ 0.f };
    QByteArray data;              ///< float32 LE 0/255 mask, height × width, row 0 first
};

// ── R-01: CARTA script export — RETIRED (feature removed). ────────────────────

// ── R-02: PROV-JSON provenance ────────────────────────────────────────────────

struct BackendProvJsonResult
{
    bool valid{ false };
    QString error;
    QJsonObject prov;             ///< Raw W3C PROV-JSON document
};

// ── R-03: Parameter snapshots ─────────────────────────────────────────────────

struct BackendSnapshotEntry
{
    QString operation;
    QString datasetId;
    QString timestamp;
    QVariantMap params;
};

struct BackendSnapshotListResult
{
    bool valid{ false };
    QString error;
    int nEntries{ 0 };
    QVector<BackendSnapshotEntry> history;
};

// ── Region interchange (CRTF / DS9) ───────────────────────────────────────────

struct BackendRegionParseResult
{
    bool valid{ false };
    QString error;
    QString format;               ///< detected/used format: "crtf" | "ds9"
    /// Canonical region dicts as returned by the backend (shape/frame/center/…).
    /// Kept as raw JSON so the viewer can map them onto its overlay model.
    QJsonArray regions;
    /// Every statement that did not become a region: {line, text, reason}
    /// (issue #342), at most the backend's cap; `skipped` counts them all.
    QJsonArray diagnostics;
    int skipped{ 0 };
    bool diagnosticsTruncated{ false };
};

struct BackendRegionExportResult
{
    bool valid{ false };
    QString error;
    QString text;                 ///< serialized CRTF / DS9 region file content
};

struct BackendRegionConvertResult
{
    bool valid{ false };
    QString error;                ///< the backend's reason (FastAPI detail) when not valid
    QString frame;                ///< the frame the regions are now in
    QString nativeFrame;          ///< the dataset's sky frame; empty without a celestial WCS
    QJsonArray regions;
};

struct BackendRegionStatsResult
{
    bool valid{ false };
    QString error;
    qint64 totalCount{ 0 };
    qint64 validCount{ 0 };
    qint64 blankedCount{ 0 };
    double mean{ 0.0 };
    double rms{ 0.0 };
    double sum{ 0.0 };
    double minValue{ 0.0 };
    double maxValue{ 0.0 };
    double median{ 0.0 };
    double madSigma{ 0.0 };
    bool hasFlux{ false };
    double fluxJy{ 0.0 };         ///< valid only when hasFlux (Jy/beam + beam)
    QString bunit;
    /// Standard deviation (the backend's "stddev"; "rms", read into `rms` above,
    /// is the same number under its older name) and the unweighted RMS
    /// sqrt(<x^2>), which is not the same thing unless the mean is zero
    /// (issue #503). hasRmsUnweighted is false for a backend that predates them.
    double stddev{ 0.0 };
    bool hasRmsUnweighted{ false };
    double rmsUnweighted{ 0.0 };
    /// The first pixel holding the maximum, 0-based source pixels (issue #503).
    bool hasPeak{ false };
    double peakX{ 0.0 };
    double peakY{ 0.0 };
};

/// POST /v1/regions/profile/{dataset_id}: the values along a line (issue #503).
struct BackendRegionProfileResult
{
    bool valid{ false };
    QString error;
    QVector<double> offsets;      ///< from the line's start: arcsec, or pixels (offsetUnit)
    QVector<double> values;       ///< NaN where the sample is blank or off the image
    QVector<double> x, y;         ///< 0-based source pixels of the samples
    QString offsetUnit;           ///< "arcsec" or "pix"
    QString bunit;
    int widthPix{ 1 };
    int validSamples{ 0 };
    double lengthPix{ 0.0 };
};

/// POST /v1/regions/noise/{dataset_id}: the noise of an image over its
/// source-free pixels (issue #503).
struct BackendImageNoiseResult
{
    struct PerRegion
    {
        QString name;
        qint64 validCount{ 0 };
        bool measured{ false };   ///< false when the region held fewer than two valid pixels
        double rms{ 0.0 };
        double madSigma{ 0.0 };
    };
    bool valid{ false };
    QString error;
    QString mode;                 ///< "auto" or "regions"
    double rms{ 0.0 };            ///< sqrt(<x^2>) over the source-free pixels
    double madSigma{ 0.0 };
    double rmsScatter{ std::numeric_limits<double>::quiet_NaN() };   ///< between regions
    qint64 validCount{ 0 };
    qint64 usedCount{ 0 };        ///< auto: pixels inside the clipping window
    double clipSigma{ 0.0 };
    bool exact{ false };          ///< auto: the clip ran on every pixel, not on a sample
    qint64 sampleCount{ 0 };
    QString bunit;
    double beamAreaPix{ 0.0 };    ///< 0 unless Jy/beam with a beam
    double rmsPerPixel{ 0.0 };    ///< rms / beamAreaPix, in Jy/pixel
    double madSigmaPerPixel{ 0.0 };
    QList<PerRegion> regions;
};

struct BackendLineFitResult
{
    bool valid{ false };
    QString error;
    double peak{ 0.0 };
    double center{ 0.0 };
    double sigma{ 0.0 };
    double fwhm{ 0.0 };
    double integratedFlux{ 0.0 };
    double continuum{ 0.0 };
    double rms{ 0.0 };
    double baselineIntercept{ 0.0 };  ///< baseline a in (a + b·x)
    double baselineSlope{ 0.0 };      ///< baseline b in (a + b·x)
    // 1-sigma fit uncertainties. Negative = the backend could not determine one
    // (a perfect fit gives an infinite covariance), so a caller must check before
    // printing "±". These are inflated for spectrally correlated channels; see
    // spectralCorrelationFactor.
    double peakErr{ -1.0 };
    double centerErr{ -1.0 };
    double sigmaErr{ -1.0 };
    double fwhmErr{ -1.0 };
    double integratedFluxErr{ -1.0 };
    /// Effective-sample factor F the errors were inflated by (√F on each error).
    /// 1 = measured, channels independent. 0 = the backend did not report it at
    /// all (older than the correction), so the errors are UNCORRECTED — a
    /// different situation, and not one to render as "no correlation".
    double spectralCorrelationFactor{ 0.0 };
    /// Set when F is large enough to matter: the same signature comes from
    /// correlated channels OR from a model that does not fit, and the backend
    /// cannot tell them apart. Shown to the user rather than swallowed.
    QString spectralCorrelationNote;
    /// The backend found no resolved solution and returned its best one
    /// anyway; to be shown with the result, never swallowed (issue #416).
    QString fitWarning;
};

class QJsonDocument;
class QJsonObject;
class QUrl;

/**
 * HTTP client for the VisIVO FastAPI backend.
 *
 * Changes vs original:
 *   R1  – Every request carries the X-Visivo-Token header (auth).
 *   R3  – openDataset() stores the returned session_id; all subsequent
 *          requests carry X-Visivo-Session so the backend can isolate
 *          per-session state.
 *   R8  – All URL paths are prefixed with /v1/.
 *
 * The token is resolved in this priority order:
 *   1. setToken() call (e.g. from Settings dialog)
 *   2. VISIVO_TOKEN environment variable
 *   3. Content of ~/.visivo_token (written by the backend at startup)
 */

/// Result of opening a velocity (cosmic-flow) field — /v1/velocity/open.
struct BackendVelocityOpenResult
{
    bool valid = false;
    QString error;
    QString datasetId;
    QString sessionId;
    int nx = 0, ny = 0, nz = 0;
    double speedMin = 0.0, speedMax = 0.0;
    QString unit;
    QString frame;
    bool boxKnown = false;
};

/// Raw vector grid for a velocity field — /v1/velocity/grid_bin.
/// `vectors` is interleaved little-endian float32 (npts*3, x-fastest =
/// vtkImageData point order): vx,vy,vz per point.
struct BackendVelocityGridResult
{
    bool valid = false;
    QString error;
    int nx = 0, ny = 0, nz = 0;
    double sx = 1.0, sy = 1.0, sz = 1.0;   // spacing
    double ox = 0.0, oy = 0.0, oz = 0.0;   // origin
    double speedMin = 0.0, speedMax = 0.0;        // this (possibly LOD) grid's range
    double fullSpeedMin = 0.0, fullSpeedMax = 0.0; // full-resolution field range (for LUT/scale)
    QString unit;
    QString frame;
    int downsampleFactor = 1;              // 1 = full res; >1 = LOD block-average factor (largest axis)
    // Per-axis factors (x, y, z) from X-Visivo-Downsample-Factors: a thin axis is
    // reduced less than the others. `hasAxisFactors` is false for an older backend,
    // which sent one factor and kept the full-resolution origin.
    int factorX = 1, factorY = 1, factorZ = 1;
    bool hasAxisFactors = false;
    int fullNx = 0, fullNy = 0, fullNz = 0; // full-resolution grid dims (pre-LOD)
    int roiX0 = 0, roiY0 = 0, roiZ0 = 0;   // sub-grid start (subgrid_bin only)
    QByteArray vectors;
};

/// Tilted-ring kinematic model cube — /v1/cube/kinematic_model_bin (F2).
/// `data` is little-endian float32 (width*height*depth, x-fastest = vtkImageData
/// point order), the model emission of a regularly rotating disk to be contoured
/// over the observed cube. `spectralMode` is "velocity" | "native" | "channel"
/// and tells the GUI what unit Vsys/Vrot/sigma are in (`spectralAxisUnit`).
struct BackendKinematicModelResult
{
    bool valid = false;
    QString error;
    int width = 0, height = 0, depth = 0;
    double peak = 0.0;
    QString spectralAxisUnit;
    QString spectralMode;
    /// The band the model was built over, in spectralAxisUnit; NaN from a
    /// backend that does not send it.
    double spectralMin = std::numeric_limits<double>::quiet_NaN();
    double spectralMax = std::numeric_limits<double>::quiet_NaN();
    QByteArray data;
};

/// Kinematic Lasso selection — /v1/cube/kinematic_select_bin. `data` is the
/// selection's bounding-box binary mask (little-endian float32 0/1, x-fastest =
/// vtkImageData order), of size roiW×roiH×roiD, placed at (originX,originY,
/// originZ) in the full cube's voxel space. `count` = selected voxels.
struct BackendKinematicSelectResult
{
    bool valid = false;
    QString error;
    int roiWidth = 0, roiHeight = 0, roiDepth = 0;
    int originX = 0, originY = 0, originZ = 0;
    int fullWidth = 0, fullHeight = 0, fullDepth = 0;
    int count = 0;
    int bbox[6] = { 0, 0, 0, 0, 0, 0 };   // x0,x1,y0,y1,z0,z1
    int trimBox = 0;   ///< >0: the grow's domain was cut to a seed-centred box of this half-width
    QByteArray data;
};

/// Geodesic LEVEL FIELDS for the Kinematic Lasso's Reach slider —
/// /v1/cube/kinematic_levels_bin.
///
/// One grow up to ``reachMax`` instead of one per slider step: ``addLevels`` and
/// ``subLevels`` are uint8 over the same ROI, and the selection at an integer
/// budget r is ``add <= r`` minus ``sub <= r``. That threshold is EXACT, not an
/// approximation of the per-step grow — levels are ceil(distance), and for
/// integer r, ceil(d) <= r ⟺ d <= r — so the preview cannot drift from what
/// Apply writes out, provided Apply passes the same ``reachMax``.
struct BackendKinematicLevelsResult
{
    bool valid = false;
    QString error;
    int roiWidth = 0, roiHeight = 0, roiDepth = 0;
    int originX = 0, originY = 0, originZ = 0;
    int fullWidth = 0, fullHeight = 0, fullDepth = 0;
    int reachMax = 0;              ///< highest budget this field can answer for
    int unreachable = 255;         ///< level meaning "beyond the budget"
    int trimBox = 0;               ///< >0: the field's domain was cut to a box of this half-width
    QByteArray addLevels;          ///< uint8, roiW*roiH*roiD, x-fastest
    QByteArray subLevels;          ///< uint8, same geometry (all-sentinel if no carve)
};

/// Gravitational-basin (watershed) label volume — /v1/velocity/basins_bin.
/// `labels` is little-endian int32 (npts, x-fastest): 0 = unassigned, 1..nBasins.
struct BackendVelocityBasinsResult
{
    bool valid = false;
    QString error;
    int nx = 0, ny = 0, nz = 0;
    int nBasins = 0;
    // Geometry of the basin grid (x, y, z) from X-Visivo-Spacing, -Origin and
    // -Downsample-Factors. `hasGeometry` is false for an older backend that sent
    // none of them; the viewer then works the factors out itself.
    double spacing[3] = { 1.0, 1.0, 1.0 };
    double origin[3] = { 0.0, 0.0, 0.0 };
    int factors[3] = { 1, 1, 1 };
    bool hasGeometry = false;
    QByteArray labels;
};

/// Density-from-divergence (∇·v) scalar grid: ∇·v < 0 = overdensity (convergent),
/// > 0 = void (divergent). Full-resolution alternative to the client's LOD-grid
/// divergence, for large fields the display LOD can't resolve.
struct BackendVelocityDensityResult
{
    bool valid = false;
    QString error;
    int nx = 0, ny = 0, nz = 0;
    double spacing[3] = { 1.0, 1.0, 1.0 };
    double origin[3] = { 0.0, 0.0, 0.0 };
    double divMin = 0.0, divMax = 0.0;
    QString unit;
    QByteArray divergence;   // little-endian float32, x-fastest (vtkImageData order)
};

class BackendClient
{
public:
    /**
     * @param baseUrl  Backend base URL, e.g. "http://compute-node42:8000"
     * @param token    Auth token.  If empty, readTokenFile() is attempted.
     */
    explicit BackendClient(QString baseUrl = QStringLiteral("http://127.0.0.1:8000"),
                           QString token = QString());

    // ── Accessors ─────────────────────────────────────────────────────────────

    QString baseUrl() const;
    void setBaseUrl(const QString &url);

    /** Current auth token.  Empty means no authentication is sent. */
    QString token() const;
    void setToken(const QString &token);

    /**
     * Session ID returned by the last successful openDataset() call.
     * Sent as X-Visivo-Session on every subsequent request.
     */
    QString sessionId() const;
    void setSessionId(const QString &sessionId);

    /**
     * Process-wide default session id, sent as X-Visivo-Session whenever a client
     * has no per-instance session id of its own. Setting this once at startup to a
     * unique value scopes ALL of this desktop's datasets (and its copilot) to a
     * private backend session — so several desktops sharing one backend don't see
     * each other's data. Empty (the default) means the backend's anonymous session.
     */
    static void setDefaultSessionId(const QString &sessionId);
    static QString defaultSessionId();

    /**
     * Ask this backend to MINT a session for us (POST /v1/sessions/new) and
     * remember it for that base URL. Server-minted ids are required by a backend
     * running with VISIVO_STRICT_SESSIONS (the default once per-user tokens are
     * configured), which refuses to adopt an id the client invented.
     *
     * Idempotent per base URL and best-effort: if the endpoint is missing (older
     * backend) or unreachable we keep using the locally generated default id, so
     * a single-user backend behaves exactly as before. Each backend gets its OWN
     * minted id — a shared default can't work once ids come from the server.
     */
    /// Outcome of ensureSessionMinted(): the backend gave us a session, the
    /// backend has no such route (keep the local default id), or we could not
    /// reach it this time (a caller building a request by hand should not send
    /// yet — a strict backend would reject it).
    enum class SessionMint { Ready, Unsupported, Deferred };
    SessionMint ensureSessionMinted() const;
    /// True while this thread's own session mint request is out (a request
    /// made from inside it, a nested event loop's, is answered Deferred).
    static bool mintInFlightOnThisThread();

    /// The session id to send to @p baseUrl: the id that backend minted for us if
    /// there is one, else the process-wide local default. Use this when building a
    /// request by hand (e.g. the copilot's SSE stream) instead of BackendClient.
    static QString sessionIdForUrl(const QString &baseUrl, const QString &token);

    /// True once @p baseUrl has minted a session for @p token (or we know it never
    /// will, because that backend has no such route). Lets a caller that builds a
    /// request by hand decide whether it must run ensureSessionMinted() first —
    /// off the GUI thread, since that performs a network round-trip.
    static bool sessionResolvedForUrl(const QString &baseUrl, const QString &token);
    /// Blocking convenience for hand-built requests: ensure a session and report
    /// the identity that actually authenticated. ``effectiveToken`` / ``sessionId``
    /// are what such a caller must put on the wire — the mint may have adopted a
    /// refreshed token, in which case the caller's original one is stale.
    /// The token an alias-aware lookup would actually authenticate with: follows
    /// a rotation the mint recorded (old token → refreshed one) for *baseUrl*.
    /// applySessionHeaders() does this internally; call it directly only when the
    /// token goes somewhere that is not a request header — a WebSocket query
    /// string, say — where the stale one would fail auth on its own.
    static QString effectiveToken(const QString &baseUrl, const QString &token);

    /// Stamp the auth + session headers on a request built by hand — the direct
    /// QNetworkAccessManager paths (remote render, WebRTC signalling, SAMP) that
    /// do not go through buildRequest(). Without the session header those land in
    /// a DIFFERENT backend session than the rest of the client's traffic, which
    /// under multi-user mode means they cannot see the client's datasets at all.
    /// Pass ``sessionOverride`` when the caller already holds a session id.
    static void applySessionHeaders(QNetworkRequest &request, const QString &baseUrl,
                                    const QString &token,
                                    const QString &sessionOverride = QString());

    static SessionMint ensureSessionFor(const QString &baseUrl, const QString &token,
                                        QString *effectiveToken = nullptr,
                                        QString *sessionId = nullptr);

    // ── Static helpers ────────────────────────────────────────────────────────

    /**
     * Try to read the auth token from:
     *   1. VISIVO_TOKEN environment variable
     *   2. ~/.visivo_token (file written by the backend at startup)
     * Returns an empty string if neither source is available.
     */
    static QString readTokenFile();

    /**
     * The URL of the local backend (Settings' "Remote Backend (Visivo)" URL):
     * the one backend whose token ~/.visivo_token holds. A client for it
     * prefers the file's token over a stale explicit one; a client for any
     * other backend, even one on this machine at another port (a testbed
     * node, say), keeps the token it was given.
     */
    static void setLocalBackendUrl(const QString &url);
    /// True when @p url is the local backend: a loopback host and the same
    /// port as setLocalBackendUrl()'s (http://127.0.0.1:8000 until it is set).
    /// Always false once setNoLocalBackend(true) was called.
    static bool isLocalBackendUrl(const QString &url);
    /**
     * This run uses a remote backend (Settings::sessionBackend()) and has no
     * local one: no URL is the local backend, so no client takes the local
     * token from ~/.visivo_token or VISIVO_TOKEN, not even for a tunnel that
     * reaches the remote backend through a localhost port.
     */
    static void setNoLocalBackend(bool none);

    // ── API calls ─────────────────────────────────────────────────────────────

    BackendHealthResult health() const;
    BackendListFilesResult listFiles(const QString &path) const;

    /// POST /v1/files/classify — what is this file? Feeds the single "Open…".
    BackendClassifyResult classifyFile(const QString &path) const;
    /// classifyFile() with the dbl.out / grid.out / definitions.h the user chose
    /// for a PLUTO output (issue #585): the backend checks and keeps them for the
    /// run folder before it classifies.
    BackendClassifyResult classifyFile(const QString &path,
                                       const visivo::plutocompanions::Choice &choice) const;
    /// POST /v1/simulations/pluto/companions — the files of a PLUTO data file and
    /// where each is; with @p choice, keep those files for the run folder. A
    /// refused choice comes back with `valid` false and the file that is wrong.
    visivo::plutocompanions::Status plutoCompanions(
            const QString &path, const visivo::plutocompanions::Choice &choice = {}) const;
    BackendFileHeaderResult fileHeader(const QString &path) const;
    /// POST /v1/files/preview — the start of any file, byte- and line-capped
    /// on the backend (issue #159). On a backend without the route the result
    /// has routeMissing set, for the caller to fall back to fileHeader().
    visivo::FilePreview filePreview(const QString &path, int maxBytes = 16384,
                                    int maxLines = 60) const;
    /// POST /v1/files/read_text: a small text file of the backend's side read
    /// whole, for what the client parses itself (a region file, a catalogue
    /// overlay) when it lives where the client cannot see it. Blocks: call it
    /// on a worker, or accept the wait for a file of a few megabytes.
    BackendTextFileResult readTextFile(const QString &path) const;
    /// POST @p body to @p route (a path of this API, "/v1/...") and read the reply as
    /// JSON: one step of a recorded recipe (File > Replay Recipe…). Blocks: a worker.
    BackendRouteAnswer postRoute(const QString &route, const QJsonObject &body) const;

    /// GET /v1/sessions/{session_id}/datasets — enumerate datasets currently
    /// open in a backend session. Used by cross-dataset tools (Spectral
    /// Stacking, etc.) to populate selection lists.
    BackendSessionDatasetsResult listSessionDatasets(const QString &sessionId) const;

    /// GET /v1/diagnostics/events?since=N — pull new entries from the
    /// backend's in-process diagnostics ring buffer. Designed for periodic
    /// polling from MainWindow so the client can re-publish backend log
    /// records into its own DiagnosticsManager.
    BackendDiagnosticsEventsResult pollBackendDiagnostics(qint64 sinceId,
                                                          int limit = 500) const;

    /**
     * Open a FITS dataset on the backend.
     * On success the returned sessionId is automatically stored in this client
     * so all subsequent calls carry the correct X-Visivo-Session header.
     */
    BackendOpenDatasetResult openDataset(const QString &path);
    /** What openDataset(path) does, without its decompression task when
     *  @p alreadyDecompressed: the caller ran it already, behind a progress
     *  sheet (visivo::decompressBeforeOpen), and a second create request would
     *  only ask again what was just answered. */
    BackendOpenDatasetResult openDataset(const QString &path, bool alreadyDecompressed);

    /** Whether @p path is something the backend converts into its workspace
     *  cache before opening it, as a task: a compressed FITS (``.fits.gz``,
     *  ``.fz``…), or a CASA image / MIRIAD dataset directory (#495; see
     *  rememberDatasetDirectory). */
    static bool isCompressedFitsName(const QString &path);
    /** Whether @p path may need the decompression task though its name does not say so:
     *  isCompressedFitsName, or any FITS or ``.gz`` name. The backend decides by content
     *  (gzip magic bytes, a tile-compressed image HDU), so a ``cube.gz.fits`` that is an fpack
     *  file decompresses inside the open request, with no progress, unless it is asked about
     *  first; an ordinary file is answered at once (decompressionAlreadyDone). */
    static bool mayBeCompressedFits(const QString &path);
    /** Whether @p path is a CASA image or MIRIAD dataset directory: one the
     *  file browser listed as such, or by the names CASA and MIRIAD give them
     *  (``.image``, ``.im``, ``.mir``). A wrong guess costs one request, which
     *  the backend answers at once for anything it does not convert. */
    static bool isDatasetDirectory(const QString &path);
    /** The file browser tells which directories it listed are datasets, so an
     *  open of one converts it behind a progress sheet whatever its name. */
    static void rememberDatasetDirectory(const QString &path);
    /** POST /v1/tasks/decompress — decompress a compressed FITS into the
     *  backend's workspace cache as a task (progress, cancellation). */
    BackendTaskCreateResult createDecompressTask(const QString &path) const;
    /** Whether the create response already says the file is ready to open: a
     *  decompressed copy cached from an earlier open, or a file that needs no
     *  decompression. Then no task needs following, and a reopen costs what a
     *  plain open does. */
    static bool decompressionAlreadyDone(const BackendTaskCreateResult &created)
    {
        return created.valid && !created.taskId.isEmpty()
               && created.status == QLatin1String("completed");
    }
    /** Run createDecompressTask() and follow it to its end, waiting in a local
     *  event loop (safe on the GUI thread, like every request here). Empty on
     *  success, or when the backend has no such route (the open then says what
     *  it can); otherwise the reason the file cannot be decompressed. */
    QString decompressForOpen(const QString &path) const;

    /** POST /v1/datasets/open_url — download a FITS / HDF5 from an HTTP(S)
     *  URL, cache it under the backend's exports/skava_cache directory and
     *  open it as a session dataset. Used by the SKAVA discovery flow:
     *  the desktop resolves the access URL via SKAVA's DataLink, then hands
     *  it to this endpoint. ``obsId`` is optional and ends up as a hint in
     *  the cache filename. ``remoteBearerToken`` is forwarded as a
     *  ``Authorization`` header on the download, for storage nodes that
     *  require authentication. */
    BackendOpenDatasetResult openDatasetFromUrl(const QString &url,
                                                  const QString &obsId = {},
                                                  const QString &remoteBearerToken = {});

    /** POST /v1/datasets/open_skava — open a dataset whose access URL the
     *  desktop got from SKAVA. Compute-next-to-data, no file transfer.
     *
     *  The desktop client has already done the discovery round-trip
     *  with SKAVA and knows the access URL (typically ``file://path``
     *  pointing at the backend's own filesystem). It hands BOTH the
     *  obs_id (for logging / session bookkeeping) AND the access URL to
     *  the backend, saving the backend a redundant query back to SKAVA.
     *
     *  Backend prerequisites:
     *  - access_url scheme must be ``file://``
     *  - if ``VISIVO_DATA_ROOT`` is set, the resolved path must live
     *    inside that root (jail)
     *
     *  Used by ``MainWindow::doOpenSkavaDataset`` when the routing has
     *  matched a remote backend. */
    BackendOpenDatasetResult openSkavaDataset(const QString &obsId,
                                                const QString &accessUrl);
    /// Whether a VBT open sends the byte order chosen for the file earlier
    /// (issue #165, app/VbtByteOrder.h): yes by default, for the opens that
    /// follow on their own; no for an open the user starts, so that the
    /// backend warns again and the choice can be reconsidered.
    void setUseRememberedVbtByteOrder(bool use) { m_useRememberedVbtByteOrder = use; }
    /// Wait up to kPatientOpenTimeoutMs for POST /v1/datasets/open instead of the short
    /// default: for an open that has just checked the backend is alive (a multi-GB file
    /// straight after its decompression outlasts 10 s). Other calls keep their timeouts.
    void setPatientOpen(bool patient) { m_patientOpen = patient; }
    static constexpr int kPatientOpenTimeoutMs = 300000;
    /// The timeout the open request gets on this client.
    std::chrono::milliseconds openRequestTimeout() const;
    BackendCatalogueInfo openCatalogue(const QString &path, const QString &format = QStringLiteral("csv"));
    /// Open SEVERAL catalogue files of the same format as ONE concatenated
    /// catalogue (e.g. the spatial subtables of a cosmological snapshot).
    BackendCatalogueInfo openCatalogue(const QStringList &paths,
                                       const QString &format = QStringLiteral("csv"));
    /// POST /v1/points/series — discover adjacent numbered simulation snapshots.
    /// @p withState: also ask whether the newest @p stateTail outputs are whole
    /// (a run still writing them, issue #601); a poll of a long series stays
    /// cheap on the backend's side.
    BackendPointSeriesResult requestPointSeries(const QString &datasetId, bool withState = false,
                                                int stateTail = 16) const;
    /// Parse the route response; public so the client contract is unit-tested.
    static BackendPointSeriesResult parsePointSeries(const QJsonObject &object);
    /// POST /v1/volumes/series — the outputs of a simulation's volume (a PLUTO
    /// run by its dbl.out, with the time of each; other volumes by the number
    /// in their names), issue #586. Reads names and the run's .out file only.
    visivo::volseries::Series requestVolumeSeries(const QString &datasetId) const;
    /// @p returnMessage: stage the file and hand the SAMP message back
    /// (mtype, params) for the client to send, rather than queueing it.
    BackendSampSendResult sendFitsToSamp(const QString &path,
                                         const QString &filename = QString(),
                                         bool returnMessage = false) const;
    /// @p tableId: the SAMP table-id to send with the table (empty: none).
    /// @p rowIndices: only these rows (0-based, in the table as opened), as a
    /// new VOTable; empty: the whole table. Check BackendSampSendResult::subset.
    BackendSampSendResult sendCatalogueToSamp(const QString &path, const QString &format,
                                              const QString &filename = QString(),
                                              const QString &tableId = QString(),
                                              bool returnMessage = false,
                                              const QList<qint64> &rowIndices = {}) const;
    /// The ICRS position of 0-based pixel (@p x, @p y) of an open image or
    /// cube (@p z: the channel), from the file's full WCS.
    BackendPixelSkyResult pixelToSky(const QString &datasetId, double x, double y,
                                     double z = 0.0) const;
    /// POST /v1/datasets/beam: type the beam of a dataset whose header has
    /// none, or forget it (issue #416).
    visivo::beam::BeamResult setDatasetBeam(const visivo::beam::BeamRequest &request) const;
    /// POST /v1/datasets/intensity_unit: type the unit of a dataset whose
    /// header has no BUNIT, or forget it (issue #742).
    visivo::beam::UnitResult setDatasetIntensityUnit(const visivo::beam::UnitRequest &request) const;
    /// POST /v1/datasets/units: type the physical units of a simulation
    /// volume, or forget them (issue #524).
    visivo::units::UnitsResult setDatasetUnits(const QString &datasetId,
                                                const visivo::units::UnitsRequest &request) const;
    /// POST /v1/units/brightness: what a brightness in @p bunit can be shown in
    /// (issue #582). An unreadable unit, or one with neither Jy nor K, comes back
    /// with no options. Blocks: call it on a worker.
    visivo::units::BrightnessOffers brightnessUnits(const QString &bunit) const;
    /// The factor the values of @p datasetId are asked in from every cube data
    /// route (slice, preview, subvolume, level of detail): physical units
    /// (issue #524). Process-wide and thread-safe, since the requests are made
    /// from worker threads on clients of their own; 1 is the file's own units.
    static void setDisplayValueScale(const QString &datasetId, double scale);
    static double displayValueScale(const QString &datasetId);
    /// The unit the dataset's values are shown in, set with the display scale for a
    /// brightness unit (issue #582): what a result that names its unit (a profile, a
    /// noise) says instead of the file's own. Empty: the file's unit.
    static void setDisplayUnitLabel(const QString &datasetId, const QString &unit);
    static QString displayUnitLabel(const QString &datasetId);
    BackendSampImportResult importSampUrl(const QString &url,
                                          const QString &filename = QString()) const;
    BackendSampImportResult uploadFileToSampStorage(const QString &localPath,
                                                    const QString &filename = QString()) const;
    /// Stage @p data (a file the client downloaded) on the backend as @p filename.
    BackendSampImportResult uploadDataToSampStorage(const QByteArray &data,
                                                    const QString &filename) const;

    BackendCubePreviewResult requestPreview(const QString &datasetId, int downsample) const;
    /// The preview's answer (POST /v1/cube/preview) read into its result.
    static BackendCubePreviewResult parseCubePreview(const QJsonObject &object);
    /// The state of the cube's brick pyramid (POST /v1/cube/pyramid_status);
    /// @p build asks the backend to start one when it is missing or stale.
    /// BackendClient_CubeLod.cpp.
    BackendPyramidStatus requestPyramidStatus(const QString &datasetId, bool build = false) const;
    /// The pyramid_status answer, parsed (public for the tests).
    static BackendPyramidStatus parsePyramidStatus(const QJsonObject &object);
    /// One box of level @p level of the cube (POST /v1/cube/region_level_bin):
    /// the inclusive box @p x0..@p z1 in level voxels, with @p ghost samples
    /// of the neighbours on every side; @p source auto, pyramid or strided.
    /// Blocking: call it from a worker thread. BackendClient_CubeLod.cpp.
    BackendRegionLevelResult requestRegionLevel(const QString &datasetId, int level, int x0, int x1,
                                                int y0, int y1, int z0, int z1, int ghost = 1,
                                                const QString &source = QStringLiteral("auto")) const;
    /// One channel, or the part @p region (inclusive plane pixels) of it, read
    /// every stride pixels so neither side exceeds @p maxLongestSide (0: every
    /// pixel). Issue #381.
    BackendCubeSliceResult requestSlice(const QString &datasetId, const QString &axis,
                                        int index, int maxLongestSide = 0,
                                        const std::optional<QRect> &region = std::nullopt) const;
    BackendCubeSubvolumeResult requestSubvolume(const QString &datasetId, int x0, int x1, int y0,
                                                int y1, int z0, int z1,
                                                bool keepSlabs = false) const;
    /// @p vertices are 0-based cube pixels (x, y); fractional values are honoured.
    BackendCubePvResult requestPv(const QString &datasetId,
                                  const std::vector<std::array<double, 2>> &vertices,
                                  int widthPixels,
                                  const BackendSpectralChoice &spectral = {},
                                  const BackendSpectralRange &range = {}) const;
    BackendCubeNoiseResult requestNoise(const QString &datasetId, int x0, int x1, int y0, int y1,
                                        int channelStart, int channelEnd) const;
    BackendCatalogueSubset requestCatalogueSubset(const QString &datasetId, int maxRows) const;
    BackendTabularQueryResponse queryTabularCatalogue(const BackendTabularQueryRequest &req) const;
    /// @p abort, when given and set, drops the request at once (Cancel).
    BackendCatalogueDiagnosticsResponse catalogueDiagnostics(
            const BackendCatalogueDiagnosticsRequest &req,
            const std::atomic_bool *abort = nullptr) const;
    /** POST /v1/tasks/catalogue_diagnostics: the same request as
     *  catalogueDiagnostics(), as a task (issue #448); its result is the
     *  diagnostics response. */
    BackendTaskCreateResult createCatalogueDiagnosticsTask(
            const BackendCatalogueDiagnosticsRequest &req) const;
    /** The diagnostics through the task route, followed to its end: its
     *  progress (0-100) in @p control, whose abort sends DELETE
     *  /v1/tasks/{id}. Falls back to the synchronous catalogueDiagnostics()
     *  only on a backend without the task route. A run stopped by the user
     *  comes back with ``cancelled`` set. Blocks: call it on a worker thread. */
    BackendCatalogueDiagnosticsResponse catalogueDiagnosticsFollowingTask(
            const BackendCatalogueDiagnosticsRequest &req,
            visivo::BackendTaskControl *control) const;
    /// A diagnostics response from its JSON (the route's answer or the
    /// task's result).
    static BackendCatalogueDiagnosticsResponse parseCatalogueDiagnostics(const QJsonObject &object);
    /// @p filters as the backend's tabular routes take them (field comparisons,
    /// named boxes and spheres): the same list a query, a diagnostics run and
    /// the copilot's question each send.
    static QJsonArray tabularFiltersJson(const std::vector<BackendTabularFilter> &filters);
    /** POST @p route (a /v1/tasks/... path) with @p body: the task it started. */
    BackendTaskCreateResult createCatalogueTask(const QString &route,
                                                const QJsonObject &body) const;
    /** The radial profile of the particles matching @p filters (issue #426),
     *  through /v1/tasks/catalogue_profile, followed to its end like
     *  catalogueDiagnosticsFollowingTask(). Blocks: call it on a worker. */
    visivo::profiles::ProfileResult catalogueProfileFollowingTask(
            const visivo::profiles::ProfileRequest &req,
            const std::vector<BackendTabularFilter> &filters,
            visivo::BackendTaskControl *control) const;
    /** The phase diagram of the particles matching @p filters, through
     *  /v1/tasks/catalogue_phase_diagram. Blocks: call it on a worker. */
    visivo::profiles::PhaseResult cataloguePhaseDiagramFollowingTask(
            const visivo::profiles::PhaseRequest &req,
            const std::vector<BackendTabularFilter> &filters,
            visivo::BackendTaskControl *control) const;
    /** The physical totals of the particles matching @p filters (mass,
     *  centre-of-mass velocity, momentum, kinetic and thermal energy, with
     *  the backend's default fields), through /v1/tasks/catalogue_totals.
     *  Blocks: call it on a worker. */
    visivo::profiles::TotalsResult catalogueTotalsFollowingTask(
            const QString &datasetId, const std::vector<BackendTabularFilter> &filters,
            visivo::BackendTaskControl *control) const;
    /** The star formation of one object within an aperture (issue #597): the
     *  instantaneous rate of the gas and the history of the stars, through
     *  /v1/tasks/star_formation. Both datasets are open particle tables of the
     *  same snapshot. Blocks: call it on a worker. */
    visivo::profiles::StarFormationResult starFormationFollowingTask(
            const visivo::profiles::StarFormationRequest &req,
            visivo::BackendTaskControl *control) const;
    /** Stellar, gas and black-hole mass, instantaneous SFR and counts of every
     *  object of a SubFind/FoF catalogue (issue #596), through
     *  /v1/tasks/object_properties. The catalogue and the particle tables are
     *  open datasets of this client's session. Blocks: call it on a worker. */
    visivo::objprops::Result objectPropertiesFollowingTask(
            const visivo::objprops::Request &req, visivo::BackendTaskControl *control) const;
    /** Index the black-hole logs of a Gadget run (the ``blackhole_details`` task files on the
     *  backend's machine, issue #708) and list the black holes they hold, through
     *  /v1/tasks/bh_history; a second call reads only what changed. Blocks: call it on a worker. */
    visivo::bhhistory::Listing blackHoleIndexFollowingTask(
            const visivo::bhhistory::Request &req, visivo::BackendTaskControl *control) const;
    /** The history of the black holes @p ids from the indexed logs
     *  (/v1/simulations/bh_history/series): mass, accretion rate, Eddington ratio and the
     *  redshift and cosmic time they are drawn against. Blocks: call it on a worker. */
    visivo::bhhistory::SeriesResult blackHoleSeries(const visivo::bhhistory::Request &req,
                                                    const QVector<qint64> &ids) const;
    /** The lines of a plain-text run log of a Gadget simulation (star formation, black holes)
     *  after byte offset @p req.offset, as columns in physical units
     *  (/v1/simulations/run_log/read, issue #595). The log stays on the backend's machine; a
     *  second call with the offset of the first answer reads only what the run has written
     *  since. Blocks: call it on a worker. */
    visivo::runlog::Answer runLogRead(const visivo::runlog::Request &req) const;
    /** The volume of a snapshot's box, the evidence that it is a zoom-in and the
     *  accretion rate of every black hole (issue #602), through
     *  /v1/tasks/box_population: the inputs of the stellar mass function and the
     *  black-hole luminosity function. @p datasetId is any open particle table of the
     *  snapshot, @p blackHoleDatasetId its type 5 table (empty: the volume alone).
     *  Blocks: call it on a worker. */
    visivo::massfn::Population boxPopulationFollowingTask(
            const QString &datasetId, const QString &blackHoleDatasetId,
            visivo::BackendTaskControl *control) const;
    /** The particles of a region or SubFind object of a Gadget snapshot, written
     *  by the backend as a Gadget HDF5 file in its Workspace Exports
     *  (issue #601), through /v1/tasks/snapshot_crop, followed to its end like
     *  the catalogue tasks; with @p req.planOnly only what it would hold. Its
     *  file comes with downloadExport(). Blocks: call it on a worker. */
    visivo::crop::Result snapshotCropFollowingTask(
            const visivo::crop::Request &req, const std::vector<BackendTabularFilter> &filters,
            visivo::BackendTaskControl *control) const;
    /** What the grid of a smoothed slice or cube would be (issue #599), from
     *  /v1/particle_smooth/{slice,cube}/plan, before anything is read.
     *  Blocks: call it on a worker. */
    visivo::smooth::Plan particleSmoothPlan(const visivo::smooth::Request &req,
                                            const QString &datasetId,
                                            const std::vector<BackendTabularFilter> &filters) const;
    /** The SPH-smoothed slice or cube of the particles matching @p filters,
     *  through /v1/tasks/particle_smooth_{slice,cube}, followed to its end like
     *  the catalogue tasks. The result names the product's file on the node
     *  that ran it. Blocks: call it on a worker. */
    visivo::smooth::Result particleSmoothFollowingTask(
            const visivo::smooth::Request &req, const QString &datasetId,
            const std::vector<BackendTabularFilter> &filters,
            visivo::BackendTaskControl *control) const;
    BackendVbtOpenResult openVbt(const QString &path, const QString &format = QString());
    BackendVbtSubsetResult requestVbtSubset(const QString &datasetId, int maxRows = 0,
                                            const QString &fieldName = QString()) const;
    BackendTabularQueryResponse queryTabularVbt(const BackendTabularQueryRequest &req) const;
    // ── HiPS endpoints ────────────────────────────────────────────────────────
    BackendHiPSSurveyInfo openHiPS(const QString &url);

    // Every image HiPS registered with the CDS MOCServer, so the viewer can
    // offer a list instead of requiring a URL to be known and typed.
    BackendHiPSRegistryResult requestHiPSSurveys(bool refresh = false) const;
    /** GET /v1/hips/{id}/allsky?order=N – raw PNG/JPEG bytes of the AllSky mosaic. */
    QByteArray requestHiPSAllsky(const QString &surveyId, int order) const;
    /** GET /v1/hips/{id}/tile/{order}/{pix} – raw PNG/JPEG bytes of one tile. */
    QByteArray requestHiPSTile(const QString &surveyId, int order, int pix) const;
    /** POST /v1/hips/{id}/query_tiles – tile list for the current viewport. */
    BackendHiPSViewResponse requestHiPSTilesForView(const QString &surveyId,
                                                    double raDeg, double decDeg,
                                                    double fovDeg, int order, double radiusDeg = 0.0) const;
    // ── Milestone 2 ──────────────────────────────────────────────────────────
    // ── Cosmology endpoints ───────────────────────────────────────────────────
    /** POST /v1/cosmology/distance/batch – comoving distances for a list of redshifts. */
    BackendCosmologyBatchResult requestCosmologyDistanceBatch(const QVector<double> &redshifts,
                                                              const QString &model) const;
    /** GET /v1/cosmology/distances – comoving, luminosity and angular-diameter
     *  distances, lookback time and age at one redshift. @p custom null: the
     *  server's Planck18; otherwise that LambdaCDM. The server takes z in [0, 20]. */
    BackendCosmologyDistancesResult requestCosmologyDistances(
            double z, const BackendCosmologyParams *custom = nullptr) const;
    /** POST /v1/cosmology/distance – one redshift under a named preset: comoving
     *  and luminosity distance and the proper scale in kpc per arcsecond. */
    BackendCosmologyDistanceResult requestCosmologyDistance(double z, const QString &model) const;
    /// Query string of GET /v1/cosmology/distances; public and static so the
    /// parameter names the route reads are pinned by a test.
    static QString cosmologyDistancesQuery(double z, const BackendCosmologyParams *custom);
    static BackendCosmologyDistancesResult parseCosmologyDistancesObject(const QJsonObject &object);
    static BackendCosmologyDistanceResult parseCosmologyDistanceObject(const QJsonObject &object);

    /** POST /v1/resolve/target – resolve object name → RA/Dec via Sesame. */
    BackendTargetResolveResult resolveTarget(const QString &name) const;

    /// Open a velocity (cosmic-flow) field FITS (multi-component, NAXIS4=3).
    /// Stores the returned session id (like openDataset) so the follow-up
    /// grid fetch lands in the same backend session.
    BackendVelocityOpenResult openVelocityField(const QString &path, double boxMpc = 0.0);
    /// Fetch the vector grid for a previously-opened velocity field.
    /// `maxDim` caps the display resolution (backend block-averages so the
    /// largest dimension is <= maxDim; 0 = full resolution) — keeps transfer +
    /// client memory bounded for large fields.
    BackendVelocityGridResult fetchVelocityGrid(const QString &datasetId,
                                                int maxDim = 128) const;
    /// Fetch a FULL-resolution sub-region (ROI on demand) of a velocity field,
    /// by full-res grid indices. Result carries the clamped start (roiX0/Y0/Z0).
    BackendVelocityGridResult fetchVelocitySubgrid(const QString &datasetId,
                                                   int x0, int x1, int y0, int y1,
                                                   int z0, int z1) const;
    /// Gravitational-basin (watershed) segmentation label volume. `direction`:
    /// +1 = basins of attraction (superclusters), -1 = repulsion (voids).
    /// `boxMpc` is the box the viewer shows the field in (0 = unit cells), always
    /// sent as `box_mpc` so the backend segments in the same cells the viewer
    /// draws: on a non-cubic grid the basins depend on it.
    BackendVelocityBasinsResult fetchVelocityBasins(const QString &datasetId,
                                                    int basinMaxDim = 64,
                                                    int direction = 1,
                                                    double boxMpc = 0.0) const;
    /// Density-from-divergence (∇·v) scalar grid. `maxDim`: 0 = full resolution,
    /// >0 block-averages first (LOD). ∇·v < 0 = overdensity, > 0 = void.
    /// `boxMpc` as for fetchVelocityBasins: always sent, so ∇·v is computed in
    /// the viewer's cells (and matches the viewer's local fallback).
    BackendVelocityDensityResult fetchVelocityDensity(const QString &datasetId,
                                                      int maxDim = 0,
                                                      double boxMpc = 0.0) const;
    /// Tilted-ring kinematic model cube (F2). Builds a regularly-rotating-disk
    /// model on the cube's own grid; Vsys/Vrot/sigma are in the cube's spectral
    /// unit (km/s when the axis converts — see result.spectralMode).
    /// @param rings optional per-ring (warp / rotation-curve) profile: each entry
    /// is {r_pix, pa_deg, incl_deg, vrot}. When non-empty the backend builds a
    /// warped tilted-ring model and ignores the scalar pa/incl/vrot/rmax.
    BackendKinematicModelResult requestKinematicModel(const QString &datasetId,
                                                      double x0, double y0,
                                                      double paDeg, double inclDeg,
                                                      double vsys, double vrot,
                                                      double rmaxPix, double sigma,
                                                      const QVector<std::array<double, 4>> &rings = {}) const;

    /** POST /v1/cube/kinematic_select_bin — Kinematic Lasso. Grows a geodesic,
     *  kinematics-aware selection from the seed voxel (z,y,x) and returns the
     *  selection's bounding-box binary mask + its origin. @p reach is the cost
     *  budget, @p lambdaV the velocity-axis weight (the kinematic knob). */
    /// Fetch the geodesic level fields once so the Reach slider can be scrubbed
    /// without a round trip per step. ``reachMax`` should be the slider's maximum.
    BackendKinematicLevelsResult kinematicLevels(const QString &datasetId,
                                                 int seedZ, int seedY, int seedX,
                                                 double reachMax, double lambdaV,
                                                 double sigma, double nsigma, int roiRadius,
                                                 const QVector<std::array<int, 3>> &addSeeds,
                                                 const QVector<std::array<int, 3>> &subSeeds,
                                                 double smoothV = 0.0, double smoothXy = 0.0) const;

    BackendKinematicSelectResult kinematicSelect(const QString &datasetId,
                                                 int seedZ, int seedY, int seedX,
                                                 double reach, double lambdaV,
                                                 double sigma = 0.0, double nsigma = 2.5,
                                                 int roiRadius = 0,   // 0 = object-bounded (whole connected source)
                                                 const QVector<std::array<int, 3>> &addSeeds = {},
                                                 const QVector<std::array<int, 3>> &subSeeds = {},
                                                 // Smooth-before-threshold, sigma in voxels
                                                 // (velocity; spatial). 0 = off, the default.
                                                 double smoothV = 0.0, double smoothXy = 0.0) const;

    /** POST /v1/cube/mask_selection — apply a Kinematic Lasso selection: blank
     *  inside (@p mode "blank_inside", remove) or outside ("blank_outside",
     *  isolate) the selection, keeping full dims + WCS, and register the masked
     *  cube as a new dataset. Reuses the save-subregion result shape. */
    BackendSaveSubregionResult maskCubeSelection(const QString &datasetId,
                                                 int seedZ, int seedY, int seedX,
                                                 const QVector<std::array<int, 3>> &addSeeds,
                                                 const QVector<std::array<int, 3>> &subSeeds,
                                                 double reach, double lambdaV, const QString &mode,
                                                 double sigma = 0.0, double nsigma = 2.5,
                                                 int roiRadius = 0,   // 0 = object-bounded (whole connected source)
                                                 const QString &outputBasename = {}) const;

    /** POST /v1/cube/mask_apply_bin — apply an EXPLICIT ROI mask (raw little-endian
     *  float32 0/1, x-fastest = the select payload) at @p origin, blanking inside
     *  (@p mode "blank_inside") or outside ("blank_outside"), and register the
     *  masked cube as a new dataset. Unlike maskCubeSelection this applies the mask
     *  bytes verbatim (no re-grow), so a hand-refined mask is applied as shown. */
    BackendSaveSubregionResult applyCubeMask(const QString &datasetId,
                                             const QByteArray &maskBytes,
                                             int originX, int originY, int originZ,
                                             int width, int height, int depth,
                                             const QString &mode,
                                             const QString &outputBasename = {},
                                             const QString &recipe = {}) const;
    /** POST /v1/cube/kinematic_fit_bin — measure and fit the selection given by an
     *  explicit ROI mask (the same payload as applyCubeMask) on the raw cube.
     *  @p sigma is the session's noise estimate (0 = the cube's own MAD). */
    BackendKinematicFitResult kinematicFit(const QString &datasetId, const QByteArray &maskBytes,
                                           int originX, int originY, int originZ,
                                           int width, int height, int depth,
                                           double sigma = 0.0, int minRingPix = 150) const;
    /** POST /v1/cube/kinematic_residual_bin — residual of the model given by
     *  x0/y0/vsys/lineSigma and either a single disc (pa/incl/vrot/rmax) or
     *  @p rings (r, pa, incl, vrot) against the selection's velocity field. */
    BackendKinematicResidualResult kinematicResidual(
            const QString &datasetId, const QByteArray &maskBytes,
            int originX, int originY, int originZ, int width, int height, int depth,
            double x0, double y0, double vsys, double lineSigma,
            double pa, double incl, double vrot, double rmax,
            const QVector<std::array<double, 4>> &rings, double sigma = 0.0) const;
    /** POST /v1/hips/catalogue_overlay – RA/Dec sources in current viewport. */
    BackendHiPSCatalogueOverlayResult requestHiPSCatalogueOverlay(
            const QString &cataloguePath, double raDeg, double decDeg, double fovDeg,
            const QString &raField = {}, const QString &decField = {},
            int maxSources = 5000, double radiusDeg = 0.0) const;

    /** POST /v1/vlkb/fetch_cutout – download a VLKB SODA cutout server-side.
     *  @param sodaUrl     Full SODA sync URL (ID + POS + POSSYS already encoded).
     *  @param vlkbBearer  Optional VLKB bearer token forwarded in Authorization header.
     *  @param label       What the inventory shows for the dataset (survey and band);
     *                     the saved file is named after it, the position and a short hash.
     *  Returns the backend-local path of the saved FITS file on success. */
    BackendVlkbFetchResult vlkbFetchCutout(const QString &sodaUrl,
                                            const QString &vlkbBearer = {},
                                            const QString &label = {}) const;

    /** POST /v1/datasets/cutout – SKAVA SODA subset computed next to the data.
     *  The backend opens the node-local ``file://`` dataset in place, applies
     *  the POS/BAND subset, writes the result into its Workspace Exports dir
     *  (``save_to_workspace=true``) and returns the backend-side path. The
     *  desktop then opens that path in place — the cutout never transits the
     *  client. Distinct from ``vlkbFetchCutout`` (VLKB-specific SODA URL fetch),
     *  which is intentionally kept alongside this one.
     *  @param obsId      SKAVA obs_id (bookkeeping / filename hint).
     *  @param accessUrl  The ``file://`` access URL resolved from DataLink.
     *  @param pos        SODA POS, e.g. ``CIRCLE ra dec radius`` (deg); empty to omit.
     *  @param band       SODA BAND ``"min max"`` in metres; empty to omit.
     *  @param time       SODA TIME ``"min max"`` in MJD; empty to omit. */
    BackendSodaCutoutResult sodaCutout(const QString &obsId,
                                        const QString &accessUrl,
                                        const QString &pos = {},
                                        const QString &band = {},
                                        const QString &time = {}) const;

    // ── Region interchange (CRTF / DS9) ───────────────────────────────────────
    /** POST /v1/regions/parse — parse CRTF/DS9 text into canonical regions.
     *  @param text     region file content.
     *  @param format   "auto" | "crtf" | "ds9".
     *  @param datasetId / toFrame  optional WCS reframe ("image" or a world
     *                   frame); both required together to convert. */
    BackendRegionParseResult parseRegions(const QString &text,
                                          const QString &format = QStringLiteral("auto"),
                                          const QString &datasetId = {},
                                          const QString &toFrame = {}) const;

    /** POST /v1/regions/export — serialize canonical regions to CRTF/DS9 text.
     *  @param regions  canonical region dicts (as returned by parseRegions).
     *  @param format   "crtf" | "ds9". */
    BackendRegionExportResult exportRegions(const QJsonArray &regions,
                                            const QString &format,
                                            const QString &datasetId = {},
                                            const QString &toFrame = {}) const;

    /** POST /v1/regions/convert — move canonical regions to another frame with
     *  the dataset's WCS (issue #341).
     *  @param regions  canonical region dicts; may be empty to only learn the
     *                  dataset's sky frame (`nativeFrame`, empty without a
     *                  celestial WCS).
     *  @param toFrame  "image", a sky frame ("icrs", "fk5", "galactic", …) or
     *                  "native" (the dataset's own).
     *  @param origin   pixel base of image-frame regions, in and out (0 or 1).
     *  @param unit     size unit of the result ("" = pix in the image frame,
     *                  arcsec when pixels go to the sky). */
    BackendRegionConvertResult convertRegions(const QJsonArray &regions,
                                              const QString &toFrame,
                                              const QString &datasetId,
                                              int origin = 1,
                                              const QString &unit = {}) const;

    /** POST /v1/regions/stats/{dataset_id} — pixel statistics inside a region.
     *  @param region   canonical region dict (image or world frame).
     *  @param channel  cube channel (<0 → backend default 0). */
    BackendRegionStatsResult regionStats(const QString &datasetId,
                                         const QJsonObject &region,
                                         int channel = -1) const;

    /** POST /v1/regions/profile/{dataset_id} — the values along a line region
     *  (canonical image-frame dict), @p widthPix wide (issue #503). */
    BackendRegionProfileResult regionProfile(const QString &datasetId,
                                             const QJsonObject &line,
                                             int channel = -1, int widthPix = 1) const;

    /** POST /v1/regions/noise/{dataset_id} — the noise of the image over the
     *  background @p regions (canonical image-frame dicts), or sigma-clipped
     *  over the whole plane when there are none (issue #503). */
    BackendImageNoiseResult imageNoise(const QString &datasetId,
                                       const QJsonArray &regions = {},
                                       int channel = -1, double clipSigma = 3.0) const;

    /** POST /v1/spectral/linefit — Gaussian fit of an extracted 1-D spectrum. */
    /// @p xMin / @p xMax restrict the fit to a window in axis units (NaN for
    /// none); see visivo::linefit.
    BackendLineFitResult fitSpectralLine(const QVector<double> &values,
                                         const QVector<double> &axis,
                                         bool withBaseline = true,
                                         double xMin = std::numeric_limits<double>::quiet_NaN(),
                                         double xMax = std::numeric_limits<double>::quiet_NaN()) const;

    /// POST /v1/spectral/linefit with components (issue #492): @p body is
    /// visivo::linefit::multiRequestBody. The answer, parsed by
    /// visivo::linefit::parseMultiResponse; {valid:false, error} when the call
    /// itself failed.
    QJsonObject fitSpectralComponents(const QJsonObject &body) const;

    /** POST /v1/products/map_math — pixel-wise math on one/two 2-D maps
     *  (UC 3.2). ``op`` ∈ {add,subtract,multiply,divide,ratio,log10,abs,
     *  square,spectral_index}. Binary ops need ``datasetIdB``;
     *  ``spectral_index`` also needs ``freqA``/``freqB`` (Hz). */
    BackendProductFitsResult mapMath(const QString &datasetId, const QString &op,
                                     const QString &datasetIdB = {},
                                     double freqA = 0.0, double freqB = 0.0) const;

    /** POST /v1/products/mosaic — noise-weighted reproject + co-add of 2-D
     *  images (UC 3.3). ``weightMode`` ∈ {"noise","uniform"}. */
    BackendProductFitsResult mosaic(const QStringList &datasetIds,
                                    const QString &weightMode = QStringLiteral("noise")) const;

    /** POST /v1/products/publication_figure — the figure of UC 1.3 and issue #41:
     *  WCS grid, colour bar, text, overlays, beam, scale bar, compass. @p body is
     *  the request (visivo::figure::requestBody, gui/PublicationFigureSpec.h); with
     *  ``preview`` in it the answer carries a small PNG and no file is written. */
    BackendPublicationFigureResult publicationFigure(const QJsonObject &body) const;

    /** POST /v1/products/figure_colour_maps — which of @p names (the viewer's
     *  colour-map registry) a figure can set, in order, whether each is exact, and
     *  matplotlib's extra maps. A light lookup on a short timeout (it is not a
     *  heavy path): call it off the GUI thread. Not valid when the backend cannot
     *  answer (an older one): the caller then offers all. */
    BackendFigureColourMaps publicationFigureColourMaps(const QStringList &names) const;

    /** POST /v1/products/image_quality — quality/artifact metrics (UC 4.2). */
    BackendImageQualityResult imageQuality(const QString &datasetId) const;

    /** POST /v1/products/lte_co — LTE analysis of CO isotopologues (issue #416). */
    BackendLteCoResult lteCo(const QJsonObject &body) const;

    BackendImageResult requestImagePreview(const QString &datasetId, int maxLongestSide) const;
    /// A cube plane (POST /v1/cube/slice, requestSlice) carried as the 2-D answer a
    /// layer is built from, in the shape requestImagePreview() answers:
    /// /v1/image/preview takes 2-D images only, so a cube added as a layer to an
    /// image window reads its plane from the slice route instead (#875).
    static BackendImageResult imageFromSlice(const BackendCubeSliceResult &slice);
    BackendImageResult requestImage(const QString &datasetId) const;
    /// One out-of-core pyramid tile (POST /v1/image/tile). level 0 = full res,
    /// L decimates by 2^L. Used to assemble large mosaics tile-by-tile so the
    /// backend never loads the whole plane. See docs/technical/backend-api.md.
    BackendImageTileResult requestImageTile(const QString &datasetId, int level,
                                            int tileX, int tileY, int tileSize = 256) const;
    BackendIsosurfaceResult requestIsosurface(const QString &datasetId, double threshold) const;
    /// The surfaces at `levels` (POST /v1/products/isosurface, issue #526);
    /// one level is the same request as the threshold's.
    /// A non-empty `mask` (defmask::requestJson) limits the surfaces to the
    /// voxels the viewer's volume shows.
    BackendIsosurfaceResult requestIsosurfaceLevels(const QString &datasetId,
                                                    const QVector<double> &levels,
                                                    const QJsonObject &mask = {}) const;
    /// The answer of /v1/products/isosurface, decoded (a network-free seam).
    /// The backend names its levels in the file's values; `valueScale` (the
    /// request's divisor, displayValueScale) brings them back to the values the
    /// viewer asked in, so the legend can tell which surface is which level.
    static BackendIsosurfaceResult parseIsosurfaceResultObject(const QJsonObject &object,
                                                               double valueScale = 1.0);
    BackendMomentResult requestMoment(const QString &datasetId, int order, int channelStart,
                                      int channelEnd, bool maskEnabled,
                                      double thresholdValue, bool thresholdAuto = false,
                                      const BackendSpectralChoice &spectral = {}) const;
    BackendTaskCreateResult createMomentTask(const QString &datasetId, int order, int channelStart,
                                             int channelEnd, bool maskEnabled,
                                             double thresholdValue, bool thresholdAuto = false,
                                             const BackendSpectralChoice &spectral = {}) const;
    BackendTaskCreateResult createPvTask(const QString &datasetId,
                                         const std::vector<std::array<double, 2>> &vertices,
                                         int widthPixels,
                                         const BackendSpectralChoice &spectral = {},
                                         const BackendSpectralRange &range = {}) const;
    /** GET /v1/finders — the source finders this backend offers. */
    BackendFindersResult listFinders() const;
    /** POST /v1/tasks/sourcefind — run ``finder`` on a dataset as a cancellable
     *  task; the result object carries ``n_sources``, ``sources``,
     *  ``mask_path`` and ``catalog_path`` (on the backend's filesystem).
     *  ``params`` are the finder's own parameters (its names). */
    BackendTaskCreateResult createSourceFindTask(const QString &datasetId, const QString &finder,
                                                 const QJsonObject &params) const;
    /** POST /v1/sofia2/suggest/{id} — SoFiA-2 parameters suggested from the
     *  cube, each with its reason (issue #64; SofiaSuggest.h reads the body).
     *  ``request`` is visivo::sofiaSuggestRequest(). The HTTP status is kept
     *  so the caller can tell a refusal (422, the reason in ``error``) from a
     *  busy session (429) and from a backend without the route (404). */
    BackendSofiaSuggestResult suggestSofia2Parameters(const QString &datasetId,
                                                      const QJsonObject &request) const;
    // ── Headset pairing (issue #214, contract visivo-pair/1 of #210) ─────────
    /** POST /v1/vr/pair — a pairing code for the headset, for @p body
     *  (VrPair::requestBody: session, dataset, path, and kind/box when the link
     *  would carry them). 409 {reason: not-configured | unreachable} says
     *  pairing cannot be used here. Blocking: call it from a worker. */
    BackendVrPairReply createVrPairCode(const QJsonObject &body) const;
    /** GET /v1/vr/pair — the pending codes and connected headsets of this
     *  session. Polled by the dialog, so it is quiet in Diagnostics. */
    BackendVrPairReply vrPairStatus() const;
    /** DELETE /v1/vr/pair/{code_or_id} — revoke a code, or disconnect a
     *  headset. The path holds the code: it is never logged. */
    bool revokeVrPair(const QString &codeOrId, QString &error, int timeoutMs = 5000) const;
    // ── Headset hub (issue #238, backend #236) ────────────────────────────────
    /** GET /v1/vr/headset — the headset pages open in this session, newest
     *  first (VrHub::parsePresence). Blocking: call it from a worker. */
    BackendVrHubReply vrHeadsets() const;
    /** POST /v1/vr/headset/command — @p body is VrHub::showCommandBody: the
     *  page shows that cube. 404 with a detail of its own: no page connected. */
    BackendVrHubReply sendVrHeadsetCommand(const QJsonObject &body) const;
    /** GET /v1/vr/activity?after=&wait= — what the headset did since @p after
     *  (VrHub::parseActivity). @p waitS = 0 answers at once. The cube windows
     *  follow it with their own long poll (HeadsetHubLink); this is the
     *  one-shot read. */
    BackendVrHubReply vrActivity(qint64 after, int waitS = 0) const;
    // ── Headset app launch (issue #255) ─────────────────────────────────────
    /** POST /v1/vr/launch — a one-time ticket for ONE launch of the headset
     *  app, with the cube it opens (VrHeadsetApp::launchRequestBody). The
     *  reply body holds the ticket: VrHeadsetApp::parseTicket reads it and
     *  nothing logs it. Blocking: call it from a worker. */
    BackendVrHubReply createVrLaunch(const QJsonObject &body) const;
    /** GET /v1/vr/launch/{launch} — pending, exchanged or expired, and the
     *  hub page whose hello named the launch (VrHeadsetApp::parseLaunchStatus).
     *  Polled while a launch is followed, so it is quiet in Diagnostics. */
    BackendVrHubReply vrLaunchStatus(const QString &launch) const;

    /** DELETE /v1/tasks/{id} — ask the backend to cancel a running or pending
     *  task. True when it accepted; ``error`` says why not (404: no such
     *  task, 409: already finished). Best-effort: the task may still complete.
     *  @p timeoutMs bounds the wait (0: the default, 15 s). */
    bool cancelTask(const QString &taskId, QString &error, int timeoutMs = 0) const;
    /** POST @p taskPath (/v1/tasks/particle_render or /v1/tasks/volume_render)
     *  — start a ray-traced render of @p request (issues #101, #106); refused
     *  once the application quits (TaskQuitDrain.h). Blocking: from a worker
     *  (RenderTaskHandle). */
    BackendTaskCreateResult createRenderTask(const QString &taskPath,
                                             const QJsonObject &request) const;
    /** GET /v1/particle_render/{id}/frames/{index} — one frame of a finished
     *  ray-traced render, as the PNG the backend graded (a cube's too).
     *  Blocking: from a worker. @p abort, when set, drops the request at once.
     *  Empty with @p error set when it could not be read. */
    QByteArray fetchRenderFrame(const QString &taskId, int index, QString &error,
                                const std::atomic_bool *abort = nullptr) const;
    /** DELETE /v1/particle_render/{id} — stop a ray-traced render if it still
     *  runs and remove its frames; any render task, a cube's too. Bounded as
     *  cancelTask (@p timeoutMs, 0: 15 s). */
    bool deleteRender(const QString &taskId, QString &error, int timeoutMs = 0) const;
    /** DELETE /v1/render/{id} — close a server-side render session (a cube's
     *  or a point table's view, docs/technical/backend-api/render.md). Blocking and
     *  bounded as cancelTask (@p timeoutMs, 0: 15 s): the quit drain closes
     *  the sessions still open with it (OpenRenderSessions.h). */
    bool closeRenderSession(const QString &renderSessionId, QString &error,
                            int timeoutMs = 0) const;
    /** DELETE /v1/datasets/{id} — close a dataset of this client's session
     *  when the last window on it closes. Bounded (5 s); refused once the
     *  application quits (TaskQuitDrain.h). True when the backend answered;
     *  a dataset already gone (expired session) is no error. */
    bool closeDataset(const QString &datasetId, QString &error) const;
    /// @p abort: see performGet; a set flag ends the read at once (status empty).
    BackendTaskStatusResult requestTaskStatus(const QString &taskId,
                                              const std::atomic_bool *abort = nullptr) const;
    static BackendMomentResult    parseMomentResultObject(const QJsonObject &object);
    static BackendCubePvResult    parsePvResultObject(const QJsonObject &object);
    static BackendCubeNoiseResult parseNoiseResultObject(const QJsonObject &object);

    /// Short operation tag for the Diagnostics "Operation" column, derived from a
    /// request path: "/v1/spectral/linewidth/binary" → "spectral/linewidth".
    /// Public + static because it is pure string logic and unit-tested.
    static QString operationTagForPath(const QString &path);

    /// How many HEAVY compute requests this client currently has in flight.
    ///
    /// The status bar's "N running" came only from the backend's task registry,
    /// which holds the ASYNC tasks (moment, PV) — so it read "0 running" for the
    /// whole of a line-width map, an isosurface or a stack, all of which are
    /// synchronous POSTs (user report). The client knows about its own requests,
    /// so it counts them: heavy is decided by the same path list that gives those
    /// endpoints their long timeout.
    static int heavyRequestsInFlight();
    /// Whether @p path (a URL path) is one of the long computations: the long
    /// timeout and the status bar's job counter. A fragment match, so a new light
    /// route must not contain a heavy fragment (tests/test_publication_figure.cpp).
    static bool isHeavyPath(const QString &path);
    /// The client timeout of a request to @p path (requestTimeoutFor, by path).
    /// @p remote: the backend is another machine (a cluster's file system can be
    /// cold: a folder listing or the first rows of a large table take longer
    /// than on this one, issue #723).
    static std::chrono::milliseconds requestTimeoutForPath(const QString &path,
                                                           bool remote = false);
    /// How many times a request that timed out is sent again before the error is
    /// shown: a read that gives the same answer twice and is slow only the
    /// first time (the second finds the files cached). 0 for everything else
    /// and on this machine's backend. A table query is sent again only when it is
    /// the plain first page (@p body: offset 0, no filter, sort or sampling): any
    /// other is a scan of every row that the backend would not stop.
    static int timeoutRetriesFor(const QString &path, bool remote,
                                 const QJsonObject &body = QJsonObject());
    /// Parse a /v1/image/tile JSON object into a tile result (metadata only;
    /// data_base64 must still be decoded via decodePayload by the caller).
    static BackendImageTileResult parseImageTileObject(const QJsonObject &object);

    /// JSON-only parsers for the Workspace Exports lifecycle, factored out
    /// so they can be unit-tested without a live HTTP server (mirrors the
    /// pattern used by parseNoiseResultObject above).
    static BackendSaveSubregionResult       parseSaveSubregionObject(const QJsonObject &object);
    static BackendKinematicFitResult        parseKinematicFitObject(const QJsonObject &object);
    static BackendKinematicResidualResult   parseKinematicResidualObject(const QJsonObject &object);
    static BackendSaveChannel2dResult       parseSaveChannel2dObject(const QJsonObject &object);
    static BackendSaveMomentFitsResult      parseSaveMomentFitsObject(const QJsonObject &object);
    static BackendWorkspaceExportsList      parseExportsListObject(const QJsonObject &object);
    static BackendWorkspaceDeleteResult     parseExportsDeleteObject(const QJsonObject &object);

    // ── Binary transport (avoids base64 overhead for large arrays) ───────────
    BinaryArrayResult fetchMomentBinary(const QString &datasetId,
                                        int order,
                                        int channelStart, int channelEnd,
                                        bool maskEnabled, float threshold,
                                        const QString &sessionId,
                                        bool thresholdAuto = false);
    BinaryArrayResult fetchPvBinary(const QString &datasetId,
                                    const QVector<QPointF> &path,
                                    int slitWidth,
                                    const QString &sessionId);

    // ── S-02: Line-width maps ─────────────────────────────────────────────────
    /** POST /v1/spectral/linewidth/binary — FWHM + EW maps concatenated as two
     *  binary frames.  Parse with parseBinaryFrame() twice.
     *
     *  @param restFreqHz  Rest frequency in Hz.  Pass 0.0 (default) to omit
     *                     the field from the request — correct for velocity-axis
     *                     cubes.  Pass a positive value for frequency / wavelength
     *                     axes when velocity-unit output is required. */
    BackendLinewidthResult fetchLinewidthBinary(const QString &datasetId,
                                                int channelStart, int channelEnd,
                                                bool maskEnabled, float threshold,
                                                double restFreqHz = 0.0,
                                                /// True → the backend's vectorised path
                                                /// (moment-2 dispersion for FWHM) instead
                                                /// of one scipy curve_fit per pixel. The
                                                /// endpoint has always accepted it; the
                                                /// desktop never sent it, so every map
                                                /// paid for ~10⁶ fits (audit).
                                                bool fast = false);

    /** POST /v1/tasks/linewidth, followed to its end (issue #1011): the same maps as
     *  fetchLinewidthBinary(), as a task that has no time limit and that @p control
     *  can cancel (the backend stops the fits). Falls back to fetchLinewidthBinary()
     *  only on a backend without the task route. Blocks: call it on a worker thread. */
    BackendLinewidthResult fetchLinewidthFollowingTask(const QString &datasetId,
                                                       int channelStart, int channelEnd,
                                                       bool maskEnabled, float threshold,
                                                       double restFreqHz, bool fast,
                                                       visivo::BackendTaskControl *control);
    BackendTaskCreateResult createLinewidthTask(const QString &datasetId, int channelStart,
                                                int channelEnd, bool maskEnabled,
                                                float threshold, double restFreqHz,
                                                bool fast) const;
    /// The body both line-width routes take (/v1/spectral/linewidth, /v1/tasks/linewidth).
    /// @p threshold is already in the file's own unit.
    static QJsonObject linewidthRequestBody(const QString &datasetId, int channelStart,
                                            int channelEnd, bool maskEnabled, double threshold,
                                            double restFreqHz, bool fast);
    /// The result object of a completed linewidth task, in the shape of the binary
    /// route's answer: two frames, the units, and the blank-pixel notes joined by " | ".
    static BackendLinewidthResult parseLinewidthTaskResult(const QJsonObject &result);

    /** GET /v1/analysis/cube-stats/{dataset_id} — whole-cube statistics (min/max/mean/median/
     *  std/rms/sum + counts) computed on the FULL-resolution cube out-of-core. The desktop
     *  client only holds a decimated preview, so its own 3-D stats are approximate; this is
     *  the authoritative set. Cached backend-side per file. */
    BackendCubeStatsResult fetchCubeStats(const QString &datasetId);

    /** POST /v1/assistant/query — ask the scientific copilot a natural-language
     *  question. Every quantitative claim is backed by a recorded tool call
     *  (provenance) and a reproducibility script. When no LLM provider is wired
     *  server-side the answer explains how to enable one; ``configured`` is then
     *  false but the call still succeeds. ``datasetId`` may be empty. */
    BackendAssistantResult assistantQuery(const QString &question,
                                          const QString &datasetId,
                                          const QJsonArray &history = {});

    /** Parse a /v1/assistant/query (or the streamed ``result`` event) JSON body
     *  into a BackendAssistantResult. Shared by the blocking and streaming
     *  paths so both interpret the answer/tool-calls/actions identically. */
    static BackendAssistantResult parseAssistantResult(const QJsonObject &o);

    /** POST /v1/assistant/config — choose the copilot LLM back-end for this
     *  session. @p body is built by CopilotChoice::configBody: ``reset`` alone
     *  for the server's own configuration, or every provider field for an
     *  explicit choice. Keys are held in server memory only. */
    BackendAssistantConfigResult setAssistantConfig(const QJsonObject &body);
    /** Parse the /v1/assistant/config response body. */
    static BackendAssistantConfigResult parseAssistantConfig(const QJsonObject &o);

    /** GET /v1/assistant/status — the provider this session uses and, when
     *  the backend knows, why it cannot answer (``problem``). */
    BackendAssistantStatusResult assistantStatus();
    /** Parse the /v1/assistant/status response body. */
    static BackendAssistantStatusResult parseAssistantStatus(const QJsonObject &o);

    // ── S-03: Baseline subtraction ────────────────────────────────────────────
    /** POST /v1/spectral/baseline/{session_id}/{dataset_id} — subtract a baseline
     *  and register the result as a new session dataset.
     *  @param method        "polynomial" (default) or "median"
     *  @param lineFreeRanges  channel ranges [[start,end],…] to use for the fit */
    BackendBaselineResult requestBaseline(const QString &datasetId,
                                          int channelStart, int channelEnd,
                                          int polyOrder,
                                          const QString &method = QStringLiteral("polynomial"),
                                          const QVector<QPair<int,int>> &lineFreeRanges = {});

    // ── Sub-cube extraction (crop ROI → Workspace Exports) ────────────────────
    /** POST /v1/cube/save_subregion — write a cropped FITS sub-cube into
     *  the persistent Workspace Exports dir and register it as a new
     *  dataset in the current session. WCS is preserved (CRPIX shifted).
     *  Inclusive 0-indexed bounds. @p outputBasename is optional; an
     *  empty value lets the backend synthesise a name from source+range.
     *  @p displayUnit (issue #582): the brightness unit the file is written in,
     *  one the cube offers; empty is the file's own. */
    BackendSaveSubregionResult saveCubeSubregion(const QString &datasetId,
                                                  int x0, int x1,
                                                  int y0, int y1,
                                                  int z0, int z1,
                                                  const QString &outputBasename = {},
                                                  const QString &displayUnit = {});

    /** POST /v1/cube/mask — blank (NaN) the voxels inside or outside a 3-D box,
     *  keeping FULL cube dimensions + WCS, and register the masked cube as a new
     *  dataset in the current session. @p mode is "blank_inside" (remove the box)
     *  or "blank_outside" (isolate the box). Inclusive 0-indexed bounds. Reuses
     *  the save-subregion result shape (same fields). */
    BackendSaveSubregionResult maskCubeRegion(const QString &datasetId,
                                              int x0, int x1,
                                              int y0, int y1,
                                              int z0, int z1,
                                              const QString &mode,
                                              const QString &outputBasename = {});

    /** POST /v1/cube/save_channel_2d — extract a single channel of the cube
     *  and write it as a **standalone 2-D FITS image** (NAXIS=2, no
     *  degenerate spectral axis). The result is registered as a new ``image``
     *  dataset on the backend session and lands in the Workspace Exports dir.
     *  Used by the Stokes / spectral-index / Faraday-RM workflows when you
     *  need several single-frequency 2-D maps from one or more cubes. */
    /** POST /v1/exports/save_map_2d — persist a 2-D map THIS client computed
     *  as a FITS in Workspace Exports.
     *
     *  The generic export. saveCubeChannelAs2dFits() and saveMomentFits() send
     *  a recipe and let the service re-derive the pixels, which only works for
     *  a product the service knows how to recompute; everything else the cube
     *  viewer produces (polarised intensity, position angle, Faraday depth,
     *  line-width) is finished pixels, and this is how it gets out.
     *
     *  @param sourceDatasetId the dataset the map derives from — the source of
     *                         its celestial WCS, which is built service-side.
     *  @param pixels          row-major float32 LE, width × height.
     *  @param bunit           the map's own unit (a position angle is in
     *                         degrees whatever the cube was measured in).
     *  @param history         provenance, written as FITS HISTORY cards.
     *  @param regionOrigin    pixel origin when the map covers a sub-region;
     *                         null for a full-field map. */
    BackendSaveChannel2dResult saveMap2dToWorkspace(
            const QString &sourceDatasetId,
            const QByteArray &pixels, int width, int height,
            const QString &outputBasename,
            const QString &bunit = {},
            const QStringList &history = {},
            const QPoint &regionOrigin = {});

    /** @p axis "z" (a channel) or, on a simulation volume (issue #524), "x" or
     *  "y"; @p physical writes the values and axes in physical units, the
     *  factors recorded in the header. */
    BackendSaveChannel2dResult saveCubeChannelAs2dFits(const QString &datasetId,
                                                        int channel,
                                                        const QString &outputBasename = {},
                                                        const QString &axis = QStringLiteral("z"),
                                                        bool physical = false,
                                                        const QString &displayUnit = {});

    // ── Dynamic-spectrum analysis ────────────────────────────────────────────
    /** POST /v1/dynspec/dedisperse — incoherent dedispersion at the given
     *  DM (pc cm⁻³); writes a new 2-D dynspec FITS to the workspace and
     *  registers it as a new session dataset. ``refFreqMhz=0`` lets the
     *  backend pick the top of the band. */
    BackendDynspecDedisperseResult dedisperseDynspec(const QString &datasetId,
                                                      double dmPcCm3,
                                                      double refFreqMhz = 0.0,
                                                      const QString &outputBasename = {});

    /** POST /v1/dynspec/pulse_profile — fold the frequency-averaged time
     *  series at @p periodS and return the phase profile as in-memory
     *  arrays (no file written). ``dmPcCm3>0`` triggers in-memory
     *  dedispersion before folding. Frequency band selection via
     *  ``freqStartMhz/freqEndMhz`` (set 0 for the full band). */
    BackendDynspecPulseProfileResult pulseProfile(const QString &datasetId,
                                                   double periodS,
                                                   int nBins = 64,
                                                   double dmPcCm3 = 0.0,
                                                   double freqStartMhz = 0.0,
                                                   double freqEndMhz = 0.0);

    /** POST /v1/dynspec/rfi_mask — generate a σ-clipped RFI mask. ``axis``
     *  is either ``"channel"`` (clip across time, per channel) or
     *  ``"time"`` (clip across frequency, per time sample). Result is a
     *  uint8 FITS in the workspace registered as a new ``dynspec``
     *  dataset that can be opened as a layer over the source. */
    BackendDynspecRfiMaskResult rfiMask(const QString &datasetId,
                                         double nSigma = 5.0,
                                         const QString &axis = QStringLiteral("channel"),
                                         const QString &outputBasename = {});

    // ── Moment map → Workspace Exports ────────────────────────────────────────
    /** POST /v1/products/moment_fits — compute the requested moment and
     *  persist it as a 2-D FITS file in the Workspace Exports dir
     *  (celestial WCS + BUNIT). @p outputBasename optional; default is
     *  synthesised from source + order. */
    /// POST /v1/image/filter — Gaussian smoothing and/or an integer regrid of a
    /// FITS file, written as a new file in the workspace. Either step may be
    /// skipped (FWHM 0, factor 1), but not both.
    /// GET /v1/vlkb/tap/presets — the named catalogue queries.
    BackendVlkbPresetsResult vlkbTapPresets() const;

    /// POST /v1/vlkb/tap — run a preset over a Galactic box, or an ADQL
    /// statement, and save the result as a catalogue.
    BackendVlkbTapResult vlkbTapQuery(const QString &preset, const QString &query,
                                      double glonMin, double glonMax, double glatMin,
                                      double glatMax, const QString &band, int maxRows,
                                      const QString &outputBasename = QString()) const;

    /// GET /v1/hips/hips2fits/surveys — the starting survey list and the
    /// enumerations the service accepts.
    BackendHips2FitsOptions hips2fitsOptions() const;

    /// POST /v1/hips/hips2fits — cut a FITS (or a picture) out of a HiPS survey
    /// into the workspace.
    BackendHips2FitsResult hips2fits(const QVariantMap &parameters) const;

    /// GET /v1/resolve/cone_search/services — a few known endpoints.
    QList<BackendConeSearchService> coneSearchServices() const;

    /// POST /v1/resolve/cone_search — a VO Simple Cone Search, saved as CSV.
    BackendConeSearchResult coneSearch(const QString &serviceUrl, double ra, double dec,
                                       double radiusDeg, int verbosity,
                                       const QString &outputBasename = QString()) const;

    /// POST /v1/alma/search — the ALMA archive's images and cubes (an ObsCore
    /// TAP query run by the backend): by name or position, band and frequency.
    visivo::alma::SearchResult almaSearch(const visivo::alma::SearchRequest &request) const;

    /// POST /v1/alma/products — the image and cube files of one observation
    /// (its DataLink), each with its size and whether the archive can cut it.
    visivo::alma::ProductList almaProducts(const QString &datalinkUrl) const;

    /// POST /v1/alma/preview — a PNG quick-look of a small image product, drawn
    /// on the backend. Empty with @p error set when there is none (a cube, a
    /// product over the preview limit, the archive not answering).
    QByteArray almaPreview(const visivo::alma::Product &product, QString &error) const;

    /// POST /v1/tasks/alma_fetch followed to its end: the product brought to the
    /// BACKEND, whole or as a SODA cutout, its progress (the archive's bytes
    /// read) in @p control, whose abort sends DELETE /v1/tasks/{id}. Blocks:
    /// call it on a worker thread. The result's path is on the backend.
    visivo::alma::FetchResult almaFetchFollowingTask(
            const visivo::alma::Product &product,
            const std::optional<visivo::alma::Cutout> &cutout,
            visivo::BackendTaskControl *control) const;

    /// POST /v1/files/header/patch — apply header edits to a COPY of the file
    /// in the workspace, and report what the result's WCS amounts to.
    BackendHeaderPatchResult patchFitsHeader(const QString &path,
                                             const QList<BackendHeaderCardEdit> &cards,
                                             const QStringList &remove,
                                             const QString &outputBasename = QString());

    BackendFilterFitsResult filterFits(const QString &path, double smoothFwhmPixels,
                                       int regridFactor, const QString &combine,
                                       const QString &outputBasename = QString());

    BackendSavePvFitsResult savePvFits(const QString &datasetId,
                                       const std::vector<std::array<double, 2>> &vertices,
                                       int widthPixels,
                                       const QString &outputBasename = {},
                                       const BackendSpectralChoice &spectral = {},
                                       const BackendSpectralRange &range = {});

    BackendSaveMomentFitsResult saveMomentFits(const QString &datasetId,
                                                int order,
                                                int channelStart, int channelEnd,
                                                bool maskEnabled,
                                                double thresholdValue,
                                                const QString &outputBasename = {},
                                                bool thresholdAuto = false,
                                                const BackendSpectralChoice &spectral = {});
    /** POST /v1/tasks/moment_fits — the same request as saveMomentFits(), as a
     *  task; its result is the /v1/products/moment_fits payload. */
    BackendTaskCreateResult createMomentFitsTask(const QString &datasetId, int order,
                                                 int channelStart, int channelEnd,
                                                 bool maskEnabled, double thresholdValue,
                                                 const QString &outputBasename,
                                                 bool thresholdAuto,
                                                 const BackendSpectralChoice &spectral = {}) const;
    /** Export a moment as FITS through the task route, followed to its end
     *  (no time limit; @p control aborts it and cancels the task). Falls back
     *  to the synchronous saveMomentFits() only on a backend without the task
     *  route. Blocks: call it on a worker thread. */
    BackendSaveMomentFitsResult exportMomentFitsFollowingTask(
            const QString &datasetId, int order, int channelStart, int channelEnd,
            bool maskEnabled, double thresholdValue, const QString &outputBasename,
            bool thresholdAuto, visivo::BackendTaskControl *control,
            const BackendSpectralChoice &spectral = {});

    // ── Workspace Exports management ──────────────────────────────────────────
    /** POST /v1/exports/copy_dataset — copy a dataset's FITS file into
     *  the Workspace Exports dir. Useful for 2-D images. @p displayUnit (issue
     *  #582): the brightness unit the copy is written in, one the file offers;
     *  empty is the file's own. With @p unitIfOffered the unit is applied only when
     *  the file offers it, and otherwise the copy keeps its own (result.writtenUnit
     *  says which it is). */
    BackendWorkspaceDeleteResult copyDatasetToWorkspace(const QString &datasetId,
                                                         const QString &basename,
                                                         const QString &displayUnit = {},
                                                         bool unitIfOffered = false);
    /** GET /v1/exports/list — enumerate the workspace contents, newest first. */
    BackendWorkspaceExportsList listExports();
    /** DELETE /v1/exports/{filename} — remove a workspace artefact. */
    BackendWorkspaceDeleteResult deleteExport(const QString &filename);
    /** GET /v1/exports/download?filename=… — stream an artefact back and
     *  write it to @p localPath. Returns true on success; @p error is
     *  populated on failure. Synchronous (callers typically run it
     *  inside a QtConcurrent task). The file is written whole or not at
     *  all: an existing @p localPath is replaced only on success, never
     *  after @p abort was set (then @p error is "cancelled"). */
    bool downloadExport(const QString &filename,
                        const QString &localPath,
                        QString &error,
                        const std::atomic_bool *abort = nullptr);

    // ── S-04: Spectral stacking ───────────────────────────────────────────────
    /** POST /v1/spectral/stack — stack N cubes into a 1-D spectrum, with the spectral axis and
     *  brightness unit of the first cube (the reference) so the spectrum can be labelled.
     *  @param datasetIds  Dataset IDs already opened in this session.
     *  @param method      "mean", "median", or "weighted_mean".
     *  @param weights     Optional per-cube weights (used only for weighted_mean).
     *  @param weightBy    "uniform", "rms", or "peak" (auto-weights for weighted_mean). */
    BackendStackResult fetchStack(const QStringList &datasetIds,
                                   const QString &method = QStringLiteral("mean"),
                                   const QVector<double> &weights = {},
                                   const QString &weightBy = QStringLiteral("uniform"));
    /** POST /v1/tasks/stack_cube — the same cubes combined voxel by voxel into one cube in
     *  Workspace Exports, as a task (chunked and out of core on the backend). A shape or grid
     *  that differs is refused at once with the reason (the create answers 422). */
    BackendTaskCreateResult createStackCubeTask(const QStringList &datasetIds,
                                                const QString &method,
                                                const QVector<double> &weights,
                                                const QString &weightBy) const;
    /** Stack into a cube through the task route, followed to its end (@p control aborts it and
     *  cancels the task). There is no synchronous fallback: a backend without the route says
     *  so. Blocks: call it on a worker thread. */
    BackendStackCubeResult stackCubeFollowingTask(const QStringList &datasetIds,
                                                  const QString &method,
                                                  const QVector<double> &weights,
                                                  const QString &weightBy,
                                                  visivo::BackendTaskControl *control);

    // ── S-05: SoFiA-2 source finding ──────────────────────────────────────────
    /** POST /v1/sourcefind/{dataset_id} — run SoFiA-2 on the cube.
     *  Returns 503 if sofia2 is not on PATH (check result.error). */
    BackendSourceFindResult runSourceFind(const QString &datasetId,
                                           const QVariantMap &sofiaParams = {});

    /** POST /v1/spectral/probe — spectrum at a single pixel, computed on the
     *  node. Lets the profiler work on multi-GB remote cubes without pulling
     *  the whole cube to the client. */
    BackendSpectrumResult spectralProbe(const QString &datasetId,
                                         double x, double y) const;

    /** POST /v1/spectral/aperture — mean spectrum over a circular aperture
     *  (radius in pixels), computed on the node. */
    /** POST /v1/spectral/axis: the cube's spectral axis, one value per channel,
     *  as @p quantity ("native", "frequency", "vrad", "vopt") in @p frame
     *  ("native" or a SPECSYS name); @p restFreqHz > 0 replaces the header's.
     *  Blocks: call it on a worker. */
    BackendSpectralAxisResult spectralAxisTable(const QString &datasetId, const QString &quantity,
                                                const QString &frame, double restFreqHz,
                                                const QString &unit = QStringLiteral("native")) const;
    /** POST /v1/spectral/region: the mean spectrum over every pixel of a
     *  canonical image-frame region (full-resolution pixels), read from the
     *  file in blocks (issue #499). Blocks: call it on a worker. */
    BackendSpectrumResult spectralRegion(const QString &datasetId,
                                         const QJsonObject &region) const;
    BackendSpectrumResult spectralAperture(const QString &datasetId,
                                            double x, double y,
                                            double radiusPixels = 3.0) const;

    // ── Binary frame parsing ──────────────────────────────────────────────────
    /** Parse one Visivo binary frame starting at \c offset into \c payload.
     *  Fills \c result and advances \c offset by 12 + rows*cols*4 bytes. */
    static bool parseBinaryFrame(const QByteArray &payload, int &offset,
                                  BinaryArrayResult &result);

    // ── A-01: Aperture photometry ─────────────────────────────────────────────
    /** POST /v1/photometry/aperture/{dataset_id} */
    BackendAperturePhotometryResult requestAperturePhotometry(
            const QString &datasetId,
            double raDeg, double decDeg,
            double apertureArcsec,
            double annulusInnerArcsec,
            double annulusOuterArcsec,
            int channel = -1);

    // ── VLKB multi-cutout ────────────────────────────────────────────────────
    /** POST /v1/vlkb/mcutout/submit — one asynchronous job for a batch. */
    BackendMcutoutSubmitResult submitVlkbMcutout(const QVector<BackendMcutoutItem> &items,
                                                 const QString &serviceUrl,
                                                 const QString &bearer) const;

    /** POST /v1/vlkb/mcutout/phase — where the job has got to (starts a HELD one). */
    BackendMcutoutPhaseResult vlkbMcutoutPhase(const QString &jobId, const QString &serviceUrl,
                                               const QString &bearer) const;

    /** POST /v1/vlkb/mcutout/abort — stop a running job on the archive. */
    BackendMcutoutPhaseResult vlkbMcutoutAbort(const QString &jobId, const QString &serviceUrl,
                                               const QString &bearer) const;

    /** POST /v1/vlkb/mcutout/report — per-dataset outcome, in submission order. */
    BackendMcutoutReportResult vlkbMcutoutReport(const QString &jobId, const QString &serviceUrl,
                                                 const QString &bearer) const;

    /** POST /v1/vlkb/mcutout/fetch — download and unpack the results. */
    BackendMcutoutFetchResult vlkbMcutoutFetch(const QString &jobId, const QString &serviceUrl,
                                               const QString &bearer) const;

    // ── Simulation snapshots (AREPO) ─────────────────────────────────────────
    /** POST /v1/simulations/arepo/inspect — HDF5 tree, box size, particle types. */
    BackendArepoInspectResult inspectArepoSnapshot(const QString &path) const;

    /** POST /v1/simulations/arepo/plan — the grid a level+window would produce. */
    BackendArepoPlan planArepoExtraction(const QString &path, int level,
                                         const QVector<double> &windowKpc,
                                         const QVector<double> &offsetKpc) const;

    /** POST /v1/simulations/arepo/extract — resample to a uniform cube per field. */
    BackendArepoExtractResult extractArepoCubes(const QString &path, int level,
                                                const QString &particle,
                                                const QStringList &fields,
                                                const QVector<double> &windowKpc,
                                                const QVector<double> &offsetKpc) const;

    /** POST /v1/simulations/pluto/cartesian/plan — the grid the Cartesian view of a
     *  PLUTO output (polar, cylindrical, spherical, stretched) would have (#527). */
    visivo::plutoview::Plan planPlutoCartesian(const QString &path, qint64 maxVoxels,
                                               bool mirror) const;

    /** POST /v1/simulations/pluto/cartesian — resample the output onto a uniform
     *  Cartesian grid, one FITS per variable (all of them when @p allVariables). */
    visivo::plutoview::Result extractPlutoCartesian(const QString &path, qint64 maxVoxels,
                                                    bool mirror, bool allVariables) const;

    /** POST /v1/simulations/amr/plan — the uniform cube of one field of an AMR
     *  output (RAMSES, or a code read through yt): level, grid, cost, whether it
     *  fits, and the finest level inside a region (#550). */
    visivo::amrview::Plan planAmrUniform(const QString &path, const QString &field, int level,
                                         const visivo::amrview::Region &region,
                                         qint64 maxVoxels) const;

    /** POST /v1/simulations/amr/uniform — resample the field onto a uniform grid, a
     *  FITS cube on the backend. @p level < 0: the finest level that fits. */
    visivo::amrview::Result extractAmrUniform(const QString &path, const QString &field,
                                              int level, const visivo::amrview::Region &region,
                                              qint64 maxVoxels) const;

    /** POST /v1/simulations/amr/level-map — the refinement level of the cells the
     *  plane @p axis ("x", "y", "z") = @p coordinate (the cube's own axes) cuts. */
    visivo::amrview::LevelMap amrLevelMap(const QString &path, const QString &axis,
                                          double coordinate, int maxRects) const;

    // ── SED fitting ──────────────────────────────────────────────────────────
    /** POST /v1/sed/fit — greybody fit of a source's photometry. */
    BackendSedFitResult requestSedFit(const BackendSedFitRequest &request) const;

    /** POST /v1/sed/models — fit against the VLKB grid of theoretical models. */
    BackendSedModelsResult requestSedModels(const QVector<BackendSedPoint> &points,
                                            double distancePc, double prefilter,
                                            double weightMidIr, double weightFarIr,
                                            double weightSubmm, double deltaChi2,
                                            const QString &serviceUrl,
                                            const QString &sourceLabel) const;

    /** GET /v1/sed/defaults — the fit ranges the backend suggests. */
    BackendSedDefaults requestSedDefaults() const;

    // ── A-02: 2-D Gaussian source fitting ────────────────────────────────────
    /** POST /v1/photometry/gaussfit/{dataset_id} */
    BackendGaussFit2DResult requestGaussFit2D(
            const QString &datasetId,
            double raDeg, double decDeg,
            double boxArcsec,
            int channel = -1);

    /** POST /v1/photometry/image_fit/{dataset_id}: several Gaussian components
     *  fitted to a region of an image (issue #493). Runs on the backend, on the
     *  region only, so it works with Remote and on very large images. */
    visivo::imagefit::Result requestImageFit(const QString &datasetId,
                                             const visivo::imagefit::Request &request);

    // ── A-03: WCS reprojection ────────────────────────────────────────────────
    /** POST /v1/astrometry/reproject/{dataset_id}
     *  @param targetWcs   FITS header key→value pairs for the target WCS.
     *  @param targetShape [ny, nx] of the output grid. */
    BackendReprojectResult requestReproject(
            const QString &datasetId,
            const QVariantMap &targetWcs,
            int targetNy, int targetNx,
            int order = 1);
    /** The same route, with the target given as a dataset: the map is
     *  reprojected onto the celestial grid of @p referenceDatasetId (a cube's
     *  sky plane), read from its file on the backend, so the result has the
     *  cube's width and height and pixel (x, y) is the cube's (x, y). Both
     *  datasets must be open in this client's session. */
    BackendReprojectResult requestReprojectOnto(
            const QString &datasetId,
            const QString &referenceDatasetId,
            int order = 1);

    // ── A-04: Catalogue cross-match ───────────────────────────────────────────
    /** GET /v1/astrometry/crossmatch/{dataset_id}
     *  @param catalogue  "simbad", "2MASS", "NVSS", or "FIRST". */
    BackendCrossmatchResult requestCrossmatch(
            const QString &datasetId,
            double radiusArcsec = 60.0,
            const QString &catalogue = QStringLiteral("simbad"));
    /// The route's answer as a result (public so the parsing is tested without a server).
    static BackendCrossmatchResult parseCrossmatch(const QByteArray &raw);

    // ── P-01: Stokes plane extraction ─────────────────────────────────────────
    /** GET /v1/stokes/{dataset_id}/binary?plane=I&channel=0
     *  Returns the Stokes plane as a binary frame (float32 LE). */
    BackendStokesPlaneResult requestStokesPlane(
            const QString &datasetId,
            const QString &plane = QStringLiteral("I"),
            int channel = 0,
            const QString &companionDatasetId = {});

    // ── P-02: Polarised intensity and angle ───────────────────────────────────
    /** POST /v1/polarisation/pi/result/binary
     *  Returns PI and PA maps as two concatenated binary frames. */
    BackendPolarisationPiResult requestPolarisationPi(
            const QString &datasetId,
            int channel = 0,
            const QVector<int> &lineFreeChannels = {},
            const BackendStokesCompanionIds &companions = {});

    // ── P-03: Rotation Measure synthesis ──────────────────────────────────────
    /** POST /v1/polarisation/rmsynthesis/{dataset_id}/binary
     *  Returns the FDF cube |F(φ)| as a binary frame (nPhi*ny rows × nx cols float32).
     *  @param phiRange  [phi_min, phi_max] in rad/m².
     *  @param dPhi      φ step in rad/m². */
    /** @param companions  Q/U dataset ids when the primary carries neither.
     *  @param peakOnly     Ask for the peak-|F| and peak-φ maps instead of the
     *                      whole dispersion cube. On a survey-sized image the
     *                      cube is terabytes and the server refuses it, so this
     *                      is the mode the viewer uses.
     *  @param region       (x0, y0, w, h) in pixels; whole image when null. */
    BackendRmSynthesisResult requestRmSynthesis(
            const QString &datasetId,
            double phiMin = -100.0,
            double phiMax = 100.0,
            double dPhi = 1.0,
            const BackendStokesCompanionIds &companions = {},
            bool peakOnly = false,
            const QRect &region = {});

    // ── C-01: Angular power spectrum ──────────────────────────────────────────
    /** POST /v1/cosmology/angular_power/{dataset_id} */
    BackendAngularPowerResult requestAngularPower(
            const QString &datasetId,
            int channel = 0,
            int nBins = 64);
    static BackendAngularPowerResult parseAngularPowerObject(const QJsonObject &object);

    // ── C-03: Skeleton / void detection ───────────────────────────────────────
    /** POST /v1/analysis/skeleton/{dataset_id} — the JSON form, because it is
     *  the one that says which threshold was applied when the server chose it,
     *  which a reproducible record needs. */
    BackendSkeletonResult requestSkeleton(const QString &datasetId,
                                          const BackendSkeletonRequest &request);
    /// The request body, under the route's field names (unit-tested).
    static QJsonObject skeletonRequestBody(const BackendSkeletonRequest &request);
    static BackendSkeletonResult parseSkeletonObject(const QJsonObject &object);

    // ── R-01: CARTA script export — RETIRED (feature removed). ────────────────

    // ── R-02: PROV-JSON provenance ────────────────────────────────────────────
    /** GET /v1/reproducibility/provenance */
    BackendProvJsonResult requestProvJson();

    // ── R-03: Parameter snapshots ─────────────────────────────────────────────
    /** GET /v1/reproducibility/snapshots — list all recorded snapshots. */
    BackendSnapshotListResult listSnapshots();
    /** POST /v1/reproducibility/snapshots — record a parameter snapshot. */
    BackendSnapshotListResult recordSnapshot(
            const QString &operation,
            const QString &datasetId = {},
            const QVariantMap &params = {});

private:
    /// One binary POST as the hand-rolled binary routes send it, safe to run
    /// on any thread (see binaryPoster).
    struct BinaryReply
    {
        bool ok{ false };       ///< HTTP 200 and no transport error
        int status{ 0 };
        QMap<QByteArray, QByteArray> headers;   ///< names in lower case
        QByteArray body;
        QString error;
    };
    using BinaryPoster = std::function<BinaryReply(const QString &path, const QJsonObject &body)>;
    /// A function that POSTs a JSON body to a binary route of this backend
    /// with this client's identity (token, session), on whichever thread calls
    /// it, through that thread's own network manager. The identity is
    /// resolved here, once, so several workers can send at the same time
    /// without touching this object (the z-slabs of requestSubvolume, the
    /// blocks of a refined 3-D view).
    BinaryPoster binaryPoster() const;

    /// createDecompressTask's request itself, on the calling thread.
    BackendTaskCreateResult postDecompressTask(const QString &path) const;

    /** Build a QNetworkRequest with auth + session headers pre-applied. */
    QNetworkRequest buildRequest(const QUrl &url) const;

    /// @p abort, when given, is watched while the reply is out: set, the
    /// request is dropped at once with an error (no 401 retry).
    /// @p statusOut, when given, gets the HTTP status (0 = no answer).
    QByteArray performGet(const QUrl &url, QString &error,
                          const std::atomic_bool *abort = nullptr,
                          int *statusOut = nullptr) const;
    /// performPost, retrying while the backend answers 429 (5 attempts, 4 sleeps
    /// of 0.5 / 1 / 2 / 4 s — about 7.5 s of backoff on top of the server's own
    /// bounded wait for a compute slot).
    ///
    /// A 429 from this backend is admission control — "all this session's
    /// compute slots are busy" — not a failure: the server itself already waits
    /// for a slot, and the tasks holding them finish. Treating it as fatal
    /// turned one click on Isosurface over a large cube into "too many
    /// requests". Callers on a worker thread use this for the heavy compute
    /// endpoints; the wait is a plain sleep, so it must NOT be called on the GUI
    /// thread. On the last attempt the raw JSON body is replaced with a sentence
    /// that says the backend is busy.
    QByteArray performPostRetryingBackpressure(const QUrl &url, const QJsonDocument &body,
                                               QString &error,
                                               QMap<QString, QString> *responseHeaders = nullptr,
                                               int attempts = 5,
                                               int firstDelayMs = 500) const;

    /// DELETE m_baseUrl + @p path, bounded by @p timeoutMs (0: 15 s), on this
    /// thread's manager; @p raw is the answer. True when it was answered 2xx.
    bool sendBoundedDelete(const QString &path, int timeoutMs, QByteArray &raw,
                           QString &error) const;

    QByteArray performPost(const QUrl &url, const QJsonDocument &body, QString &error,
                           QMap<QString, QString> *responseHeaders = nullptr,
                           int *statusOut = nullptr,
                           /// False on a 429 retry: the "started" line belongs to the
                           /// attempt the user triggered, not to each retry of it.
                           bool announceStart = true,
                           /// As performGet's: set, the reply is dropped at once
                           /// (no 401 retry), so a cancelled caller's worker
                           /// thread is free again.
                           const std::atomic_bool *abort = nullptr) const;
    std::chrono::milliseconds requestTimeoutFor(const QUrl &url) const;

    static QByteArray decodePayload(const QJsonObject &object, const QString &base64Field,
                                    const QString &compressionField, QString &error);

    QString m_baseUrl;
    QString m_token;
    QString m_sessionId;
    bool m_useRememberedVbtByteOrder{ true };   ///< issue #165
    bool m_patientOpen{ false };

    static QString s_defaultSessionId;
    /// Minted sessions are cached per (base URL + token): a session belongs to one
    /// identity, so a token rotation must mint again.
    static QHash<QString, QString> s_minted;      ///< key → session id
    /// Identities (mintKey) that answered but gave us no session — 401, 429, 5xx.
    /// Once a backend has ANSWERED we pin THAT identity to the locally generated
    /// default id for the rest of the run: silently switching session ids later
    /// would split the user's datasets across two backend sessions. Scoped per
    /// identity so one token's 401/429 does not disable minting for another.
    /// A backend that never answered is NOT pinned — nothing was stored there.
    static QSet<QString> s_mintPinnedToDefault;
    /// Base URLs whose /v1/sessions/new does not exist (404/405) — an older
    /// backend. That verdict is a property of the server, so it IS base-wide.
    static QSet<QString> s_mintUnsupportedBase;
    /// Old-token → effective-token aliases per base URL, recorded when the mint's
    /// POST had to fall back to a refreshed token. Without it a caller still
    /// holding the old token misses the cache and mints a spare session on every
    /// request. Key is mintKey(baseUrl, oldToken); value is the effective token.
    static QHash<QString, QString> s_tokenAlias;
    /// Follows s_tokenAlias to the identity a lookup should really use.
    /// Caller must hold s_sessionMutex.
    static QString resolvedToken(const QString &baseUrl, const QString &token);
    static QMutex s_sessionMutex;                 ///< guards the maps above
    /// Serialises minting so concurrent callers make ONE request and then find the
    /// cached id. Held only across a single HTTP call, which is already bounded by
    /// the client's request timeout — hence no claim/reclaim bookkeeping.
    static QMutex s_mintMutex;
    static QString mintKey(const QString &baseUrl, const QString &token);
};

#endif
