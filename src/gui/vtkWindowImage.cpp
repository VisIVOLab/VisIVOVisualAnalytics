#include "vtkWindowImage.h"
#include "ReadoutLabel.h"
#include "WindowCloseShortcut.h"
#include "app/CubeLayerPlane.h"
#include "app/DatasetName.h"
#include "app/PlutoCartesianView.h"
#include "Settings.h"
#include "StatusMessageRoom.h"
#include "ui_vtkWindowImage.h"
#include "CubeWcsUtil.h"
#include "CubeViewportGeometry.h"

#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "CatalogueTableModel.h"
#include "ColorMaps.h"
#include "ColormapIcon.h"
#include "ColourMapPicker.h"
#include "CatalogueOverlayUtils.h"
#include "DiagnosticsWindow.h"
#include "ImageLayerController.h"
#include "FilterFitsDialog.h"
#include "LayerSourceChoice.h"
#include "LayerCardDelegate.h"
#include "ImageLayerImportService.h"
#include "ImageLayerLoadTask.h"
#include "app/DatasetRelease.h"
#include "LUTCustomizerDialog.h"
#include "LayerListModel.h"
#include "ProfileWidget.h"
#include "RemoteFileBrowserDialog.h"
#include "qcustomplot.h"
#include "SidebarPanel.h"
#include "theme/SegmentedToggle.h"
#include "app/ThumbnailCache.h"
#include "theme/DockWidgets.h"
#include "theme/VisivoTheme.h"
#include "BrightnessUnitControl.h"
#include "DatasetBeamControl.h"
#include "DatasetUnitControl.h"
#include "LutColourBar.h"
#include "InspectorPanel.h"
#include "RegionSessionController.h"
#include "ProductOrigin.h"
#include "SessionDataTree.h"
#include "WorkspaceChrome.h"
#include "ProductRegistry.h"
#include "ToolResultDialog.h"
#include <QKeyEvent>
#include "vtkInteractorStyleProfile.h"
#include "ImageLayerContext.h"
#include "DrawingToolInteractorStyle.h"
#include "LutWindowLevelStyle.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <vtkCamera.h>
#include <vtkAxisActor2D.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageSlice.h>
#include <vtkImageStack.h>
#include <vtkInteractorStyleImage.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkCellArray.h>
#include <vtkPolyData.h>
#include "vtkFITSReader.h"
#include <vtkContourFilter.h>
#include <vtkFlyingEdges2D.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDebug>
#include <QKeySequence>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QUrl>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QPushButton>
#include <QTableWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMetaObject>
#include <QAbstractButton>
#include <QMessageBox>
#include <QPointer>
#include <QSignalBlocker>
#include <QPlainTextEdit>
#include <QDialog>
#include <QSlider>
#include <QStringList>
#include <QToolBar>
#include <QToolButton>
#include <QTableView>
#include <QVBoxLayout>
#include <QThreadPool>
#include <QtConcurrentRun>

#include "AstroUtils.h"
#include "vtkWindowCube.h"
#include "vtk/ImageLod.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>
#include <QCoreApplication>
#include <QRandomGenerator>

using namespace Qt::StringLiterals;
using namespace CubeWcs;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)

namespace {

/// Returns at most the last two path segments of @p fullPath, preceded by "…/".
/// E.g. "/home/user/data/fits" → "…/data/fits".  Paths with ≤ 2 segments are
/// returned unchanged.

constexpr qint64 largeImagePixelThreshold = 25000000;
constexpr int initialAutoscaleTargetSamples = 250000;
constexpr double initialAutoscaleLowPercent = 1.0;
constexpr double initialAutoscaleHighPercent = 99.5;


bool isImageExtentUsable(vtkImageData *imageData)
{
    if (!imageData) {
        return false;
    }
    int extent[6];
    imageData->GetExtent(extent);
    return extent[1] > extent[0] && extent[3] > extent[2];
}

qint64 imagePixelCount(vtkImageData *imageData)
{
    if (!imageData) {
        return 0;
    }
    int extent[6];
    imageData->GetExtent(extent);
    const qint64 width = std::max(0, extent[1] - extent[0] + 1);
    const qint64 height = std::max(0, extent[3] - extent[2] + 1);
    return width * height;
}

double percentileFromSorted(const std::vector<double> &values, double percentile)
{
    if (values.empty()) {
        return 0.0;
    }
    const double clamped = std::clamp(percentile, 0.0, 100.0);
    const double rank = (clamped / 100.0) * static_cast<double>(values.size() - 1);
    const auto lowerIndex = static_cast<std::size_t>(std::floor(rank));
    const auto upperIndex = static_cast<std::size_t>(std::ceil(rank));
    if (lowerIndex == upperIndex) {
        return values[lowerIndex];
    }
    const double weight = rank - static_cast<double>(lowerIndex);
    return values[lowerIndex] * (1.0 - weight) + values[upperIndex] * weight;
}

double sampledPositiveFloor(vtkImageData *imageData, qint64 targetSamples = 250000)
{
    if (!imageData) {
        return 0.0;
    }

    int extent[6];
    imageData->GetExtent(extent);
    const int width = extent[1] - extent[0] + 1;
    const int height = extent[3] - extent[2] + 1;
    if (width <= 0 || height <= 0) {
        return 0.0;
    }

    const qint64 pixels = static_cast<qint64>(width) * static_cast<qint64>(height);
    const int stride =
            std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(pixels) / targetSamples))));
    std::vector<double> positives;
    positives.reserve(static_cast<std::size_t>(std::min<qint64>(pixels / stride, 32768)));
    for (int y = extent[2]; y <= extent[3]; y += stride) {
        for (int x = extent[0]; x <= extent[1]; x += stride) {
            const double value = imageData->GetScalarComponentAsDouble(x, y, 0, 0);
            if (std::isfinite(value) && value > 0.0) {
                positives.push_back(value);
            }
        }
    }

    if (positives.empty()) {
        return 0.0;
    }
    std::sort(positives.begin(), positives.end());
    return LutScale::logFloor(percentileFromSorted(positives, 1.0), positives.back());
}





void hideCustomWcsOverlay(vtkAxisActor2D *xAxis, vtkAxisActor2D *yAxis, vtkTextActor *xTitle,
                          vtkTextActor *yTitle,
                          const std::vector<vtkSmartPointer<vtkTextActor>> &xTicks,
                          const std::vector<vtkSmartPointer<vtkTextActor>> &yTicks)
{
    if (xAxis) {
        xAxis->VisibilityOff();
    }
    if (yAxis) {
        yAxis->VisibilityOff();
    }
    if (xTitle) {
        xTitle->VisibilityOff();
    }
    if (yTitle) {
        yTitle->VisibilityOff();
    }
    for (const auto &actor : xTicks) {
        if (actor) {
            actor->VisibilityOff();
        }
    }
    for (const auto &actor : yTicks) {
        if (actor) {
            actor->VisibilityOff();
        }
    }
}


enum class SanityLevel
{
    Ok,
    Warning,
    Unknown,
};

struct SanityReport
{
    SanityLevel level{ SanityLevel::Ok };
    QString summary;
    QString details;
};



double computeBlankFraction(vtkImageData *imageData)
{
    if (!imageData) {
        return 0.0;
    }
    int extent[6];
    imageData->GetExtent(extent);
    const qsizetype width  = extent[1] - extent[0] + 1;
    const qsizetype height = extent[3] - extent[2] + 1;
    const qsizetype depth  = std::max<qsizetype>(1, extent[5] - extent[4] + 1);
    const qsizetype total  = width * height * depth;
    if (total <= 0) {
        return 0.0;
    }

    // For huge images (e.g. 7500×7500 = 56 M pixels) a full scan with the
    // virtual GetScalarComponentAsDouble takes seconds and freezes the UI on
    // the preview→full swap. The blank fraction is only used to flag heavily
    // blanked images (≥ 20 %), so a stride-sampled estimate is more than
    // accurate enough — we target ~250 k samples regardless of image size.
    constexpr qsizetype targetSamples = 250'000;
    const qsizetype perPlane = std::max<qsizetype>(1, width * height);
    const int stride = std::max(1, static_cast<int>(
            std::ceil(std::sqrt(static_cast<double>(perPlane)
                                / std::max<double>(1.0, targetSamples)))));

    qsizetype blanked = 0;
    qsizetype sampled = 0;
    for (int z = extent[4]; z <= extent[5]; ++z) {
        for (int y = extent[2]; y <= extent[3]; y += stride) {
            for (int x = extent[0]; x <= extent[1]; x += stride) {
                ++sampled;
                if (!std::isfinite(imageData->GetScalarComponentAsDouble(x, y, z, 0))) {
                    ++blanked;
                }
            }
        }
    }
    if (sampled <= 0) {
        return 0.0;
    }
    return static_cast<double>(blanked) / static_cast<double>(sampled);
}

















SanityReport buildImageSanityReport(const std::array<QString, 3> &ctype,
                                    const std::array<QString, 3> &cunit,
                                    const std::array<double, 3> &crval,
                                    const std::array<double, 3> &crpix,
                                    const std::array<double, 3> &cdelt,
                                    vtkImageData *imageData, bool blanksExpected)
{
    const auto pairRecognized = [&ctype]() {
        const QString c1 = ctype[0].trimmed().toUpper();
        const QString c2 = ctype[1].trimmed().toUpper();
        return (c1.startsWith(u"GLON"_s) && c2.startsWith(u"GLAT"_s))
                || (c1.startsWith(u"ELON"_s) && c2.startsWith(u"ELAT"_s))
                || (c1.startsWith(u"RA"_s) && c2.startsWith(u"DEC"_s));
    };

    QStringList warnings;
    QStringList unknowns;

    for (int axis = 0; axis < 2; ++axis) {
        if (axisHasAnyMetadata(ctype[axis], cunit[axis], crval[axis], crpix[axis], cdelt[axis])
            && !axisHasLinearWcs(ctype[axis], crval[axis], crpix[axis], cdelt[axis])) {
            warnings << u"Axis %1 has incomplete WCS metadata."_s.arg(axis + 1);
        }
    }

    const bool axis0Celestial = isCelestialLikeAxis(ctype[0]);
    const bool axis1Celestial = isCelestialLikeAxis(ctype[1]);
    if (axis0Celestial != axis1Celestial) {
        warnings << u"Only one spatial axis looks celestial; the coordinate pairing is incomplete."_s;
    } else if (axis0Celestial && !pairRecognized()) {
        warnings << u"Celestial axis pairing is not recognized as FK5, Galactic, or Ecliptic."_s;
    } else if (!axis0Celestial && !axis1Celestial
               && !(axisHasLinearWcs(ctype[0], crval[0], crpix[0], cdelt[0])
                    && axisHasLinearWcs(ctype[1], crval[1], crpix[1], cdelt[1]))) {
        // A complete linear WCS (X/Y of a simulation) is not missing metadata.
        unknowns << u"Celestial WCS metadata unavailable; overlay may fall back to pixel coordinates."_s;
    }

    if (ctype[0].trimmed().isEmpty() || ctype[1].trimmed().isEmpty()) {
        unknowns << u"CTYPE metadata incomplete for one or more spatial axes."_s;
    }

    // A Cartesian view of a polar or spherical run is NaN outside its domain.
    const double blankFraction = blanksExpected ? 0.0 : computeBlankFraction(imageData);
    if (blankFraction >= 0.2) {
        warnings << u"Loaded image is heavily blanked/NaN (%1%)."_s.arg(blankFraction * 100.0, 0, 'f', 1);
    }

    if (!warnings.isEmpty() || !unknowns.isEmpty()) {
        unknowns << u"Backend image still opens, but incomplete metadata lowers WCS confidence."_s;
    }

    SanityReport report;
    if (!warnings.isEmpty()) {
        report.level = SanityLevel::Warning;
        report.summary = u"Sanity: Warning (%1)"_s.arg(warnings.size());
    } else if (!unknowns.isEmpty()) {
        report.level = SanityLevel::Unknown;
        report.summary = u"Sanity: Unknown / incomplete"_s;
    } else {
        report.level = SanityLevel::Ok;
        report.summary = u"Sanity: OK"_s;
    }

    QString details;
    if (!warnings.isEmpty()) {
        details += u"Warnings:\n- %1"_s.arg(warnings.join(u"\n- "_s));
    }
    if (!unknowns.isEmpty()) {
        if (!details.isEmpty()) {
            details += u"\n\n"_s;
        }
        details += u"Unknown / incomplete:\n- %1"_s.arg(unknowns.join(u"\n- "_s));
    }
    if (details.isEmpty()) {
        details = u"No common FITS/WCS issues detected in the current image metadata."_s;
    }
    report.details = details;
    return report;
}



vtkSmartPointer<vtkImageData> createPlaceholderImageData()
{
    vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, 0, 0, 0, 0, 0);
    image->SetOrigin(0., 0., 0.);
    image->SetSpacing(1., 1., 1.);
    image->AllocateScalars(VTK_FLOAT, 1);
    image->SetScalarComponentFromFloat(0, 0, 0, 0, 0.f);
    return image;
}

ImageLayerLoadResult createPlaceholderRemoteLayerResult(const QString &filepath)
{
    ImageLayerLoadResult result;
    result.valid = true;
    result.filepath = filepath.toStdString();
    result.imageData = createPlaceholderImageData();
    result.scalarRange = { 0., 0. };
    return result;
}

ImageLayerLoadResult fetchRemoteImageLayer(const QString &backendUrl, const QString &datasetId,
                                           const QString &datasetPath, bool previewOnly = false,
                                           int previewMaxLongestSide = 1536, int requestGeneration = 0,
                                           const QString &sessionId = QString(),
                                           const QString &backendToken = QString())
{
    ImageLayerLoadResult result;
    result.filepath = datasetPath.toStdString();
    result.requestGeneration = requestGeneration;

    BackendClient client(backendUrl, backendToken);
    client.setSessionId(sessionId);
    const auto response = previewOnly ? client.requestImagePreview(datasetId, previewMaxLongestSide)
                                      : client.requestImage(datasetId);
    if (!response.valid) {
        result.errorMessage = response.error.isEmpty() ? "Remote image request failed."
                                                       : response.error.toStdString();
        return result;
    }

    if (response.scalarType != u"float32"_s) {
        result.errorMessage = "Unsupported remote image scalar type.";
        return result;
    }

    const qsizetype expectedBytes =
            static_cast<qsizetype>(response.width) * response.height * static_cast<qsizetype>(sizeof(float));
    if (response.width <= 0 || response.height <= 0 || response.data.size() != expectedBytes) {
        result.errorMessage = "Invalid remote image payload.";
        return result;
    }

    vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, response.width - 1, 0, response.height - 1, 0, 0);
    image->SetOrigin(0., 0., 0.);
    // The mapping displayed -> source, as the BACKEND actually sampled: origin
    // too, not just spacing. Everything else in this window (overlays, probe
    // readout, WCS labels, extracted spectra) reads this geometry, so this is
    // the single place that decides whether they are on the right pixel.
    ImageLod::SourceMapping mapping;
    if (response.isPreview && response.width > 0 && response.height > 0 && response.fullWidth > 0
        && response.fullHeight > 0) {
        mapping = ImageLod::previewMapping(response.fullWidth, response.fullHeight, response.width,
                                           response.height);
    }
    image->SetOrigin(mapping.originX, mapping.originY, 0.);
    image->SetSpacing(mapping.scaleX, mapping.scaleY, 1.);
    image->AllocateScalars(VTK_FLOAT, 1);
    std::memcpy(image->GetScalarPointer(), response.data.constData(),
                static_cast<std::size_t>(expectedBytes));

    result.imageData = image;
    result.scalarRange = { response.rangeMin, response.rangeMax };
    // …and on the RESULT, not only on the image: ImageLayer::applyLoadResult
    // re-applies result.spacing/origin over whatever the image carries, so
    // leaving them at the {1,1,1}/{0,0,0} defaults threw the preview's
    // decimation away entirely - every overlay and readout on a preview was off
    // by the whole decimation factor, not by the half cell the spacing formula
    // was wrong by.
    result.spacing = { mapping.scaleX, mapping.scaleY, 1.0 };
    result.origin = { mapping.originX, mapping.originY, 0.0 };
    result.isPreview = response.isPreview;
    result.fullWidth = response.fullWidth;
    result.fullHeight = response.fullHeight;
    result.previewScaleFactor = response.previewScaleFactor;
    result.valid = true;
    qDebug().noquote()
            << QStringLiteral("[remote-image] fetched mode=%1 dims=%2x%3 full=%4x%5 scale=%6")
                       .arg(result.isPreview ? QStringLiteral("preview") : QStringLiteral("full"))
                       .arg(response.width)
                       .arg(response.height)
                       .arg(response.fullWidth)
                       .arg(response.fullHeight)
                       .arg(response.previewScaleFactor, 0, 'f', 3);
    return result;
}

// Outcome of assembling a set of tiles: ok/error + the folded finite value range
// (degenerate all-NaN [0,0] tiles are skipped so they don't drag the range to 0).
struct TileAssembleOutcome
{
    bool ok{ true };
    QString error;
    double rmin{ 0.0 };
    double rmax{ 0.0 };
    bool haveRange{ false };
    // Issue #85: how many tiles came averaged from the image's pyramid and how
    // many sampled from the file (a pyramid finishing mid-assembly mixes them),
    // and the pyramid's state as the last tile reported it.
    int averagedTiles{ 0 };
    int sampledTiles{ 0 };
    QString pyramidState;
    double pyramidProgress{ 0.0 };
    bool mixed() const { return averagedTiles > 0 && sampledTiles > 0; }
};

// Fetch every tile in `coords` at `level` and blit it via `blit`, fanned out
// across up to 8 parallel chunks (each its own BackendClient — value-copied
// inputs only; blits are lock-free since every tile writes a disjoint rectangle
// of the shared destination buffer). `blit(tile)` returns false on a malformed
// tile. Shared by the whole-image and viewport assemblers. On a chunk failure
// the outcome carries the first error but ALL chunks are still joined before
// returning (the caller discards the half-built image).
template <typename BlitFn>
TileAssembleOutcome fetchAndBlitTiles(const QString &backendUrl, const QString &datasetId,
                                      const QString &sessionId, const QString &backendToken,
                                      int level, int tileSize,
                                      const QVector<QPair<int, int>> &coords, BlitFn blit)
{
    TileAssembleOutcome out;
    if (coords.isEmpty()) {
        return out;
    }

    struct ChunkResult
    {
        bool ok{ true };
        QString error;
        double rmin{ 0.0 };
        double rmax{ 0.0 };
        bool haveRange{ false };
        int averagedTiles{ 0 };
        int sampledTiles{ 0 };
        QString pyramidState;
        double pyramidProgress{ 0.0 };
    };
    const auto processChunk =
            [backendUrl, datasetId, sessionId, backendToken, tileSize, level, blit](
                    const QVector<QPair<int, int>> &chunk) -> ChunkResult {
        ChunkResult cr;
        BackendClient c(backendUrl, backendToken);
        c.setSessionId(sessionId);
        for (const auto &xy : chunk) {
            const auto t = c.requestImageTile(datasetId, level, xy.first, xy.second, tileSize);
            if (!t.valid || !blit(t)) {
                cr.ok = false;
                cr.error = t.error.isEmpty() ? u"Remote image tile assembly failed."_s : t.error;
                return cr;
            }
            ++(t.averaged ? cr.averagedTiles : cr.sampledTiles);
            cr.pyramidState = t.pyramidState;
            cr.pyramidProgress = t.pyramidProgress;
            if (t.rangeMin < t.rangeMax) {
                if (!cr.haveRange) {
                    cr.rmin = t.rangeMin;
                    cr.rmax = t.rangeMax;
                    cr.haveRange = true;
                } else {
                    cr.rmin = std::min(cr.rmin, t.rangeMin);
                    cr.rmax = std::max(cr.rmax, t.rangeMax);
                }
            }
        }
        return cr;
    };

    const auto foldRange = [&](double lo, double hi, bool have) {
        if (!have) {
            return;
        }
        if (!out.haveRange) {
            out.rmin = lo;
            out.rmax = hi;
            out.haveRange = true;
        } else {
            out.rmin = std::min(out.rmin, lo);
            out.rmax = std::max(out.rmax, hi);
        }
    };

    constexpr int kConcurrency = 8;
    const int nChunks = std::min(kConcurrency, static_cast<int>(coords.size()));
    QVector<QVector<QPair<int, int>>> chunks(nChunks);
    for (int i = 0; i < coords.size(); ++i) {
        chunks[i % nChunks].append(coords[i]);
    }
    QThreadPool pool;
    pool.setMaxThreadCount(nChunks);
    QVector<QFuture<ChunkResult>> futures;
    futures.reserve(nChunks);
    for (const auto &chunk : chunks) {
        futures.append(QtConcurrent::run(&pool, processChunk, chunk));
    }
    for (auto &f : futures) {
        f.waitForFinished();
        const ChunkResult cr = f.result();
        if (!cr.ok) {
            out.ok = false;
            if (out.error.isEmpty()) {
                out.error = cr.error;
            }
        } else {
            foldRange(cr.rmin, cr.rmax, cr.haveRange);
            out.averagedTiles += cr.averagedTiles;
            out.sampledTiles += cr.sampledTiles;
            if (!cr.pyramidState.isEmpty()) {
                out.pyramidState = cr.pyramidState;
                out.pyramidProgress = std::max(out.pyramidProgress, cr.pyramidProgress);
            }
        }
    }
    return out;
}

// Assemble the full-resolution image from level-0 pyramid tiles. Each tile is a
// bounded out-of-core read on the backend, so a mosaic too large for the backend
// to load in one /v1/image/full call can still be served tile-by-tile. The
// client-side vtkImageData is full size (same as the single-request full load);
// display downsampling is handled downstream by ImageLayer.
ImageLayerLoadResult fetchRemoteImageLayerTiled(const QString &backendUrl, const QString &datasetId,
                                                const QString &datasetPath, int tileSize,
                                                int requestGeneration, const QString &sessionId,
                                                const QString &backendToken)
{
    ImageLayerLoadResult result;
    result.filepath = datasetPath.toStdString();
    result.requestGeneration = requestGeneration;

    BackendClient client(backendUrl, backendToken);
    client.setSessionId(sessionId);

    // Probe tile (0,0) to learn full dims + tile grid before allocating.
    const auto probe = client.requestImageTile(datasetId, 0, 0, 0, tileSize);
    if (!probe.valid) {
        result.errorMessage = probe.error.isEmpty() ? "Remote image tile request failed."
                                                     : probe.error.toStdString();
        return result;
    }
    if (probe.scalarType != u"float32"_s) {
        result.errorMessage = "Unsupported remote image scalar type.";
        return result;
    }
    const int fullW = probe.fullWidth;
    const int fullH = probe.fullHeight;
    const int ts = probe.tileSize > 0 ? probe.tileSize : tileSize;
    if (fullW <= 0 || fullH <= 0 || ts <= 0) {
        result.errorMessage = "Invalid remote image dimensions.";
        return result;
    }

    // Assemble the WHOLE image at the coarsest pyramid level that fits a pixel
    // budget (the display is downsampled to ≤1536px anyway, so a huge mosaic
    // need not materialise full-res; this also lets arbitrarily large mosaics
    // open). Images within the budget keep level 0 (full res).
    // Coordinate readouts (probe / region / measurement) map the decimated grid
    // back to full-res pixels, so science stays correct.
    const int level = ImageLod::chooseAssemblyLevel(fullW, fullH, probe.numLevels,
                                                    ImageLod::kWholeImagePixels);
    const int step = 1 << level;
    const int downW = (fullW + step - 1) / step;
    const int downH = (fullH + step - 1) / step;
    // Spacing maps the decimated grid onto the full-resolution world extent
    // (preview convention). Set on the image AND result.spacing, since
    // ImageLayer::applyLoadResult re-applies result.spacing to the image.
    // Decimated tiles are a STRIDE read on the backend: displayed pixel i is
    // source pixel i·2^level, exactly. Stretching the spacing to land the last
    // displayed pixel on source fullW-1 (the old formula) put every coordinate
    // slightly off, by up to one source pixel at the far edge.
    const double sx = static_cast<double>(step);
    const double sy = static_cast<double>(step);

    vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, downW - 1, 0, downH - 1, 0, 0);
    image->SetSpacing(sx, sy, 1.);
    image->AllocateScalars(VTK_FLOAT, 1);
    float *const buf = static_cast<float *>(image->GetScalarPointer());

    // Copy a tile into the decimated buffer at its (tileX, tileY) offset (in
    // level-`level` pixels). Captured by VALUE (buf pointer + dims) so it is safe
    // from worker threads: every tile writes a disjoint rectangle, no locking.
    const auto blit = [buf, downW, downH, ts](const BackendImageTileResult &t) -> bool {
        const qsizetype expected =
                static_cast<qsizetype>(t.width) * t.height * static_cast<qsizetype>(sizeof(float));
        if (t.width <= 0 || t.height <= 0 || t.data.size() != expected) {
            return false;
        }
        const int x0 = t.tileX * ts;
        const int y0 = t.tileY * ts;
        if (x0 + t.width > downW || y0 + t.height > downH) {
            return false;
        }
        const float *src = reinterpret_cast<const float *>(t.data.constData());
        for (int r = 0; r < t.height; ++r) {
            std::memcpy(buf + (static_cast<qsizetype>(y0 + r) * downW + x0),
                        src + static_cast<qsizetype>(r) * t.width,
                        static_cast<std::size_t>(t.width) * sizeof(float));
        }
        return true;
    };

    // Every tile at the chosen level (the probe was level-0 metadata only).
    const auto counts = ImageLod::tileCounts(level, { fullW, fullH, ts, probe.numLevels });
    const int cols = counts.first;
    const int rows = counts.second;
    QVector<QPair<int, int>> coords;
    coords.reserve(cols * rows);
    for (int ty = 0; ty < rows; ++ty) {
        for (int tx = 0; tx < cols; ++tx) {
            coords.append({ tx, ty });
        }
    }

    // Parallel fan-out: the backend serves tile POSTs concurrently, so a bounded
    // burst turns hundreds of serial round-trips into ~wall-clock/kConcurrency.
    auto outcome = fetchAndBlitTiles(backendUrl, datasetId, sessionId, backendToken,
                                     level, ts, coords, blit);
    // The image's pyramid finished during the assembly: some tiles are averaged
    // and some sampled, which place their pixels differently. Once more, now
    // all from the pyramid (issue #85).
    if (outcome.ok && outcome.mixed()) {
        outcome = fetchAndBlitTiles(backendUrl, datasetId, sessionId, backendToken,
                                    level, ts, coords, blit);
    }
    if (!outcome.ok) {
        result.errorMessage = outcome.error.toStdString();
        return result;
    }
    const int concurrency = coords.isEmpty() ? 1 : std::min(8, static_cast<int>(coords.size()));
    const auto mapping = ImageLod::assemblyMapping(level, outcome.averagedTiles > 0);
    image->SetOrigin(mapping.originX, mapping.originY, 0.);

    result.imageData = image;
    result.scalarRange = { outcome.haveRange ? outcome.rmin : 0.0,
                           outcome.haveRange ? outcome.rmax : 0.0 };
    result.pyramidState = outcome.pyramidState.toStdString();
    result.pyramidProgress = outcome.pyramidProgress;
    result.averaged = outcome.averagedTiles > 0;
    // Final image (not a preview in the reload-chain sense — must NOT trigger
    // another fetch). Decimation is conveyed via spacing/origin.
    result.isPreview = false;
    result.spacing = { sx, sy, 1.0 };
    result.origin = { mapping.originX, mapping.originY, 0.0 };
    result.fullWidth = fullW;
    result.fullHeight = fullH;
    result.previewScaleFactor = static_cast<double>(step);
    result.numLevels = probe.numLevels;
    result.valid = true;
    qDebug().noquote()
            << QStringLiteral("[remote-image] assembled level=%1 dims=%2x%3 (full %4x%5) "
                              "from %6x%7 tiles (size %8, %9-way)")
                       .arg(level).arg(downW).arg(downH).arg(fullW).arg(fullH)
                       .arg(cols).arg(rows).arg(ts).arg(concurrency);
    return result;
}

// Assemble ONLY the tiles covering the currently-visible source rectangle, at the
// pyramid level chosen for the current zoom (viewport-driven LOD). Unlike the
// whole-image assembler this produces a sub-image with a non-zero origin: the VTK
// image's world coords still equal full-res source pixels (origin + voxel*spacing),
// so every overlay/readout stays correct. RAM is bounded by the viewport, not the
// image, enabling smooth pan/zoom on gigapixel mosaics. `rect*` is the visible
// source-pixel rectangle (full res) and `viewportHeightPx` the on-screen height.
ImageLayerLoadResult fetchRemoteImageLayerViewport(
        const QString &backendUrl, const QString &datasetId, const QString &datasetPath,
        int fullW, int fullH, int numLevels, int tileSize,
        double rectX0, double rectY0, double rectX1, double rectY1, double viewportHeightPx,
        int requestGeneration, const QString &sessionId, const QString &backendToken)
{
    ImageLayerLoadResult result;
    result.filepath = datasetPath.toStdString();
    result.requestGeneration = requestGeneration;

    const int ts = tileSize > 0 ? tileSize : 256;
    const ImageLod::TileGrid grid{ fullW, fullH, ts, numLevels };
    const ImageLod::ViewportAssembly va =
            ImageLod::viewportAssembly(rectX0, rectY0, rectX1, rectY1, viewportHeightPx, grid, 1);
    if (!va.valid) {
        result.errorMessage = "Invalid viewport LOD geometry.";
        return result;
    }

    const int unionW = va.width;
    const int unionH = va.height;
    const int x0px = va.tileOriginX;   // level-pixel offset of the tile union
    const int y0px = va.tileOriginY;

    vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, unionW - 1, 0, unionH - 1, 0, 0);
    image->SetSpacing(va.spacing, va.spacing, 1.);
    image->AllocateScalars(VTK_FLOAT, 1);
    float *const buf = static_cast<float *>(image->GetScalarPointer());

    // Blit a tile into the union buffer at its offset relative to the union origin
    // (level pixels). Captured by value (buf + dims + offsets) so it is safe across
    // worker threads: every tile writes a disjoint rectangle, no locking.
    const auto blit = [buf, unionW, unionH, ts, x0px, y0px](
                              const BackendImageTileResult &t) -> bool {
        const qsizetype expected =
                static_cast<qsizetype>(t.width) * t.height * static_cast<qsizetype>(sizeof(float));
        if (t.width <= 0 || t.height <= 0 || t.data.size() != expected) {
            return false;
        }
        const int cx = t.tileX * ts - x0px;   // column offset within the union
        const int cy = t.tileY * ts - y0px;   // row offset within the union
        if (cx < 0 || cy < 0 || cx + t.width > unionW || cy + t.height > unionH) {
            return false;
        }
        const float *src = reinterpret_cast<const float *>(t.data.constData());
        for (int r = 0; r < t.height; ++r) {
            std::memcpy(buf + (static_cast<qsizetype>(cy + r) * unionW + cx),
                        src + static_cast<qsizetype>(r) * t.width,
                        static_cast<std::size_t>(t.width) * sizeof(float));
        }
        return true;
    };

    QVector<QPair<int, int>> coords;
    coords.reserve((va.txMax - va.txMin + 1) * (va.tyMax - va.tyMin + 1));
    for (int ty = va.tyMin; ty <= va.tyMax; ++ty) {
        for (int tx = va.txMin; tx <= va.txMax; ++tx) {
            coords.append({ tx, ty });
        }
    }

    auto outcome = fetchAndBlitTiles(backendUrl, datasetId, sessionId, backendToken,
                                     va.level, ts, coords, blit);
    if (outcome.ok && outcome.mixed()) {   // the pyramid finished meanwhile (#85)
        outcome = fetchAndBlitTiles(backendUrl, datasetId, sessionId, backendToken,
                                    va.level, ts, coords, blit);
    }
    if (!outcome.ok) {
        result.errorMessage = outcome.error.toStdString();
        return result;
    }
    const int concurrency = coords.isEmpty() ? 1 : std::min(8, static_cast<int>(coords.size()));
    // Averaged pixels sit at the centre of their cell (issue #85).
    const double shift = outcome.averagedTiles > 0 ? ImageLod::averagedOffset(va.level) : 0.0;
    image->SetOrigin(va.originX + shift, va.originY + shift, 0.);

    result.imageData = image;
    result.scalarRange = { outcome.haveRange ? outcome.rmin : 0.0,
                           outcome.haveRange ? outcome.rmax : 0.0 };
    result.pyramidState = outcome.pyramidState.toStdString();
    result.pyramidProgress = outcome.pyramidProgress;
    result.averaged = outcome.averagedTiles > 0;
    result.isPreview = false;
    result.spacing = { va.spacing, va.spacing, 1.0 };
    result.origin = { va.originX + shift, va.originY + shift, 0.0 };
    result.fullWidth = fullW;
    result.fullHeight = fullH;
    result.numLevels = numLevels;
    result.previewScaleFactor = static_cast<double>(1 << va.level);
    result.valid = true;
    qDebug().noquote()
            << QStringLiteral("[remote-image] viewport assembled level=%1 dims=%2x%3 "
                              "origin=(%4,%5) tiles=%6 (%7-way) full=%8x%9")
                       .arg(va.level).arg(unionW).arg(unionH)
                       .arg(va.originX, 0, 'f', 0).arg(va.originY, 0, 'f', 0)
                       .arg(coords.size()).arg(concurrency).arg(fullW).arg(fullH);
    return result;
}

// ── WCS TAN projection helpers ────────────────────────────────────────────────
// Implements gnomonic (TAN) forward and inverse transforms matching the math
// used by AstroUtils / libwcs.  All angles in degrees; pixels are 0-indexed.
//
// crpix is the FITS 1-indexed reference pixel → we subtract 1 to get 0-indexed.
// cdelt is degrees per pixel (typically negative for RA axis).

/// 0-indexed pixel → celestial (lon, lat) in degrees via TAN projection.
static void tanPixToSky(double pixX, double pixY,
                        const std::array<double, 3> &crpix,
                        const std::array<double, 3> &crval,
                        const std::array<double, 3> &cdelt,
                        double &lonDeg, double &latDeg)
{
    const double deg2rad = vtkMath::Pi() / 180.0;
    const double rad2deg = 180.0 / vtkMath::Pi();

    // Offset from reference pixel (0-indexed)
    const double xi  = cdelt[0] * (pixX - (crpix[0] - 1.0));  // degrees
    const double eta = cdelt[1] * (pixY - (crpix[1] - 1.0));  // degrees

    const double xi_r  = xi  * deg2rad;
    const double eta_r = eta * deg2rad;
    const double lon0  = crval[0] * deg2rad;
    const double lat0  = crval[1] * deg2rad;

    const double D = std::cos(lat0) - eta_r * std::sin(lat0);
    lonDeg = (lon0 + std::atan2(xi_r, D)) * rad2deg;
    latDeg = std::atan2(std::sin(lat0) + eta_r * std::cos(lat0),
                        std::sqrt(xi_r * xi_r + D * D)) * rad2deg;
}

/// Celestial (lon, lat) in degrees → 0-indexed pixel via TAN projection.
static void tanSkyToPix(double lonDeg, double latDeg,
                        const std::array<double, 3> &crpix,
                        const std::array<double, 3> &crval,
                        const std::array<double, 3> &cdelt,
                        double &pixX, double &pixY)
{
    const double deg2rad = vtkMath::Pi() / 180.0;

    const double lon   = lonDeg  * deg2rad;
    const double lat   = latDeg  * deg2rad;
    const double lon0  = crval[0] * deg2rad;
    const double lat0  = crval[1] * deg2rad;

    const double dlon  = lon - lon0;
    const double denom = std::sin(lat0) * std::sin(lat)
                       + std::cos(lat0) * std::cos(lat) * std::cos(dlon);
    const double xi_r  = std::cos(lat) * std::sin(dlon) / denom;
    const double eta_r = (std::cos(lat0) * std::sin(lat)
                        - std::sin(lat0) * std::cos(lat) * std::cos(dlon)) / denom;

    const double rad2deg = 180.0 / vtkMath::Pi();
    pixX = xi_r  * rad2deg / cdelt[0] + (crpix[0] - 1.0);
    pixY = eta_r * rad2deg / cdelt[1] + (crpix[1] - 1.0);
}

// ── (fetchVlkbAdditionalLayer removed) ───────────────────────────────────────
// Its 190 lines of hand-rolled WCS alignment - the reason the backend-side layer
// path was abandoned - are gone rather than commented out: loadRemoteImageLayer()
// below does the same job with the SAME arithmetic as the local loader, because
// AstroUtils can now build its WCS from the header the backend sends instead of
// needing the file. The lesson (don't re-derive the alignment; reuse libwcs) is
// in that function's comment, which is where it is useful.
// ─────────────────────────────────────────────────────────────────────────────


QString formatImageBoundsSummary(vtkImageData *imageData)
{
    if (!imageData) {
        return u"unavailable"_s;
    }

    double bounds[6];
    imageData->GetBounds(bounds);
    return u"x=%1..%2 y=%3..%4"_s.arg(std::lround(bounds[0]))
            .arg(std::lround(bounds[1]))
            .arg(std::lround(bounds[2]))
            .arg(std::lround(bounds[3]));
}
}

vtkWindowImage::vtkWindowImage(const QString &filepath, const QString &backendUrl,
                               const QString &datasetId,
                               const std::array<QString, 3> &remoteCtype,
                               const std::array<QString, 3> &remoteCunit,
                               const std::array<double, 3> &remoteCrval,
                               const std::array<double, 3> &remoteCrpix,
                               const std::array<double, 3> &remoteCdelt,
                               const QString &remoteBunit,
                               const QString &remoteDegenerateAxesSummary,
                               const QString &remoteWcsStatus,
                               const QString &remoteWcsWarningMessage,
                               const QString &remoteSessionId,
                               const QString &remoteBackendToken, QWidget *parent)
    : QMainWindow(parent),
      ui(new Ui::vtkWindowImage),
      filepath(filepath),
      remoteBackendUrl(backendUrl),
      remoteDatasetId(datasetId),
      remoteSessionId(remoteSessionId),
      remoteBackendToken(remoteBackendToken),
      remoteDatasetCtype(remoteCtype),
      remoteDatasetCunit(remoteCunit),
      remoteDatasetCrval(remoteCrval),
      remoteDatasetCrpix(remoteCrpix),
      remoteDatasetCdelt(remoteCdelt),
      remoteDatasetBunit(remoteBunit),
      remoteDegenerateAxesSummary(remoteDegenerateAxesSummary),
      remoteWcsStatus(remoteWcsStatus),
      remoteWcsWarningMessage(remoteWcsWarningMessage),
      lutCustomizer(nullptr),
      profileWidget(nullptr),
      layers(nullptr),
      importService(std::make_unique<ImageLayerImportService>())
{
    // Cmd+W closes it, as the title bar's button does (WindowCloseShortcut.h).
    visivo::installCloseWindowShortcut(this);
    // Per-window product scope (session-wide registry): so this image window's Session tree
    // ignores products a sibling cube/image window registered for the same dataset.
    this->m_windowScope = ProductRegistry::instance().newOwnerScope();
    ui->setupUi(this);
    this->setupViewerToolbar();
    // The row under it: which mode the window is in, and how to leave it.
    this->setupModeStrip();
    // setupSidebar() is called later, after all QActions are initialised
    qDebug().noquote()
            << QStringLiteral("[wcs] remote metadata loaded ctype=%1,%2 cdelt=%3,%4")
                       .arg(this->remoteDatasetCtype[0], this->remoteDatasetCtype[1])
                       .arg(this->remoteDatasetCdelt[0], 0, 'g', 12)
                       .arg(this->remoteDatasetCdelt[1], 0, 'g', 12);
    // The file path is shown in the Layout B path-pill toolbar. A copy another
    // application sent has no meaningful path: its sender's name is the title.
    this->setWindowNote({});
    this->setAttribute(Qt::WA_DeleteOnClose);
    // The dataset this window shows is its own to free (#683).
    this->m_datasetHolds.hold(this->remoteBackendUrl, this->remoteSessionId,
                              this->remoteDatasetId);
    this->hoverReadoutLabel = new ReadoutLabel(this);
    this->hoverReadoutLabel->setStyleSheet(u"QLabel { padding-left: 8px; }"_s);
    this->hoverReadoutLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->statusBar()->addPermanentWidget(this->hoverReadoutLabel, 1);
    // Its stretch takes the whole gap a temporary message is drawn in (#508). The rest of
    // the bar gives way to it in a narrow window (PR #1072).
    auto *barRoom = visivo::StatusMessageRoom::attach(this->statusBar());
    barRoom->yieldToMessages(this->hoverReadoutLabel);
    this->hoverReadoutLabel->reserveFor(
            u"Value=-1.2345678e-05 mJy/beam  RA=12h30m49.42s  Dec=+12d23m28.0s"_s);
    barRoom->keepRoom(this->hoverReadoutLabel);
    this->dataStateLabel = new ReadoutLabel(this);
    this->dataStateLabel->setStyleSheet(u"QLabel { padding-left: 8px; color: palette(window-text); }"_s);
    this->dataStateLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->statusBar()->addPermanentWidget(this->dataStateLabel);
    this->sanityLabel = new QLabel(this);
    this->sanityLabel->setStyleSheet(u"QLabel { padding-left: 8px; }"_s);
    this->sanityLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->statusBar()->addPermanentWidget(this->sanityLabel);
    this->wcsStatusLabel = new QLabel(this);
    this->wcsStatusLabel->setStyleSheet(u"QLabel { padding-left: 8px; font-weight: 600; }"_s);
    this->wcsStatusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->statusBar()->addPermanentWidget(this->wcsStatusLabel);
    this->catalogueInfoLabel = new QLabel(this);
    this->catalogueInfoLabel->setStyleSheet(u"QLabel { padding-left: 8px; color: palette(window-text); }"_s);
    this->catalogueInfoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->statusBar()->addPermanentWidget(this->catalogueInfoLabel);
    barRoom->shrinks(this->dataStateLabel, visivo::StatusMessageRoom::DataDetail);
    barRoom->givesWay(this->dataStateLabel, visivo::StatusMessageRoom::DataState);
    barRoom->givesWay(this->sanityLabel, visivo::StatusMessageRoom::Sanity);
    barRoom->givesWay(this->catalogueInfoLabel, visivo::StatusMessageRoom::Selection);
    // Install the additive status rail now that the window's own permanent
    // labels exist (so the rail lands to their right), then poll backend health.
    if (this->m_workspaceChrome) {
        this->m_workspaceChrome->installStatusRail();
        this->m_workspaceChrome->installSessionDock(
                this->filepath, visivo::datasetDisplayName(this->filepath), u"image"_s,
                this->m_windowScope);
        // The dock was installed and an owner scope minted, but nothing here ever
        // registered a product: this window's Session Data listed the dataset and
        // stayed empty for the rest of the session, however many maps, statistics
        // and figures its tools produced. Same contract as the cube viewer now —
        // a tool that makes something the user could want later leaves a row.
        connect(this->m_workspaceChrome, &WorkspaceChrome::sessionRowContextMenu, this,
                &vtkWindowImage::showSessionRowContextMenu);
        connect(this->m_workspaceChrome, &WorkspaceChrome::sessionProductReopen, this,
                &vtkWindowImage::openProduct);
        // setupInspector()/start() run at the END of the constructor — the
        // Analysis-tab tools reference QActions created later below.
    }
    this->updateCatalogueInfoPanel();
    this->statusMessageClearTimer.setSingleShot(true);
    QObject::connect(&this->statusMessageClearTimer, &QTimer::timeout, this, [this]() {
        this->persistentStatusActive = false;
        this->statusBar()->clearMessage();
    });
    QObject::connect(&this->m_stokesListingWatcher,
                     &QFutureWatcher<StokesListing>::finished, this,
                     [this]() { this->onStokesListingReady(m_stokesListingWatcher.result()); });
    QObject::connect(&this->layerLoadWatcher, &QFutureWatcher<ImageLayerLoadResult>::finished, this,
                     [this]() {
                         m_layerLoadInFlight = false;
                         this->setLayerImportEnabled(true);

                         const auto result = this->layerLoadWatcher.result();
                         if (!result.valid) {
                             if (!result.errorMessage.empty()) {
                                 this->persistentStatusActive = false;
                                 this->statusMessageClearTimer.stop();
                             }
                             // Snapshot before the clearing: "Add Anyway" puts
                             // the load back through the queue, and a layer that
                             // returns without its label loses its Stokes role
                             // with it.
                             // A Smooth / Regrid result that failed for good has no layer to
                             // bind to. One that only does not overlap can still be added
                             // anyway (it is requeued below), and keeps its record.
                             if (!result.noOverlap)
                                 m_derivedLayerParams.remove(
                                         QString::fromStdString(result.filepath));
                             const QString failedDisplayName = m_pendingVlkbDisplayName;
                             m_pendingVlkbDisplayName.clear();
                             m_pendingLoadDisplay = {};
                             // Drop the "Loading layer..." text first: clearing it
                             // after the message below would wipe it immediately.
                             this->clearPersistentStatusMessage();
                             // Taken and cleared FIRST: the queue is pumped below
                             // and a load starting from there must not inherit
                             // this flag and be treated as part of the failed set.
                             const bool wasPartOfSet = m_currentLoadPartOfSet;
                             m_currentLoadPartOfSet = false;
                             // A companion that fails aborts the rest of ITS
                             // SET: half a Stokes set is worse than none, and
                             // the user cannot see which half they got.
                             // Independent layers — a batch of VLKB cutouts —
                             // are not part of that bargain and carry on.
                             if (wasPartOfSet) {
                                 const qsizetype before = m_pendingLayerLoads.size();
                                 m_pendingLayerLoads.removeIf(
                                         [](const PendingLayerLoad &p) { return p.partOfSet; });
                                 if (before != m_pendingLayerLoads.size()) {
                                     statusBar()->showMessage(
                                             u"Stokes companion loading stopped after an error."_s,
                                             5000);
                                 }
                             }
                             // The message is shown without a nested event loop,
                             // and only after the queue has been put right: an
                             // exec() here pumps the pending loads while the flags
                             // above still describe the failed one, and its stack
                             // frame outlives the window if the user closes it.
                             this->showLayerLoadFailure(result, failedDisplayName, wasPartOfSet);
                             ++m_layerLoadFailures;
                             this->pumpLayerQueue();
                             this->announceLayerQueueIdle();
                             return;
                         }

                         QElapsedTimer applyTimer;
                         applyTimer.start();
                         this->applyLoadedLayer(result);
                         qDebug().noquote()
                                 << QStringLiteral("[perf][layer] UI apply: %1 ms")
                                            .arg(applyTimer.elapsed());

                         // A layer put back by a rebuild keeps what it had (#861); its
                         // label above is only the fallback name.
                         const auto display = std::exchange(m_pendingLoadDisplay, {});
                         if (display.valid && this->layers && this->layers->rowCount() > 1)
                             this->applyLayerDisplay(this->layers->rowCount() - 1, display);

                         // If this load was triggered by addLayerFromBackendPath (VLKB flow)
                         // or by the Stokes companion loader, rename + tag the new layer.
                         const bool namedByRole = !m_pendingVlkbDisplayName.isEmpty();
                         if (!m_pendingVlkbDisplayName.isEmpty()) {
                             const int lastIdx = this->layers ? this->layers->rowCount() - 1 : -1;
                             if (lastIdx > 0) {
                                 this->setLayerDisplayName(lastIdx, m_pendingVlkbDisplayName);
                                 // Stokes companion tagging: names "Stokes Q/U/V"
                                 if (m_pendingVlkbDisplayName == u"Stokes Q"_s)
                                     m_stokesRoles.insert(lastIdx, StokesRole::Q);
                                 else if (m_pendingVlkbDisplayName == u"Stokes U"_s)
                                     m_stokesRoles.insert(lastIdx, StokesRole::U);
                                 else if (m_pendingVlkbDisplayName == u"Stokes V"_s)
                                     m_stokesRoles.insert(lastIdx, StokesRole::V);
                                 this->refreshPolarisationActions();
                             }
                             m_pendingVlkbDisplayName.clear();
                         }

                         this->recordDerivedLayer(QString::fromStdString(result.filepath));
                         this->clearPersistentStatusMessage();
                         // A cube shows one plane of itself: the layer's name and
                         // the status line say which (#875).
                         if (!result.planeNote.empty()) {
                             const QString note = QString::fromStdString(result.planeNote);
                             const int addedRow = this->layers ? this->layers->rowCount() - 1 : -1;
                             if (addedRow > 0 && !namedByRole)
                                 this->setLayerDisplayName(
                                         addedRow, u"%1 (%2)"_s.arg(
                                                           QFileInfo(QString::fromStdString(
                                                                             result.filepath))
                                                                   .fileName(),
                                                           note));
                             // Through the persistent message, which also stops the
                             // timer clearPersistentStatusMessage() above may have
                             // started: a plain showMessage() was wiped by it
                             // before it could be read. The next load or message
                             // replaces it.
                             this->showPersistentStatusMessage(
                                     u"%1: showing %2."_s.arg(
                                             QFileInfo(QString::fromStdString(result.filepath))
                                                     .fileName(),
                                             note),
                                     0);
                         }
                         // Cleared before the next load, which sets its own.
                         m_currentLoadPartOfSet = false;
                         // The loader has a single watcher, so queued layers go
                         // in one after the other from here.
                         this->startNextQueuedLayerLoad();
                         this->announceLayerQueueIdle();
                     });
    QObject::connect(&this->remoteImageWatcher, &QFutureWatcher<ImageLayerLoadResult>::finished, this,
                     [this]() {
                         m_remotePreviewInFlight = false;
                         const auto result = this->remoteImageWatcher.result();
                         if (result.requestGeneration != this->remoteLoadGeneration) {
                             qDebug().noquote()
                                     << QStringLiteral("[remote-image] discarded stale preview generation=%1 current=%2")
                                                .arg(result.requestGeneration)
                                                .arg(this->remoteLoadGeneration);
                             return;
                         }
                         if (!result.valid || !result.imageData) {
                             qDebug().noquote()
                                     << QStringLiteral("[remote-image] preview failed: %1")
                                                .arg(QString::fromStdString(result.errorMessage));
                             this->showPersistentStatusMessage(result.errorMessage.empty()
                                                                       ? u"Preview unavailable; loading full-resolution remote image..."_s
                                                                       : u"Remote preview failed; loading full resolution..."_s);
                             this->startRemoteFullResolutionLoad();
                             return;
                         }

                         this->applyRemoteMasterLayer(result, m_reloadKeepsView);
                         if (result.isPreview) {
                             this->showPersistentStatusMessage(
                                     u"Remote preview ready; loading full-resolution image..."_s, 0);
                             this->startRemoteFullResolutionLoad();
                         } else {
                             m_reloadKeepsView = false;
                             this->clearPersistentStatusMessage();
                             // A cutout that arrived while this was loading was
                             // queued; nothing else would have started it.
                             this->pumpLayerQueue();
                         }
                     });
    QObject::connect(&this->remoteFullImageWatcher, &QFutureWatcher<ImageLayerLoadResult>::finished, this,
                     [this]() {
                         m_remoteFullInFlight = false;
                         // A unit switch lets the running load go by setting an empty
                         // future, which reports finished with no result to read.
                         if (this->remoteFullImageWatcher.future().resultCount() == 0) return;
                         const auto result = this->remoteFullImageWatcher.result();
                         if (result.requestGeneration != this->remoteLoadGeneration) {
                             qDebug().noquote()
                                     << QStringLiteral("[remote-image] discarded stale full generation=%1 current=%2")
                                                .arg(result.requestGeneration)
                                                .arg(this->remoteLoadGeneration);
                             return;
                         }
                         if (!result.valid || !result.imageData) {
                             qDebug().noquote()
                                     << QStringLiteral("[remote-image] full-resolution load failed: %1")
                                                .arg(QString::fromStdString(result.errorMessage));
                             m_reloadKeepsView = false;
                             this->m_loadingActor->VisibilityOff();
                             // The preview stays, and the colour map editors work on it.
                             this->suspendLutEditorUpdates = false;
                             this->updateLUTCustomizer();
                             // Drawn now: hiding the text alone left "Loading
                             // image…" on screen until something else rendered.
                             this->vtkRender();
                             this->persistentStatusActive = false;
                             this->statusMessageClearTimer.stop();
                             // Until the next message, not four seconds: it is the
                             // only place the user is told why nothing appeared.
                             this->statusBar()->showMessage(result.errorMessage.empty()
                                                                    ? u"Could not load full-resolution remote image."_s
                                                                    : QString::fromStdString(result.errorMessage));
                             // Layers asked for while this loaded are waiting in
                             // the queue; with the master settled (the preview is
                             // on screen) nothing else would start them.
                             this->pumpLayerQueue();
                             return;
                         }

                         this->transitioningToFull = false;
                         this->suspendLutEditorUpdates = false;
                         this->applyRemoteMasterLayer(result, m_reloadKeepsView);
                         m_reloadKeepsView = false;
                         // Enable viewport-driven LOD once the multi-level pyramid
                         // image is loaded: further zoom/pan re-streams the visible
                         // region at the appropriate level.
                         this->m_lodFullWidth = result.fullWidth;
                         this->m_lodFullHeight = result.fullHeight;
                         this->m_lodNumLevels = result.numLevels;
                         this->m_viewportLodEnabled = (result.numLevels > 1
                                                       && result.fullWidth > 0 && result.fullHeight > 0);
                         // What is on screen now, so that a view asking for the same
                         // picture (zoomed out, "r") fetches nothing.
                         const auto shown = ImageLod::wholeImageAssembly(
                                 { this->m_lodFullWidth, this->m_lodFullHeight,
                                   this->m_lodTileSize, this->m_lodNumLevels });
                         this->m_lodApplied = { shown.level, shown.txMin, shown.txMax, shown.tyMin,
                                                shown.tyMax };
                         // Same as the preview path: release anything queued
                         // while the full-resolution image was loading.
                         this->pumpLayerQueue();
                         qDebug().noquote()
                                 << QStringLiteral("[viewport-lod] %1 (full=%2x%3 levels=%4)")
                                            .arg(this->m_viewportLodEnabled ? u"enabled"_s : u"disabled"_s)
                                            .arg(result.fullWidth).arg(result.fullHeight).arg(result.numLevels);
                         this->clearPersistentStatusMessage();
                         this->watchImagePyramid(result);
                     });

    QObject::connect(&this->m_viewportLodWatcher, &QFutureWatcher<ImageLayerLoadResult>::finished,
                     this, &vtkWindowImage::onViewportLodReady);
    QObject::connect(&this->m_pyramidProbeWatcher, &QFutureWatcher<QPair<QString, double>>::finished,
                     this, &vtkWindowImage::onImagePyramidProbed);

    // Backend-authoritative: initialise with a placeholder; real image data
    // arrives via the remote full-image watcher.
    this->layers = new LayerListModel(createPlaceholderRemoteLayerResult(this->filepath), this);

    this->setupRenderer();
    this->setupContourPipeline();
    // SAMP: send this image, or the sky position of a clicked pixel.
    this->setupSamp();
    this->applyInitialAutoscale(this->layers->getImageData(this->layers->getMasterIndex()),
                                this->layers->getLookupTable(this->layers->getMasterIndex()),
                                "initial master");
    this->updateLargeImageMode(this->layers->getImageData(this->layers->getMasterIndex()), "initial");
    this->updateDataStatePanel();
    this->updateSanityPanel();
    this->updateWcsStatusIndicator();

    // Setup Menu File
    QObject::connect(ui->actionAddFITS, &QAction::triggered, this,
                     &vtkWindowImage::addLayerFromBrowser);
    // Each layer as a card: its own colour map, stretch and opacity on the row,
    // instead of one line of text and a settings panel that describes only
    // whichever layer happens to be selected.
    if (ui->listLayer) {
        ui->listLayer->setItemDelegate(new LayerCardDelegate(ui->listLayer));
        ui->listLayer->setSpacing(0);
        ui->listLayer->setUniformItemSizes(true);
        // Cards are as wide as the list and never scroll sideways. QListView's
        // Adjust mode re-lays a top-to-bottom list out only when its HEIGHT
        // changes, so a width-only dock resize, or the vertical scrollbar
        // appearing, kept the cached card width: the viewport's width changes
        // are watched instead, and one relayout is queued per change.
        ui->listLayer->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        visivo::relayoutOnViewportWidthChange(ui->listLayer);
    }

    // The way to add a layer, at the end of the stack — the design's dashed
    // "Add layer from backend…" row.
    //
    // It is a widget under the list rather than a last row INSIDE it, which is
    // what the design draws. A phantom row would have to be a row of the model,
    // and every index-based accessor in this window (getImageData, the LUT, the
    // opacity, the drag-reorder) would then have to know that the last row is
    // not a layer. That is a wrong-layer bug waiting to be written, in exchange
    // for a few pixels of position — and this way the row stays visible when
    // the list scrolls, which the design's version does not.
    if (ui->btnAddLayer) {
        ui->btnAddLayer->setCursor(Qt::PointingHandCursor);
        ui->btnAddLayer->setFlat(true);
        ui->btnAddLayer->setFixedHeight(28);
        ui->btnAddLayer->setStyleSheet(
                QStringLiteral("QPushButton{background:transparent;"
                               "border:1px dashed %2; border-radius:6px; color:%1;"
                               "font-size:11px;font-weight:600;padding:0 8px;text-align:left;}"
                               "QPushButton:hover{border-color:%1;}"
                               "QPushButton:disabled{color:%3;border-color:%3;}")
                        .arg(QLatin1StringView(VisivoTheme::kPrimary()),
                             QLatin1StringView(VisivoTheme::kOutline()),
                             QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
        QObject::connect(ui->btnAddLayer, &QPushButton::clicked, this,
                         &vtkWindowImage::addLayerFromBrowser);
    }

    // Setup Menu WCS
    auto groupWCS = new QActionGroup(this);
    groupWCS->addAction(ui->actionGalactic);
    groupWCS->addAction(ui->actionFK5);
    groupWCS->addAction(ui->actionEcliptic);
    QObject::connect(groupWCS, &QActionGroup::triggered, this, &vtkWindowImage::changeLegendWCS);
    ui->menuWCS->addSeparator();
    auto *formatGroup = new QActionGroup(this);
    this->actionWcsSexagesimal = ui->menuWCS->addAction(u"Sexagesimal"_s);
    this->actionWcsDecimal = ui->menuWCS->addAction(u"Decimal"_s);
    this->actionWcsSexagesimal->setCheckable(true);
    this->actionWcsDecimal->setCheckable(true);
    formatGroup->addAction(this->actionWcsSexagesimal);
    formatGroup->addAction(this->actionWcsDecimal);
    QObject::connect(formatGroup, &QActionGroup::triggered, this, [this](QAction *action) {
        this->wcsFormatExplicitlyChosen = true;
        this->useSexagesimalWcsFormat = action == this->actionWcsSexagesimal;
        this->invalidateWcsOverlayCache();
        this->updateProbeProfile();   // its title writes the pointer's position in this format
        qDebug().noquote()
                << QStringLiteral("[wcs] format changed mode=%1")
                           .arg(this->useSexagesimalWcsFormat ? QStringLiteral("sexagesimal")
                                                              : QStringLiteral("decimal"));
        this->refreshWcsOverlayImmediately();
    });
    this->applyDefaultWcsFormatForSelectedFrame();

    // Setup Menu Tools
    ui->actionProfile->setCheckable(true);
    // Every tool that takes the pointer is in this ONE group (#947): arming one turns off the
    // one before, and each keeps its own toggled() handler to take its mode down. Region
    // shapes, the Pixel Probe, Ruler, Angle, the annotation placing and the VLKB picks join it
    // where they are made. Profile rides on the Line / Polyline shape, so it follows it.
    m_pointerGroup = visivo::makePointerGroup(this, { ui->actionProfile });
    QObject::connect(ui->actionProfile, &QAction::toggled, this, &vtkWindowImage::setProbeModeActive);
    this->actionExtractSpectrum = ui->menuTools->addAction(u"Extract Spectrum"_s);
    this->actionExtractSpectrum->setEnabled(false);   // enabled in dynspec mode
    QObject::connect(this->actionExtractSpectrum, &QAction::triggered, this,
                     &vtkWindowImage::extractSpectrum2D);
    this->actionExtractSpectrum->setToolTip(
            u"Spectrum extraction is only available for cube views."_s);
    this->actionExtractSpectrum->setStatusTip(
            u"Spectrum extraction is only available for cube views."_s);
    ui->menuTools->addSeparator();
    this->actionBoxRegion = ui->menuTools->addAction(u"Box Region Stats"_s);
    this->actionCircleRegion = ui->menuTools->addAction(u"Circle Region Stats"_s);
    this->actionPolygonRegion = ui->menuTools->addAction(u"Polygon Region Analysis"_s);
    this->actionAnnulusRegion = ui->menuTools->addAction(u"Annulus Region Analysis"_s);
    this->actionPointRegion = ui->menuTools->addAction(u"Point Region (value at a pixel)"_s);
    this->actionLineRegion = ui->menuTools->addAction(u"Line Region"_s);
    this->actionPolylineRegion = ui->menuTools->addAction(u"Polyline Region"_s);
    this->actionPolylineRegion->setToolTip(
            u"Click each vertex of a path (a jet, a filament, a ridge), double-click to finish: "
            u"kept as a line region of the list, with vertices to drag. Its values along the "
            u"path: Tools ▸ Measure ▸ Profile."_s);
    this->actionPointRegion->setToolTip(
            u"Click a pixel: its value and its position, kept as a point region of the list."_s);
    this->actionLineRegion->setToolTip(
            u"Drag a line: the values along it against the offset in arcsec, kept as a line "
            u"region of the list."_s);
    this->actionPointRegion->setCheckable(true);
    this->actionLineRegion->setCheckable(true);
    this->actionPolylineRegion->setCheckable(true);
    this->actionBoxRegion->setCheckable(true);
    this->actionCircleRegion->setCheckable(true);
    this->actionPolygonRegion->setCheckable(true);
    this->actionAnnulusRegion->setCheckable(true);
    for (QAction *shape : { this->actionBoxRegion.data(), this->actionCircleRegion.data(),
                            this->actionPolygonRegion.data(), this->actionAnnulusRegion.data(),
                            this->actionPointRegion.data(), this->actionLineRegion.data(),
                            this->actionPolylineRegion.data() })
        visivo::addToPointerGroup(m_pointerGroup, shape);
    QObject::connect(this->actionBoxRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Box, checked); });
    QObject::connect(this->actionCircleRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Circle, checked); });
    QObject::connect(this->actionPolygonRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Polygon, checked); });
    QObject::connect(this->actionAnnulusRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Annulus, checked); });
    QObject::connect(this->actionPointRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Point, checked); });
    QObject::connect(this->actionLineRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Line, checked); });
    QObject::connect(this->actionPolylineRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Polyline, checked); });
    this->setupPathProfile();
    this->m_actEstimateNoise = ui->menuTools->addAction(u"Estimate Noise\u2026"_s);
    this->m_actEstimateNoise->setToolTip(
            u"The RMS and \u03c3 (MAD) of the image over its source-free pixels: the background "
            u"regions marked in the list, or the whole image sigma-clipped; for Jy/beam also per "
            u"pixel."_s);
    QObject::connect(this->m_actEstimateNoise, &QAction::triggered, this,
                     &vtkWindowImage::estimateImageNoise);
    ui->menuTools->addSeparator();
    this->actionLoadCatalogueOverlay = ui->menuTools->addAction(u"Load Catalogue Overlay…"_s);
    this->actionCrossmatch = ui->menuTools->addAction(u"Cross-match with Catalogue…"_s);
    this->actionCrossmatch->setToolTip(
            u"Query an external catalogue (SIMBAD / 2MASS / NVSS / FIRST) over this image's "
            u"footprint and overlay the matches."_s);
    this->actionShowCatalogueOverlay = ui->menuTools->addAction(u"Show Catalogue Overlay"_s);
    this->actionShowCatalogueLabels = ui->menuTools->addAction(u"Show Catalogue Labels"_s);
    this->actionClearCatalogueOverlay = ui->menuTools->addAction(u"Clear Catalogue Overlay"_s);
    this->actionShowCatalogueOverlay->setCheckable(true);
    this->actionShowCatalogueLabels->setCheckable(true);
    this->actionShowCatalogueOverlay->setEnabled(false);
    this->actionShowCatalogueOverlay->setChecked(false);
    this->actionShowCatalogueLabels->setEnabled(false);
    this->actionShowCatalogueLabels->setChecked(false); // no catalogue loaded yet
    this->actionClearCatalogueOverlay->setEnabled(false);
    // Several overlays can be on the image (#889): the Tools entries above act on the one
    // selected in the table or in Session Data, this one takes them all off.
    this->actionClearAllCatalogueOverlays = ui->menuTools->addAction(u"Clear All Catalogue Overlays"_s);
    this->actionClearAllCatalogueOverlays->setEnabled(false);
    this->actionShowCatalogueOverlay->setToolTip(
            u"Show or hide the selected catalogue overlay (the tab of the Catalogue table, or the "
            u"row of Session Data)."_s);
    this->actionShowCatalogueLabels->setToolTip(u"Names beside the sources of the selected overlay."_s);
    this->actionClearCatalogueOverlay->setToolTip(
            u"Take the selected catalogue overlay off the image; the others stay."_s);
    QObject::connect(this->actionLoadCatalogueOverlay, &QAction::triggered, this,
                     &vtkWindowImage::loadCatalogueOverlay);
    QObject::connect(this->actionCrossmatch, &QAction::triggered, this,
                     &vtkWindowImage::crossmatchCatalogue);
    QObject::connect(&this->m_crossmatchWatcher,
                     &QFutureWatcher<CatalogueOverlayParseResult>::finished, this,
                     &vtkWindowImage::onCrossmatchReady);
    QObject::connect(this->actionShowCatalogueOverlay, &QAction::toggled, this, [this](bool on) {
        if (CatalogueOverlayLayer *active = this->activeCatalogue())
            this->setCatalogueLayerVisible(*active, on);
    });
    QObject::connect(this->actionShowCatalogueLabels, &QAction::toggled, this, [this](bool on) {
        if (CatalogueOverlayLayer *active = this->activeCatalogue())
            this->setCatalogueLayerLabels(*active, on);
    });
    QObject::connect(this->actionClearCatalogueOverlay, &QAction::triggered, this,
                     &vtkWindowImage::clearCatalogueOverlay);
    QObject::connect(this->actionClearAllCatalogueOverlays, &QAction::triggered, this,
                     &vtkWindowImage::clearAllCatalogueOverlays);
    this->ensureCatalogueDock();
    // …and a way back to it: the dock shows itself when a catalogue loads and
    // hides when the overlay is cleared, but nothing could reopen it once the
    // user had closed it.
    if (this->catalogueDock) {
        QAction *toggle = this->catalogueDock->toggleViewAction();
        toggle->setText(u"Catalogue Sources"_s);
        toggle->setToolTip(u"The table of sources in the loaded catalogue overlay. "
                           u"Selecting a row highlights that source on the image."_s);
        ui->menuView->addAction(toggle);
    }

    // Smooth / regrid — the legacy's "Filter FITS", which lived in a menu of
    // its own in the main window and acted on whatever file you picked. Here it
    // acts on the image you are looking at, and the result comes back as a
    // layer over it.
    ui->menuTools->addSeparator();
    m_actFilterFits = ui->menuTools->addAction(u"Smooth / Regrid…"_s);
    m_actFilterFits->setToolTip(
            u"Gaussian-smooth and/or shrink this image on the backend, into a new "
            u"file in the Workspace, and add it as a layer."_s);
    QObject::connect(m_actFilterFits, &QAction::triggered, this,
                     &vtkWindowImage::openFilterFitsDialog);

    // File > Save FITS As… (issue #860)
    this->setupSaveFitsAs();

    // Region files (issue #342): read by the backend with the image's WCS into
    // the region list, and the list written back for CASA/CARTA/ds9.
    ui->menuTools->addSeparator();
    m_actImportRegions = ui->menuTools->addAction(u"Import Region (CRTF/DS9)…"_s);
    m_actImportRegions->setToolTip(
            u"Read a ds9 or CASA CRTF region file into this window's regions: every region "
            u"and shape, in any frame, placed with the image's WCS. Lines that cannot be "
            u"shown are listed with the reason."_s);
    QObject::connect(m_actImportRegions, &QAction::triggered, this,
                     [this]() { this->importRegionsFromFile(); });
    m_actExportRegions = ui->menuTools->addAction(u"Export Region (CRTF/DS9)…"_s);
    m_actExportRegions->setToolTip(
            u"Save the regions of this window, all of them or the selected one, as a "
            u"CASA CRTF or DS9 region file."_s);
    QObject::connect(m_actExportRegions, &QAction::triggered, this,
                     [this]() { this->exportRegionsToFile(); });
    this->setupRegionListActions();

    // Contour overlay — same settings as the cube viewer's: levels, smoothing, colours
    ui->menuTools->addSeparator();
    m_actToggleContours = ui->menuTools->addAction(u"Show Contours"_s);
    m_actToggleContours->setCheckable(true);
    m_actToggleContours->setChecked(false);
    QObject::connect(m_actToggleContours, &QAction::toggled, this,
                     &vtkWindowImage::setContoursVisible);

    m_actLoadExternalContour = ui->menuTools->addAction(u"Contours of Another Image…"_s);
    m_actLoadExternalContour->setToolTip(
            u"Draw iso-contours computed from another FITS image (e.g. a moment map) over "
            u"this one."_s);
    QObject::connect(m_actLoadExternalContour, &QAction::triggered, this,
                     &vtkWindowImage::addExternalContours);

    m_actClearAllContours = ui->menuTools->addAction(u"Clear All Contours"_s);
    QObject::connect(m_actClearAllContours, &QAction::triggered, this,
                     &vtkWindowImage::clearAllContours);

    m_actExportContours = ui->menuTools->addAction(u"Export Contour Lines…"_s);
    m_actExportContours->setToolTip(
            u"Write the contour lines drawn on the image (not the image itself) as a ds9 "
            u"region file (a polygon per line, with its colour and width) or as a table of "
            u"vertices, in the sky frame of the window or in pixels."_s);
    QObject::connect(m_actExportContours, &QAction::triggered, this,
                     &vtkWindowImage::exportContours);

    // ── Measurement tools ─────────────────────────────────────────────────
    ui->menuTools->addSeparator();
    m_actRuler = ui->menuTools->addAction(u"Ruler (Distance)"_s);
    m_actRuler->setCheckable(true);
    m_actAngle = ui->menuTools->addAction(u"Angle (3 Points)"_s);
    m_actAngle->setCheckable(true);
    // No "Clear Measurement" button: a ruler or an angle is removed by right-click ▸ Remove
    // (on the image or on its Session Data row) or Delete, like a region (#947).
    m_actClearAllMeas = ui->menuTools->addAction(u"Clear All Measurements"_s);
    m_actClearAllMeas->setToolTip(u"Remove every ruler and angle from the image."_s);
    m_actClearAllMeas->setEnabled(false);

    visivo::addToPointerGroup(m_pointerGroup, m_actRuler);
    visivo::addToPointerGroup(m_pointerGroup, m_actAngle);
    QObject::connect(m_actRuler, &QAction::toggled, this,
                     [this](bool c) { setMeasurementMode(c ? MeasurementMode::Ruler : MeasurementMode::None); });
    QObject::connect(m_actAngle, &QAction::toggled, this,
                     [this](bool c) { setMeasurementMode(c ? MeasurementMode::Angle : MeasurementMode::None); });
    QObject::connect(m_actClearAllMeas, &QAction::triggered, this,
                     &vtkWindowImage::clearAllMeasurements);

    // ── Histogram ─────────────────────────────────────────────────────────
    ui->menuTools->addSeparator();
    auto *actHistogram = ui->menuTools->addAction(u"Pixel Histogram"_s);
    this->m_actHistogram = actHistogram;
    QObject::connect(actHistogram, &QAction::triggered, this,
                     &vtkWindowImage::showHistogramPanel);

    // ── Annotations ──────────────────────────────────────────────────────
    ui->menuTools->addSeparator();
    auto *actAddText = ui->menuTools->addAction(u"Add Text Annotation…"_s);
    this->m_actAddText = actAddText;
    auto *actAddArrow = ui->menuTools->addAction(u"Add Arrow Annotation…"_s);
    this->m_actAddArrow = actAddArrow;
    auto *actClearAnnot = ui->menuTools->addAction(u"Clear Annotations"_s);
    this->m_actClearAnnot = actClearAnnot;
    auto *actSaveAnnot = ui->menuTools->addAction(u"Save Annotations…"_s);
    this->m_actSaveAnnot = actSaveAnnot;
    auto *actLoadAnnot = ui->menuTools->addAction(u"Load Annotations…"_s);
    this->m_actLoadAnnot = actLoadAnnot;
    // Placing an annotation holds the pointer for the next click or two, so it is in the pointer
    // group (#947) through this action, checked while a placement is pending. It is in no menu.
    m_actAnnotPlacing = new QAction(u"Place Annotation"_s, this);
    visivo::addToPointerGroup(m_pointerGroup, m_actAnnotPlacing);
    QObject::connect(m_actAnnotPlacing, &QAction::toggled, this, [this](bool on) {
        // Turned off by another tool taking the pointer: the pending annotation is dropped.
        if (!on && this->m_annotPlaceMode != AnnotPlaceMode::None)
            this->cancelAnnotationPlacement();
    });
    QObject::connect(actAddText, &QAction::triggered, this, &vtkWindowImage::addTextAnnotation);
    QObject::connect(actAddArrow, &QAction::triggered, this, &vtkWindowImage::addArrowAnnotation);
    QObject::connect(actClearAnnot, &QAction::triggered, this, &vtkWindowImage::clearAnnotations);
    QObject::connect(actSaveAnnot, &QAction::triggered, this, &vtkWindowImage::saveAnnotationsJson);
    QObject::connect(actLoadAnnot, &QAction::triggered, this, &vtkWindowImage::loadAnnotationsJson);

    // ── Stokes / Radio polarimetry ──────────────────────────────────────
    ui->menuTools->addSeparator();
    m_actLoadStokesCompanions = ui->menuTools->addAction(u"Load Stokes Q/U/V Companions…"_s);
    m_actLoadStokesCompanions->setToolTip(
            u"Auto-detect Stokes Q, U, V files matching the current Stokes I; "
            u"anything not found can be picked from the backend file browser."_s);
    QObject::connect(m_actLoadStokesCompanions, &QAction::triggered, this,
                     &vtkWindowImage::detectAndLoadStokesCompanions);

    m_actComputeStokesP = ui->menuTools->addAction(u"Compute Pol. Intensity (P)"_s);
    m_actComputeStokesP->setToolTip(
            u"Compute P = √(Q² + U²) and add as a new layer."_s);
    QObject::connect(m_actComputeStokesP, &QAction::triggered, this,
                     &vtkWindowImage::computeStokesP);

    m_actComputeStokesPA = ui->menuTools->addAction(u"Compute Pol. Angle (PA)"_s);
    m_actComputeStokesPA->setToolTip(
            u"Compute PA = ½ · atan2(U, Q) in degrees and add as a new layer."_s);
    QObject::connect(m_actComputeStokesPA, &QAction::triggered, this,
                     &vtkWindowImage::computeStokesPA);

    m_actComputeStokesFrac = ui->menuTools->addAction(u"Compute Frac. Pol. (P/I)"_s);
    m_actComputeStokesFrac->setToolTip(
            u"Compute fractional linear polarization P/I and add as a new layer."_s);
    QObject::connect(m_actComputeStokesFrac, &QAction::triggered, this,
                     &vtkWindowImage::computeStokesFractional);

    m_actComputeStokesPdebiased = ui->menuTools->addAction(u"Compute Debiased P"_s);
    m_actComputeStokesPdebiased->setToolTip(
            u"Compute bias-corrected P = √(max(0, Q² + U² − σ²)); σ from MAD of Q & U."_s);
    QObject::connect(m_actComputeStokesPdebiased, &QAction::triggered, this,
                     &vtkWindowImage::computeStokesPdebiased);

    m_actComputeSpectralIndex = ui->menuTools->addAction(u"Compute Spectral Index…"_s);
    m_actComputeSpectralIndex->setToolTip(
            u"α = log(S_B / S_A) / log(ν_B / ν_A) from two layers at distinct frequencies."_s);
    QObject::connect(m_actComputeSpectralIndex, &QAction::triggered, this,
                     &vtkWindowImage::computeSpectralIndex);

    m_actComputeFaradayRM = ui->menuTools->addAction(u"Compute Faraday RM…"_s);
    m_actComputeFaradayRM->setToolTip(
            u"Linear fit of PA vs λ² from ≥ 3 (Q, U, ν) triplets, low-RM regime only."_s);
    QObject::connect(m_actComputeFaradayRM, &QAction::triggered, this,
                     &vtkWindowImage::computeFaradayRM);

    m_actTogglePolVecs = ui->menuTools->addAction(u"Show Polarization Vectors"_s);
    m_actTogglePolVecs->setCheckable(true);
    m_actTogglePolVecs->setToolTip(
            u"Overlay polarization vectors (oriented along PA, length ∝ P) on the image."_s);
    QObject::connect(m_actTogglePolVecs, &QAction::toggled, this,
                     &vtkWindowImage::setPolVectorsVisible);
    // Switched off with the Q or U layer gone: the toggle, which stayed clickable
    // to allow that, is greyed from then on.
    QObject::connect(m_actTogglePolVecs, &QAction::toggled, this,
                     [this]() { this->refreshPolarisationActions(); });
    // The tools follow the layers: grey until their Stokes layers are there (#858).
    for (auto signal : { &QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved })
        QObject::connect(this->layers, signal, this, [this]() { this->refreshPolarisationActions(); });
    QObject::connect(this->layers, &QAbstractItemModel::modelReset, this,
                     [this]() { this->refreshPolarisationActions(); });
    this->refreshPolarisationActions();

    // Setup Menu View
    this->actionShowWcsAxes = new QAction(u"Show WCS Axes"_s, this);
    this->actionShowWcsAxes->setCheckable(true);
    this->actionShowWcsAxes->setChecked(this->showWcsAxes);
    ui->menuView->addAction(this->actionShowWcsAxes);
    QObject::connect(this->actionShowWcsAxes, &QAction::toggled, this, [this](bool checked) {
        this->showWcsAxes = checked;
        this->lastOverlayVisibleBounds = { std::numeric_limits<double>::quiet_NaN(),
                                           std::numeric_limits<double>::quiet_NaN(),
                                           std::numeric_limits<double>::quiet_NaN(),
                                           std::numeric_limits<double>::quiet_NaN() };
        this->lastOverlayViewportSize = { -1, -1 };
        this->setWcsOverlayVisible(checked);
        this->refitImageViewIfUntouched();   // the axes' room comes and goes with them
        this->placeViewHint();
        this->requestWcsOverlayRender();
    });

    // A left-drag changes the colour range; this is the way back.
    auto *actionResetDisplay = new QAction(u"Reset Display"_s, this);
    actionResetDisplay->setToolTip(
            u"Back to the linear stretch and the autoscaled colour range of the selected "
            u"layer (a left-drag on the image changes the range)."_s);
    ui->menuView->addAction(actionResetDisplay);
    QObject::connect(actionResetDisplay, &QAction::triggered, this,
                     &vtkWindowImage::resetDisplay);

    // ── Map texture: angular power spectrum, skeleton / voids (issue #29) ─
    this->setupMapTextureTools();
    // ── Gaussian components of a region (issue #493) ─
    this->setupImageFit();

    // ── Blink / Compare ─────────────────────────────────────────────────
    ui->menuView->addSeparator();
    m_actBlink = new QAction(u"Blink Layers"_s, this);
    m_actBlink->setCheckable(true);
    m_actBlink->setToolTip(u"Rapidly alternate between the visible layers, one after the other (all of them when fewer than two are visible)."_s);
    ui->menuView->addAction(m_actBlink);
    QObject::connect(m_actBlink, &QAction::toggled, this, &vtkWindowImage::toggleBlink);
    m_blinkTimer.setInterval(m_blinkIntervalMs);
    QObject::connect(&m_blinkTimer, &QTimer::timeout, this, &vtkWindowImage::blinkTick);

    // ── Diagnostics + Command palette (replicated across windows) ─────────
    ui->menuView->addSeparator();
    auto *actionDiagnostics = new QAction(u"Diagnostics"_s, this);
    actionDiagnostics->setToolTip(u"Open the application-wide diagnostics log window."_s);
    ui->menuView->addAction(actionDiagnostics);
    QObject::connect(actionDiagnostics, &QAction::triggered, this,
                     []() { DiagnosticsWindow::showSingleton(); });

    auto *actionCommandPalette = new QAction(u"Command Palette…"_s, this);
    actionCommandPalette->setShortcut(QKeySequence(QStringLiteral("Ctrl+K")));
    actionCommandPalette->setShortcutContext(Qt::ApplicationShortcut);
    actionCommandPalette->setToolTip(
            u"Quick action search, same palette as the main window (⌘K)."_s);
    ui->menuView->addAction(actionCommandPalette);
    QObject::connect(actionCommandPalette, &QAction::triggered, this, [this]() {
        for (QWidget *w : QApplication::topLevelWidgets()) {
            if (w->inherits("MainWindow")) {
                QMetaObject::invokeMethod(w, "openCommandPalette", Qt::QueuedConnection);
                return;
            }
        }
    });

    // All QActions are now initialised — safe to build the sidebar
    this->setupSidebar();

    // Color Maps Combobox — with gradient preview icon. 48×12 is the cube
    // viewer's size, and it is what fits a 26 px field once the theme's padding
    // and border are taken off; the 80×14 this used to ask for had room only
    // while the combo owned a line of its own.
    ui->comboLut->setIconSize(QSize(48, 12));
    // The one colour-map list (ColourMapPicker): six curated maps + "More maps…".
    visivo::colourmap::fill(ui->comboLut);
    visivo::colourmap::show(ui->comboLut, QString::fromStdString(ColorMaps::DefaultColorMap));
    QObject::connect(ui->comboLut, &QComboBox::textActivated, this,
                     &vtkWindowImage::onColorMapActivated);

    // LUT customizer — an inline "Edit" beside the combo, as in the cube viewer.
    // A full-width "Advanced…" button under the combo read as a second control
    // of its own rather than as the way into the map you are looking at.
    if (ui->labelColorMap) {
        ui->labelColorMap->setStyleSheet(
                QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    }
    // Let the combo shrink with the dock instead of forcing the row wider than
    // the panel — but not past its own gradient preview, hence the floor.
    ui->comboLut->setMinimumContentsLength(3);
    ui->comboLut->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    ui->comboLut->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    ui->comboLut->setMinimumWidth(110);
    ui->comboLut->setFixedHeight(26);
    // The theme gives combo boxes 6px of vertical padding and a border, which
    // leaves 12px of a 26px field — less than the icon. Tighten both here.
    ui->comboLut->setStyleSheet(
            u"QComboBox { padding: 2px 8px; font-size: 12px; }"_s);
    // Only the combo grows with the dock: the label and the link keep their size.
    if (ui->hboxColorMap) {
        ui->hboxColorMap->setStretch(0, 0);
        ui->hboxColorMap->setStretch(1, 1);
        ui->hboxColorMap->setStretch(2, 0);
    }

    ui->btnLutEdit->setText(u"Edit"_s);
    ui->btnLutEdit->setCursor(Qt::PointingHandCursor);
    ui->btnLutEdit->setFlat(true);
    ui->btnLutEdit->setFixedHeight(26);
    ui->btnLutEdit->setStyleSheet(
            QStringLiteral("QPushButton{background:transparent;border:none;color:%1;"
                           "font-size:11px;font-weight:600;padding:0 2px;}"
                           "QPushButton:hover{text-decoration:underline;}")
                    .arg(QLatin1StringView(VisivoTheme::kPrimary())));
    ui->btnLutEdit->setToolTip(u"Open advanced LUT editor (histogram, manual range adjustment)"_s);
    QObject::connect(ui->btnLutEdit, &QPushButton::clicked, this,
                     &vtkWindowImage::showLUTCustomizer);

    // Colour scale lives entirely in the LUT Customizer ("Advanced…"), matching
    // the cube viewer — a single source of truth with the full Linear / Log /
    // Sqrt / Square / Power(γ) set, instead of a reduced inline toggle. The old
    // radio buttons stay hidden (showCurrentLayerSettings still reflects state).
    ui->radioLinear->hide();
    ui->radioLog->hide();

    // Layer opacity: its tooltip; the row's label is made by styleLayerDock().
    ui->sliderOpacity->setToolTip(u"Layer opacity (0 = transparent, 100 = opaque)"_s);
    QObject::connect(ui->sliderOpacity, &QSlider::actionTriggered, this,
                     &vtkWindowImage::changeCurrentLayerOpacity);

    // The header names the layer these controls edit. "LAYER SETTINGS" sits
    // ABOVE the list whose current row it acts on, which reads as settings for
    // the panel rather than for a layer — harmless with one layer, a trap in the
    // window this is: load Stokes companions and compute P, PA, P/I, α and RM and
    // there are ten rows, any of whose colour map you can change without being
    // told which one you changed (user report on the layout).
    const auto nameLayerSettings = [this]() {
        if (!ui->labelLayerHdr)
            return;
        const int row = this->currentLayerIndex();
        const QString name = (row >= 0 && this->layers && row < this->layers->rowCount())
                ? this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString()
                : QString();
        // ELIDED: a long dataset name (image.i.SB9325.cont.taylor.0.restored.fits)
        // otherwise sets the label's size hint and stretches the whole left
        // column past the dock, taking the layer list with it. The middle is
        // dropped so the extension stays readable, and the full name is in the
        // tooltip below.
        // The section's header says LAYER SETTINGS (#684); this line is the layer.
        const QString full = name.isEmpty() ? u"No layer"_s : name;
        // The full text is kept on the widget so the elision can be redone when
        // the font or the width changes (see the event filter below): computing
        // it once left a near-limit caption clipped rather than elided after a
        // font change.
        ui->labelLayerHdr->setProperty("fullText", full);
        ui->labelLayerHdr->setMinimumWidth(0);
        ui->labelLayerHdr->setMaximumWidth(VisivoTheme::kLeftDockWidth - 24);
        elideLayerSettingsHeader();
        ui->labelLayerHdr->setToolTip(
                name.isEmpty() ? QString()
                               : u"These controls act on the layer selected below: %1"_s.arg(name));
    };
    QObject::connect(this->layers, &LayerListModel::dataChanged, this,
                     [nameLayerSettings]() { nameLayerSettings(); });
    if (ui->labelLayerHdr)
        ui->labelLayerHdr->installEventFilter(this);

    // Setup Layer List View
    ui->listLayer->setAcceptDrops(true);
    ui->listLayer->setModel(this->layers);
    ui->listLayer->setCurrentIndex(this->layers->index(0, 0));
    // Only now does the view have a selection model: connecting before setModel()
    // subscribed to a null one, so the header kept naming the first layer no
    // matter which row the user selected.
    QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged, this,
                     [nameLayerSettings](const QModelIndex &, const QModelIndex &) {
                         nameLayerSettings();
                     });
    nameLayerSettings();
    QObject::connect(this->layers, &LayerListModel::dataChanged, this, &vtkWindowImage::vtkRender);
    // dataChanged alone is not enough: it covers a layer's *properties*, not
    // the structure. Reordering the stack by drag and drop changes what is
    // drawn on top without changing any row's data, and a master replacement
    // resets the model — neither emits dataChanged, so the scene stayed as it
    // was until an unrelated event (a click on the VTK widget) forced a render.
    QObject::connect(this->layers, &LayerListModel::rowsMoved, this, &vtkWindowImage::vtkRender);
    QObject::connect(this->layers, &LayerListModel::rowsMoved, this,
                     [this](const QModelIndex &, int start, int, const QModelIndex &, int row) {
                         this->onLayerRowsMoved(start, row);
                     });
    QObject::connect(this->layers, &LayerListModel::modelReset, this, &vtkWindowImage::vtkRender);
    // A layer taken out changes what is drawn without changing any row's data.
    QObject::connect(this->layers, &LayerListModel::rowsRemoved, this, &vtkWindowImage::vtkRender);
    // A layer added does not change the selection, so the Inspector's count (#1077) follows
    // the list itself.
    for (auto signal : { &QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved })
        QObject::connect(this->layers, signal, this, &vtkWindowImage::refreshLayerCountRow);
    QObject::connect(this->layers, &QAbstractItemModel::modelReset, this,
                     &vtkWindowImage::refreshLayerCountRow);
    // The contour panel lists the layers (#578): a layer that goes takes its
    // contours with it, and the others keep their place when rows move.
    QObject::connect(this->layers, &LayerListModel::rowsInserted, this,
                     [this]() { this->refreshContourTargets(); });
    QObject::connect(this->layers, &LayerListModel::rowsRemoved, this,
                     [this]() { this->refreshContourTargets(); });
    QObject::connect(this->layers, &LayerListModel::rowsMoved, this,
                     [this]() { this->refreshContourTargets(); });
    QObject::connect(this->layers, &LayerListModel::modelReset, this,
                     [this]() { this->refreshContourTargets(); });
    QObject::connect(this->layers, &LayerListModel::dataChanged, this,
                     [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
                         // Only a rename concerns it, not opacity or visibility.
                         if (roles.isEmpty() || roles.contains(Qt::DisplayRole)) {
                             this->refreshContourTargets();
                             this->refreshLutPanelTitle();
                         }
                     });
    QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged, this,
                     [this](const QModelIndex &, const QModelIndex &) {
                         this->followLayerForContours();
                     });
    this->setupSessionRemoval();   // (#580) layer list menu + Delete, and Session Data's handler
    this->setupSessionOverlays();  // (#861) catalogue and contour rows of Session Data
    if (SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree() : nullptr)
        connect(tree, &SessionDataTree::productVisibilityRequested, this,
                &vtkWindowImage::setProductShown);   // (#883) the box of every product row
    // A window attached to a product later (a SED fit's) gets its box and its watcher.
    connect(&ProductRegistry::instance(), &ProductRegistry::productUpdated, this,
            [this](const AnalysisProduct &p) {
                if (p.ownerId == this->m_windowScope)
                    this->refreshProductChecks();
            });
    if (SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree() : nullptr)
        // A product that is not a measurement of a region is another object than the
        // region the Inspector shows properties of: Provenance gets the place alone (#883).
        connect(tree, &SessionDataTree::productPicked, this, [this](const QString &productId) {
            if (!m_regionPropertiesBlock || productId.isEmpty())
                return;
            const AnalysisProduct p = ProductRegistry::instance().product(productId);
            if (!p.productId.isEmpty() && p.regionId < 0 && p.kind != u"region"_s
                && visivo::originKind(p.origin) != u"region"_s)
                this->closeRegionProperties();
        });
    // Keep a layer always selected: if the current row is cleared while layers
    // remain, re-select the first one (deferred to avoid reentrancy).
    QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged, this,
                     [this](const QModelIndex &current, const QModelIndex &) {
                         if (!current.isValid() && this->layers && this->layers->rowCount() > 0) {
                             QTimer::singleShot(0, this, [this]() {
                                 if (!ui->listLayer->currentIndex().isValid()
                                     && this->layers->rowCount() > 0) {
                                     ui->listLayer->setCurrentIndex(this->layers->index(0, 0));
                                 }
                             });
                         }
                     });
    QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged, this,
                     &vtkWindowImage::showCurrentLayerSettings);
    QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged, this,
                     &vtkWindowImage::updateLUTCustomizer);
    // The Inspector's Unit follows the selected layer.
    QObject::connect(ui->listLayer->selectionModel(), &QItemSelectionModel::currentChanged, this,
                     [this](const QModelIndex &, const QModelIndex &) {
                         this->refreshUnitAndBeamRows();
                     });

    // Inspector shell + first health poll: done last so every Analysis-tab tool
    // action (created above) is available.
    if (this->m_workspaceChrome) {
        this->setupInspector();
        this->setupLutPanel();
        this->m_workspaceChrome->start();
    }

    // Backend-authoritative: kick off the preview load immediately.
    this->showPersistentStatusMessage(u"Loading image preview..."_s);
    this->startRemotePreviewLoad();
    // The unit the image can be shown in, and the one it was last shown in (#582).
    this->brightnessControl()->setFileUnit(this->remoteDatasetBunit);
}

void vtkWindowImage::startRemotePreviewLoad()
{
    m_remotePreviewInFlight = true;
    this->remoteImageWatcher.setFuture(
            QtConcurrent::run(&fetchRemoteImageLayer, this->remoteBackendUrl,
                              this->remoteDatasetId, this->filepath, true, 1536,
                              ++this->remoteLoadGeneration, this->remoteSessionId,
                              this->remoteBackendToken));
}

vtkWindowImage::~vtkWindowImage()
{
    // First of all: a child window still open (the colour map editor) is hidden while the base
    // class deletes the children, the focus moves, and qApp would call back into a window whose
    // members and actions are already gone. Qt drops a context's connections only in ~QObject.
    QObject::disconnect(qApp, nullptr, this, nullptr);
    // Its dataset goes from the backend with the window, unless another window
    // or dialog still holds it (#683).
    visivo::releaseWindowDatasets(this->m_datasetHolds, this->remoteBackendToken);
    // Leave the Link Views group: the cubes linked to this image stop showing its
    // cursor, and lose a target (issue #522).
    vtkWindowImage::s_registry.remove(this);
    for (const auto &cube : vtkWindowCube::linkedPeers())
        if (cube)
            cube->hideLinkedCursor();
    vtkWindowCube::refreshLinkTargets();
    // Its hooks reach into the region list, a member that goes before the
    // children are deleted.
    delete this->m_regionSession;
    // The live profile is a child whose destroyed() hook unchecks a ui action:
    // it goes while ui is still there, not later among the children.
    delete this->profileWidget;
    delete ui;
}

void vtkWindowImage::closeEvent(QCloseEvent *event)
{
    if (m_stokesDiscoveryActive) {
        // The companion search may be suspended inside a file chooser's nested
        // event loop with `this` on the stack. Deleting the window now would
        // resume that call on freed memory. (The directory listing itself is no
        // longer blocking - it runs on a worker thread.)
        this->statusBar()->showMessage(
                u"Finish or cancel the Stokes companion search first."_s, 4000);
        event->ignore();
        return;
    }
    if (m_handoverActive) {
        // Its layers and regions are being moved to the window that replaces it;
        // it closes itself when they are there (or stays, when they are not).
        this->statusBar()->showMessage(
                u"This window is handing its layers and regions to the new one; it closes when "
                u"that is done."_s,
                5000);
        event->ignore();
        return;
    }
    if (this->isBusy()) {
        this->showPersistentStatusMessage(u"Loading image..."_s);
        event->ignore();
        return;
    }

    // Cache the last-view thumbnail for the Data Hub recents panel.
    if (ui && ui->vtk) {
        ThumbnailCache::captureFromWidget(ui->vtk, this->filepath);
    }

    QMainWindow::closeEvent(event);
}



bool vtkWindowImage::refuseWhileBusy(const QString &what)
{
    if (!this->isBusy())
        return false;
    // A second load would replace the one under way (one layer watcher): it
    // is refused, but not in silence - the menu item seemed dead (issue #500).
    // A dialog, not the status bar: the bar's permanent labels can leave its
    // message no room, and the user asked for this action explicitly.
    QMessageBox::information(this, what,
                             u"The image (or a layer) is still loading. Try again when it is "
                             u"ready."_s);
    return true;
}

void vtkWindowImage::addLayerFromBrowser()
{
    if (this->refuseWhileBusy(u"Add Image Layer"_s)) {
        return;
    }

    RemoteFileBrowserDialog dialog(this->remoteBackendUrl, this->remoteBackendToken, this);
    dialog.setPurpose(u"Add Image Layer"_s);
    dialog.setFileTypes({ visivo::FileType::Fits }, visivo::FileType::Fits, u"image-layer"_s);
    // Several images at once (#577): Ctrl/Shift-click, as in File > Open.
    dialog.setAllowMultiple(true);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QStringList paths = dialog.selectedFilePaths();
    if (paths.isEmpty()) {
        return;
    }

    if (paths.size() == 1) {
        this->addLayerImage(paths.first().toStdString());
        return;
    }
    this->addLayerPaths(paths);
}

void vtkWindowImage::addLayerPaths(const QStringList &paths, const QStringList &labels,
                                   bool ignoreOverlap,
                                   const QList<visivo::removal::LayerDisplay> &displays)
{
    // One layer loads at a time: the files wait in the queue the VLKB cutouts
    // and the Stokes companions use, and a file that does not overlap the image
    // is reported by the same message (which offers its own window), the others
    // carry on.
    for (int i = 0; i < paths.size(); ++i) {
        if (paths.at(i).isEmpty())
            continue;
        // An empty label keeps the layer's own name (set only when the load ends).
        m_pendingLayerLoads.append({ paths.at(i), labels.value(i), false, ignoreOverlap,
                                     displays.value(i) });
    }
    if (m_pendingLayerLoads.isEmpty())
        return;
    this->showPersistentStatusMessage(
            u"Loading %1 layer(s)..."_s.arg(m_pendingLayerLoads.size()));
    // Nothing starts it if the window is idle, and nothing needs to if it is
    // not: the load that is running pumps the queue when it ends.
    this->pumpLayerQueue();
}














// ── Region interchange (CRTF / DS9) ───────────────────────────────────────────
























void vtkWindowImage::setInteractorStyleImage()
{
    ui->vtk->renderWindow()->GetInteractor()->SetInteractorStyle(
            this->makeImageInteractorStyle());
    this->vtkRender();
}

// The plain vtkInteractorStyleImage windowed the image PROPERTY on a left-drag: a
// post-scale of the coloured pixels that the colour bar and the layer's range never
// showed, and that only an undocumented key took back. The drag now rewrites the
// selected layer's LUT range, as the cube's panes do (Pane2DView), so there is one
// display state, and Reset Display brings it back.
vtkSmartPointer<vtkInteractorStyleImage> vtkWindowImage::makeImageInteractorStyle()
{
    auto style = vtkSmartPointer<LutWindowLevelStyle>::New();
    QPointer<vtkWindowImage> self(this);
    const auto currentLut = [self]() -> vtkLookupTable * {
        if (!self || !self->layers)
            return nullptr;
        const int index = self->currentLayerIndex();
        return index >= 0 && index < self->layers->rowCount() ? self->layers->getLookupTable(index)
                                                              : nullptr;
    };
    style->getLo = [currentLut]() {
        auto *lut = currentLut();
        return lut ? lut->GetTableRange()[0] : 0.;
    };
    style->getHi = [currentLut]() {
        auto *lut = currentLut();
        return lut ? lut->GetTableRange()[1] : 1.;
    };
    style->setRange = [self](double lo, double hi) {
        if (self)
            self->dragDisplayRange(lo, hi);
    };
    // Shift+left pans only with nothing armed: a region, ruler or annotation press is the
    // tool's (its observers act on the same press), and so is a VLKB box selection.
    style->panWithShift = [self]() {
        return self && self->currentViewerMode() == ViewerMode::Pan
                && self->regionMode == RegionMode::None && !self->m_vlkbSelectActive;
    };
    // An annotation waiting for its click owns the press and the drag after it (#891): the
    // arrow is pressed at the tip and dragged to the label, and a text is put down by the
    // press itself; none of them must window the image.
    style->toolOwnsPress = [self]() {
        return self && (self->m_annotPlaceMode != AnnotPlaceMode::None || self->m_annotPressTaken);
    };
    style->dragFinished = [self]() {
        if (self)
            self->updateLUTCustomizer();   // an open range editor shows the new range
    };
    return style;
}

void vtkWindowImage::dragDisplayRange(double lo, double hi)
{
    if (!this->layers || !std::isfinite(lo) || !std::isfinite(hi) || !(hi > lo))
        return;   // a drag can overshoot to an empty or inverted range
    const int index = this->currentLayerIndex();
    if (index < 0 || index >= this->layers->rowCount())
        return;
    auto *lut = this->layers->getLookupTable(index);
    if (!lut)
        return;
    // Through LutScale: on a log stretch a range across zero would otherwise hand
    // VTK one it rejects.
    LutScale::setRange(lut, this->layers->scaleMode(index), lo, hi);
    lut->Build();
    this->userAdjustedDisplayState = true;   // the flag only: no log line per mouse move
    this->vtkRender();
}

void vtkWindowImage::resetDisplay()
{
    if (!this->layers)
        return;
    const int index = this->currentLayerIndex();
    if (index < 0 || index >= this->layers->rowCount())
        return;
    auto *lut = this->layers->getLookupTable(index);
    if (!lut)
        return;
    // Linear first: a table still on a log or square-root stretch would take the
    // autoscale range through that stretch's own rules.
    this->layers->setScaleMode(index, LutScale::Mode::Linear, 2.0);
    this->applyInitialAutoscale(this->layers->getImageData(index), lut, "reset display");
    // The stretch controls and the range editor follow the layer's new state.
    this->showCurrentLayerSettings();
    this->updateLUTCustomizer();
    this->statusBar()->showMessage(u"Display reset: linear stretch, autoscaled range."_s, 3000);
    this->vtkRender();
}

void vtkWindowImage::setInteractorStyleRegion()
{
    vtkNew<DrawingToolInteractorStyle> style;
    ui->vtk->renderWindow()->GetInteractor()->SetInteractorStyle(style);
    this->vtkRender();
}

void vtkWindowImage::elideLayerSettingsHeader()
{
    if (!ui || !ui->labelLayerHdr)
        return;
    const QString full = ui->labelLayerHdr->property("fullText").toString();
    if (full.isEmpty())
        return;
    const int budget = std::max(40, ui->labelLayerHdr->width());
    ui->labelLayerHdr->setText(
            QFontMetrics(ui->labelLayerHdr->font()).elidedText(full, Qt::ElideMiddle, budget));
}

bool vtkWindowImage::eventFilter(QObject *watched, QEvent *event)
{
    if (ui && watched == ui->labelLayerHdr
        && (event->type() == QEvent::Resize || event->type() == QEvent::FontChange)) {
        elideLayerSettingsHeader();
    }
    // The axes are placed at the end of a frame, so a frame drawn at the new size still has
    // the old size's ticks and titles: one more frame once the widget has its size. A dock
    // that opens, a result plot that takes the row under the image, a panel that hides all
    // change it (#916).
    if (ui && watched == ui->vtk && event->type() == QEvent::Resize
        && !this->m_wcsResizeRenderQueued) {
        this->m_wcsResizeRenderQueued = true;
        QTimer::singleShot(0, this, [this]() {
            this->m_wcsResizeRenderQueued = false;
            this->refitImageViewIfUntouched();   // the image stays inside the axes (#1068)
            this->requestWcsOverlayRender();
        });
    }
    // (#577) PgUp / PgDn step through the layers in Step mode, over the image
    // and over the layer list (which would otherwise move its own selection).
    if (ui && this->m_stepActive && event->type() == QEvent::KeyPress
        && (watched == ui->vtk || watched == ui->listLayer)) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->modifiers() == Qt::NoModifier
            && (key->key() == Qt::Key_PageUp || key->key() == Qt::Key_PageDown)) {
            this->stepLayer(key->key() == Qt::Key_PageDown ? +1 : -1);
            return true;
        }
    }
    // (#580) Delete / Backspace on the layer list removes the selected layer.
    // A click on a row takes the focus for the list itself: Delete then reaches
    // the list and not a region selected on the image (#577).
    if (ui && ui->listLayer && watched == ui->listLayer->viewport()
        && event->type() == QEvent::MouseButtonPress) {
        ui->listLayer->setFocus(Qt::MouseFocusReason);
    }
    // The list owns these keys while it has the focus: the image's Delete Region
    // shortcut must not be offered them first.
    if (ui && watched == ui->listLayer && event->type() == QEvent::ShortcutOverride) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
            event->accept();
            return true;
        }
    }
    if (ui && watched == ui->listLayer && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        const int row = ui->listLayer->currentIndex().row();
        if ((key == Qt::Key_Delete || key == Qt::Key_Backspace) && row >= 0) {
            // After the key event: the removal changes the list under it.
            this->requestLayerRemovalLater(row);
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

int vtkWindowImage::currentLayerIndex() const
{
    const int row = ui->listLayer->currentIndex().row();
    // Fall back to the first layer when the list view has no current row but
    // layers exist (e.g. the selection was cleared) — settings always act on a
    // concrete layer rather than silently no-op.
    if (row < 0 && this->layers && this->layers->rowCount() > 0) {
        return 0;
    }
    return row;
}


/// The plane a cube layer shows, read from the backend: channel 0, or the first
/// channel with a finite value when the cube starts blank (the edge channels of
/// a line cube often are). Channel 0 is asked for at full size straight away, so
/// the usual cube costs one request; only a blank one is probed, on small strided
/// planes, before the chosen channel is read at full size. @p note receives what
/// is shown (status line and layer name); the plane's validity and error are the
/// answer's.
static BackendImageResult readFirstCubeChannelWithData(const BackendClient &client,
                                                       const QString &datasetId, int maxLongestSide,
                                                       const QString &stokes, std::string &note)
{
    constexpr int kProbeSide = 64;
    constexpr int kMaxProbes = 512;   // probes, not channels skipped
    // A full plane is up to 8192^2 floats (256 MB): blank-looking probes are confirmed on it
    // only while this much has been read, so a cube that is blank for hundreds of channels
    // does not read hundreds of planes.
    constexpr qint64 kConfirmBudgetBytes = 256ll * 1024 * 1024;
    const auto finite = [](const BackendCubeSliceResult &slice) {
        return slice.valid && slice.data.size() % int(sizeof(float)) == 0
                && visivo::cubelayer::hasFinite(
                        reinterpret_cast<const float *>(slice.data.constData()),
                        static_cast<std::size_t>(slice.data.size()) / sizeof(float));
    };
    BackendCubeSliceResult slice = client.requestSlice(datasetId, u"z"_s, 0, maxLongestSide);
    int channel = 0;
    if (slice.valid && !finite(slice)) {
        const int planes = slice.planes;
        int found = -1;
        bool haveFullPlane = false;   // `slice` is the found channel at full size already
        const qint64 planeBytes = slice.data.size();   // channel 0 is a full plane
        qint64 confirmBudget = kConfirmBudgetBytes;
        for (int k = 1; k < planes && k <= kMaxProbes; ++k) {
            const auto probe = client.requestSlice(datasetId, u"z"_s, k, kProbeSide);
            if (!probe.valid) {
                slice = probe;
                found = -2;
                break;
            }
            if (finite(probe)) {
                found = k;
                break;
            }
            // A small strided plane can miss a sparse channel whose few finite pixels fall
            // between its samples: a blank-looking probe is confirmed on the whole plane
            // before the channel is skipped (#920), within a byte budget: a long blank run is not read in full.
            if (maxLongestSide > kProbeSide && planeBytes <= confirmBudget) {
                confirmBudget -= planeBytes;
                const auto full = client.requestSlice(datasetId, u"z"_s, k, maxLongestSide);
                if (!full.valid) {
                    slice = full;
                    found = -2;
                    break;
                }
                if (finite(full)) {
                    found = k;
                    slice = full;
                    haveFullPlane = true;
                    break;
                }
            }
        }
        if (found == -1) {
            slice = {};
            slice.error = planes > kMaxProbes + 1
                    ? u"No channel with data in the first %1 channels of this cube."_s.arg(kMaxProbes + 1)
                    : u"Every channel of this cube is blank, so there is nothing to show as a "
                      "layer."_s;
        } else if (found > 0) {
            channel = found;
            if (!haveFullPlane)
                slice = client.requestSlice(datasetId, u"z"_s, found, maxLongestSide);
        }
    }
    if (slice.valid)
        note = visivo::cubelayer::describePlane(channel, slice.planes, stokes).toStdString();
    return BackendClient::imageFromSlice(slice);
}

// ── Loading an additional layer that lives on the backend ────────────────────
// The master image already opens remotely: its pixels come from the image
// endpoints and never touch this filesystem. An additional layer could not,
// for one reason only - loadImageLayer() aligns a layer to the master with
// AstroUtils, and AstroUtils could only build a WCS from a FILE. That is not a
// property of the alignment, it is a property of the constructor: the WCS lives
// in the header, and /v1/files/header hands the header over.
//
// So a remote layer is loaded the same way the master is: pixels from
// /v1/image/preview (which returns the plane unchanged when it is small enough,
// and a decimated one when it is not), WCS from the two headers. No file is
// copied to this machine, and the alignment is the SAME arithmetic as the local
// path - the numbers it works on just arrive over HTTP.
static ImageLayerLoadResult loadRemoteImageLayer(const QString &backendUrl,
                                                 const QString &backendToken,
                                                 const QString &sessionId,
                                                 const QString &layerPath,
                                                 const QString &masterPath, bool ignoreOverlap)
{
    ImageLayerLoadResult result;
    result.filepath = layerPath.toStdString();

    BackendClient client(backendUrl, backendToken);
    if (!sessionId.isEmpty())
        client.setSessionId(sessionId);

    // The headers first, and the pixels only if the two images have sky in
    // common: downloading a plane to discover it belongs somewhere else is
    // wasted on a slow link, and on a fast one it is still the wrong answer.
    const auto layerHeaderEarly = client.fileHeader(layerPath);
    const auto masterHeaderEarly = client.fileHeader(masterPath);
    if (!layerHeaderEarly.valid || !masterHeaderEarly.valid) {
        result.errorMessage = "Could not read the FITS headers needed to align this layer.";
        return result;
    }
    const auto cardsOf = [](const QStringList &cards) {
        std::vector<std::string> out;
        out.reserve(static_cast<std::size_t>(cards.size()));
        for (const QString &c : cards)
            out.push_back(c.toStdString());
        return out;
    };
    AstroUtils astroLayer(cardsOf(layerHeaderEarly.cards));
    AstroUtils astroMaster(cardsOf(masterHeaderEarly.cards));
    if (astroMaster.getSecPix() <= 0. || !std::isfinite(astroMaster.getSecPix())) {
        result.errorMessage = "The master image has no usable WCS to align this layer to.";
        return result;
    }
    // The LAYER's plane must be on the sky (#875). Said before the WCS test
    // below, whose "no celestial solution" would hide the reason: a
    // position-velocity cube or an RA-by-velocity image has a WCS, just not a
    // sky one, and the two axes are named. The same check as the local reader.
    const auto layerAxes = visivo::cubelayer::axesOf(astroLayer);
    const visivo::cubelayer::PlaneCheck planeCheck = visivo::cubelayer::checkSkyPlane(layerAxes);
    if (!planeCheck.ok) {
        result.errorMessage = planeCheck.error.toStdString();
        return result;
    }
    // …and the LAYER's own WCS. Without it xy2sky() returns leaving `pos`
    // untouched, so the alignment below would read uninitialised sky coordinates
    // and hand back a layer with spacing 0 at an arbitrary place - marked valid.
    if (astroLayer.getSecPix() <= 0. || !std::isfinite(astroLayer.getSecPix())) {
        result.errorMessage = "This layer has no usable WCS, so it cannot be aligned to the "
                              "image: its FITS header carries no celestial solution.";
        return result;
    }
    // A layer that covers none of the master's sky is placed correctly — off
    // the edge of the image — and is therefore invisible. Refuse it here and
    // let the window offer the only thing that makes sense: its own window.
    if (astroMaster.isSimulation() || astroLayer.isSimulation()) {
        // "Does not overlap" would be a guess: without a celestial solution
        // there is no position to compare, only pixel indices.
        result.errorMessage = "One of these images has no celestial solution in its header (pixel "
                              "coordinates only), so there is no way to line the two up.";
        return result;
    }
    if (!ignoreOverlap && !astroMaster.overlap(astroLayer)) {
        result.noOverlap = true;
        result.errorMessage = "This image covers none of the sky the current image covers, "
                              "so it cannot be layered on top of it.";
        return result;
    }

    const auto opened = client.openDataset(layerPath);
    if (!opened.valid) {
        result.errorMessage = opened.error.isEmpty()
                ? ("The backend could not open " + layerPath.toStdString() + ".")
                : opened.error.toStdString();
        return result;
    }

    // The preview below is all this window ever reads of the layer's dataset
    // (the viewport and tile reads are the master's): it is closed when this
    // load ends, however it ends, or each layer and each contour file would
    // stay registered on the backend until the session expires (#683).
    struct CloseWhenDone
    {
        const BackendClient &client;
        QString datasetId;
        ~CloseWhenDone()
        {
            QString error;
            client.closeDataset(datasetId, error);
        }
    } closeWhenDone{ client, opened.datasetId };

    result.fromCube = visivo::cubelayer::isCubeLayer(opened.kind, 0);

    // One call for both cases: a plane within the budget comes back whole
    // (scale 1), a larger one decimated, exactly as the master's preview does.
    //
    // A cube is not an image to the backend (/v1/image/preview answers 422 for
    // it, #875). Added as a layer it shows its first channel with data, which is
    // the plane the local reader picks too (ImageLayerLoadTask.cpp), so the same
    // file looks the same wherever the backend runs. The plane comes from the
    // cube's own slice route, strided the same way.
    constexpr int kMaxLongestSide = 8192;
    const bool isCube = opened.kind == u"cube"_s;
    BackendImageResult pixels;
    QString route = u"/v1/image/preview"_s;
    if (isCube) {
        route = u"/v1/cube/slice"_s;
        pixels = readFirstCubeChannelWithData(client, opened.datasetId, kMaxLongestSide,
                                              planeCheck.stokes, result.planeNote);
    } else {
        pixels = client.requestImagePreview(opened.datasetId, kMaxLongestSide);
    }
    if (!pixels.valid) {
        // An answer with no reason is still told apart from a silent one: which
        // route, and that the backend itself called it a failure.
        result.errorMessage = pixels.error.isEmpty()
                ? ("The backend answered " + route + " with a failure and no reason.").toStdString()
                : pixels.error.toStdString();
        return result;
    }
    if (pixels.scalarType != u"float32"_s) {
        result.errorMessage = "Unsupported remote layer scalar type.";
        return result;
    }
    const qsizetype expectedBytes = static_cast<qsizetype>(pixels.width) * pixels.height
            * static_cast<qsizetype>(sizeof(float));
    if (pixels.width <= 0 || pixels.height <= 0 || pixels.data.size() != expectedBytes) {
        result.errorMessage = "Invalid remote layer payload.";
        return result;
    }

    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, pixels.width - 1, 0, pixels.height - 1, 0, 0);
    image->AllocateScalars(VTK_FLOAT, 1);
    std::memcpy(image->GetScalarPointer(), pixels.data.constData(),
                static_cast<std::size_t>(expectedBytes));
    result.imageData = image;
    result.scalarRange = { pixels.rangeMin, pixels.rangeMax };

    // Two mappings compose here: the layer's own decimation (displayed pixel ->
    // layer source pixel) and the alignment (layer source pixel -> master pixel).
    const auto decim = ImageLod::layerMapping(pixels.isPreview, pixels.sampleStride,
                                              pixels.fullWidth, pixels.fullHeight, pixels.width,
                                              pixels.height);
    const double scalingFactor = astroLayer.getSecPix() / astroMaster.getSecPix();
    result.spacing = { decim.scaleX * scalingFactor, decim.scaleY * scalingFactor, 1. };

    // Origin and rotation: where the FIRST DISPLAYED pixel sits in master pixels
    // (the source pixel decim.origin, not source (0,0): on a decimated layer those
    // are not the same place), and the tilt of the layer's +Y axis there, measured
    // over 100 DISPLAYED pixels so a decimated layer measures the same arc. The
    // same call as the local path.
    AstroUtils::Placement placement;
    if (astroLayer.placeOnto(astroMaster, decim.originX, decim.originY, 100. * decim.scaleY,
                             placement)) {
        result.origin = { placement.originX, placement.originY, 0. };
        result.rotationDegrees = placement.rotationDegrees;
    } else {
        result.origin = { std::nan(""), std::nan(""), 0. };
        result.rotationDegrees = std::nan("");
    }

    if (!std::isfinite(result.spacing[0]) || !std::isfinite(result.spacing[1])
        || result.spacing[0] <= 0. || result.spacing[1] <= 0.
        || !std::isfinite(result.origin[0]) || !std::isfinite(result.origin[1])
        || !std::isfinite(result.rotationDegrees)) {
        result.imageData = nullptr;
        result.errorMessage = "The alignment of this layer to the image produced no usable "
                              "geometry (incompatible WCS?).";
        return result;
    }

    result.valid = true;
    qDebug().noquote()
            << QStringLiteral("[remote-layer] %1 %2x%3 (source %4x%5) spacing=%6 origin=(%7, %8)")
                       .arg(QFileInfo(layerPath).fileName())
                       .arg(pixels.width).arg(pixels.height)
                       .arg(pixels.fullWidth).arg(pixels.fullHeight)
                       .arg(result.spacing[0])
                       .arg(result.origin[0]).arg(result.origin[1]);
    return result;
}

void vtkWindowImage::openFilterFitsDialog()
{
    if (!this->layers)
        return;
    // The images it can work on: every layer with a file of its own, starting on the
    // selected one (#892). It used to filter the base image whatever was selected.
    namespace ls = visivo::layersource;
    const int master = this->layers->getMasterIndex();
    QList<ls::FilterInput> inputs;
    QList<int> unknownGeometry;   // indexes into inputs whose header is still to be read
    int current = 0;
    for (int row = 0; row < this->layers->rowCount(); ++row) {
        const QString path = row == master ? this->filepath : this->layers->layerFilepath(row);
        if (path.isEmpty())
            continue;
        // The pixel scale is what turns "3 pixels" into something an astronomer can
        // judge, so the dialog is given it rather than left to guess. It is read from the
        // layer's own header (a layer need not share the base image's pixel size), when
        // that is already known; the rest is read in the background below.
        ls::FilterInput input = ls::geometryFromCards(m_layerCards.value(path));
        if (input.pixelArcsec <= 0. || input.width <= 0)
            unknownGeometry << static_cast<int>(inputs.size());
        if (row == master) {
            // What the window already knows of its own image, until the header answers.
            if (input.pixelArcsec <= 0.) {
                const double cdeltX = std::abs(this->remoteDatasetCdelt[0]);
                const double cdeltY = std::abs(this->remoteDatasetCdelt[1]);
                if (std::isfinite(cdeltX) && cdeltX > 0 && std::isfinite(cdeltY) && cdeltY > 0)
                    input.pixelArcsec = 0.5 * (cdeltX + cdeltY) * 3600.0;
            }
            if (input.width <= 0) {
                int dims[3] = { 0, 0, 0 };
                if (auto *image = this->layers->getImageData(master))
                    image->GetDimensions(dims);
                input.width = dims[0];
                input.height = dims[1];
            }
        }
        input.label = this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
        input.path = path;
        if (row == this->currentLayerIndex())
            current = static_cast<int>(inputs.size());
        inputs.append(input);
    }
    if (inputs.isEmpty())
        return;

    auto *dialog = new FilterFitsDialog(inputs, current, this->remoteBackendUrl,
                                        this->remoteBackendToken, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    QPointer<vtkWindowImage> self(this);
    QObject::connect(dialog, &FilterFitsDialog::filtered, this,
                     [self](const QString &path, const QString &inputLabel, const QString &what,
                            const QVariantMap &parameters) {
                         if (!self)
                             return;
                         // Same field, so it passes the overlap check by
                         // construction: a regridded copy covers exactly the
                         // sky the original did.
                         const QString name = visivo::layersource::derivedLayerName(inputLabel, what);
                         self->m_derivedLayerParams.insert(path, parameters);
                         self->addLayerFromBackendPath(path, name);
                     });

    // The headers still to read, off the GUI thread. A failed read is not remembered: the
    // next time the dialog opens it asks again.
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    QPointer<FilterFitsDialog> dlg(dialog);
    for (const int index : std::as_const(unknownGeometry)) {
        const QString path = inputs.at(index).path;
        auto *watcher = new QFutureWatcher<QStringList>(dialog);
        QObject::connect(watcher, &QFutureWatcher<QStringList>::finished, dialog,
                         [self, dlg, watcher, index, path]() {
                             const QStringList cards = watcher->result();
                             watcher->deleteLater();
                             if (cards.isEmpty())
                                 return;
                             if (self)
                                 self->m_layerCards.insert(path, cards);
                             const auto g = visivo::layersource::geometryFromCards(cards);
                             if (dlg)
                                 dlg->setInputGeometry(index, g.width, g.height, g.pixelArcsec);
                         });
        watcher->setFuture(QtConcurrent::run([url, token, path]() -> QStringList {
            BackendClient client(url, token);
            const auto header = client.fileHeader(path);
            return header.valid ? header.cards : QStringList();
        }));
    }
    dialog->open();
}

void vtkWindowImage::recordDerivedLayer(const QString &backendPath)
{
    // The layer a Smooth / Regrid made: a product bound to it, so its parameters are in
    // Session Data and removing either removes both. A layer that was not made by that
    // tool has no entry here.
    const auto it = m_derivedLayerParams.find(backendPath);
    if (it == m_derivedLayerParams.end() || !this->layers)
        return;
    const QVariantMap params = it.value();
    m_derivedLayerParams.erase(it);
    const int row = this->layers->rowCount() - 1;
    if (row < 1)
        return;
    const QString name = this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
    // A counter in the id: the backend can hand the same output path back twice.
    this->registerAnalysisProduct(u"derived"_s, name, params,
                                  this->scopedProductId(u"filtered-%1-%2"_s.arg(backendPath)
                                                                .arg(++m_derivedLayerCount)),
                                  /*resultView=*/{}, /*layerIndex=*/row);
}


void vtkWindowImage::showLayerLoadFailure(const ImageLayerLoadResult &result,
                                          const QString &displayName, bool partOfSet)
{
    const QString path = QString::fromStdString(result.filepath);
    // A load that failed always says so: a layer that vanishes without a word
    // is worse than a generic sentence.
    const QString detail = result.errorMessage.empty()
            ? u"The layer could not be loaded."_s
            : QString::fromStdString(result.errorMessage);

    // Six VLKB cutouts that all fail are six failures, not six dialogs stacked
    // over the window. The first one speaks; the rest are counted in the status
    // bar, which can be read without dismissing anything.
    if (m_layerFailureDialog) {
        ++m_suppressedLayerFailures;
        statusBar()->showMessage(
                u"%1 more layer(s) could not be added; see the open message."_s.arg(
                        m_suppressedLayerFailures),
                6000);
        return;
    }

    auto *box = new QMessageBox(this);
    m_layerFailureDialog = box;
    QObject::connect(box, &QObject::destroyed, this,
                     [this]() { m_suppressedLayerFailures = 0; });
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowTitle(u"Add image layer"_s);
    box->setTextFormat(Qt::PlainText);
    box->setIcon(result.noOverlap ? QMessageBox::Information : QMessageBox::Warning);
    box->setText(path.isEmpty() ? detail
                                : u"%1\n\n%2"_s.arg(QFileInfo(path).fileName(), detail));

    if (!result.noOverlap) {
        box->setStandardButtons(QMessageBox::Ok);
        box->open();
        return;
    }

    // The file is not broken — it is of somewhere else. Two answers make sense,
    // and neither is "layer it anyway and show nothing".
    auto *openOwn = box->addButton(u"Open in New Window"_s, QMessageBox::AcceptRole);
    // The sky bounds behind the refusal come from wcsrange(), which is a
    // bounding box: a rotated field straddling RA = 0 can measure narrower than
    // it is. This is the user's way to overrule us.
    auto *addAnyway = box->addButton(u"Add Anyway"_s, QMessageBox::DestructiveRole);
    box->addButton(QMessageBox::Cancel);
    box->setDefaultButton(openOwn);

    QPointer<vtkWindowImage> self(this);
    QObject::connect(box, &QMessageBox::finished, this,
                     [this, self, box, openOwn, addAnyway, path, displayName, partOfSet]() {
                         if (!self || path.isEmpty())
                             return;
                         QAbstractButton *clicked = box->clickedButton();
                         if (clicked == openOwn) {
                             emit this->openInOwnWindowRequested(path);
                         } else if (clicked == addAnyway) {
                             // Through the queue, not straight into the loader:
                             // another layer may have started while the dialog
                             // was open, and a second future on the one watcher
                             // would strand it. The queue carries the label back
                             // too, so the layer keeps its name and its role.
                             m_pendingLayerLoads.append(
                                     { path, displayName, partOfSet, /*ignoreOverlap=*/true });
                             this->pumpLayerQueue();
                         }
                     });
    box->open();
}


bool vtkWindowImage::layerGoesThroughBackend(const QString &path) const
{
    // WHOSE filesystem is this path on? Every dataset here is opened through the
    // backend, so a path is a BACKEND path. Asking QFile::exists() answers a
    // different question - "is there a file here with that name" - and on a
    // remote backend a client-side file of the same name would be loaded
    // instead, silently: the wrong pixels, and the wrong WCS with them.
    //
    // The filesystem is shared only when the backend is on this machine, which
    // the URL says. Anything else goes through the backend - same watcher, same
    // result, so every caller (Add New Layer, the VLKB cutouts, the Stokes
    // companions) is unaffected.
    const QString backendHost = QUrl(this->remoteBackendUrl).host();
    // A run on a remote backend (--backend) has no local one, even through a
    // tunnel at a localhost address.
    const bool backendIsLocal = !Settings::sessionBackend()
            && (backendHost.isEmpty() || backendHost == u"localhost"_s
            || backendHost == u"127.0.0.1"_s || backendHost == u"::1"_s
            || backendHost == u"0.0.0.0"_s);
    const bool haveBothLocally = QFile::exists(path) && QFile::exists(this->filepath);
    // A compressed layer (.fits.gz, .fz) always goes through the backend, even
    // on this machine: the local WCS reader cannot read a compressed header
    // and took the layer for one without a celestial solution (#57), while
    // the backend reads its header and its decompressed copy.
    const bool compressed = BackendClient::isCompressedFitsName(path)
            || BackendClient::isCompressedFitsName(this->filepath);
    return !this->remoteBackendUrl.isEmpty()
            && (compressed || !(backendIsLocal && haveBothLocally));
}

ImageLayerLoadResult vtkWindowImage::loadAlignedLayer(bool viaBackend, const QString &backendUrl,
                                                      const QString &backendToken,
                                                      const QString &sessionId,
                                                      const QString &layerPath,
                                                      const QString &masterPath,
                                                      bool ignoreOverlap)
{
    if (viaBackend)
        return loadRemoteImageLayer(backendUrl, backendToken, sessionId, layerPath, masterPath,
                                    ignoreOverlap);
    return loadImageLayer(ImageLayerLoadRequest { masterPath.toStdString(), layerPath.toStdString(),
                                                  ignoreOverlap });
}

void vtkWindowImage::addLayerImage(const std::string &filepath, bool ignoreOverlap)
{
    const QString path = QString::fromStdString(filepath);
    if (this->layerGoesThroughBackend(path)) {
        this->setLayerImportEnabled(false);
        m_layerLoadInFlight = true;
        this->showPersistentStatusMessage(
                u"Loading %1 from the backend..."_s.arg(QFileInfo(path).fileName()));
        this->layerLoadWatcher.setFuture(QtConcurrent::run(
                &loadRemoteImageLayer, this->remoteBackendUrl, this->remoteBackendToken,
                this->remoteSessionId, path, this->filepath, ignoreOverlap));
        return;
    }
    this->setLayerImportEnabled(false);
    m_layerLoadInFlight = true;
    this->showPersistentStatusMessage(u"Loading layer..."_s);
    this->layerLoadWatcher.setFuture(QtConcurrent::run(
            &loadImageLayer,
            ImageLayerLoadRequest { this->filepath.toStdString(), filepath, ignoreOverlap }));
}

void vtkWindowImage::applyLoadedLayer(const ImageLayerLoadResult &result)
{
    QElapsedTimer timer;
    timer.start();
    vtkImageSlice *addedActor = this->layers->addLayer(result);
    this->stack->AddImage(addedActor);
    if (result.fromCube)
        m_cubeLayerActors.push_back(addedActor);
    const int masterIndex = this->layers->getMasterIndex();
    const int newLayerIndex = this->layers->rowCount() - 1;

    if (newLayerIndex > masterIndex) {
        // Additional layer: autoscale it independently; leave master untouched
        // so the user's existing display settings are preserved.
        //
        // NaN transparency: resampled VLKB layers fill out-of-bounds pixels with
        // NaN.  If NanColor were white/opaque (the default), those regions would
        // render as a white haze over the master image.  Setting alpha = 0 makes
        // them fully transparent so the master shows through unaffected.
        if (auto *newLut = this->layers->getLookupTable(newLayerIndex)) {
            newLut->SetNanColor(0., 0., 0., 0.);
        }
        this->applyInitialAutoscale(this->layers->getImageData(newLayerIndex),
                                    this->layers->getLookupTable(newLayerIndex),
                                    "vlkb additional layer");
        // Ensure savedLinearDisplayRanges covers all layers.
        if (static_cast<int>(this->savedLinearDisplayRanges.size()) <= newLayerIndex) {
            this->savedLinearDisplayRanges.resize(static_cast<std::size_t>(newLayerIndex + 1),
                                                  { std::numeric_limits<double>::quiet_NaN(),
                                                    std::numeric_limits<double>::quiet_NaN() });
        }
    } else {
        this->applyInitialAutoscale(this->layers->getImageData(masterIndex),
                                    this->layers->getLookupTable(masterIndex), "local apply");
    }
    this->displayStateInitialized = true;
    this->updateLargeImageMode(this->layers->getImageData(masterIndex), "local apply");
    if (this->probeValid) {
        this->refreshProbeOverlay();
    }
    this->updateDataStatePanel();
    this->updateSanityPanel();
    this->vtkRender();
    qDebug().noquote()
            << QStringLiteral("[perf][layer] render after apply: %1 ms").arg(timer.elapsed());
}

void vtkWindowImage::applyInitialAutoscale(vtkImageData *imageData, vtkLookupTable *lut,
                                           const char *context)
{
    if (!imageData || !lut) {
        return;
    }

    int extent[6];
    imageData->GetExtent(extent);
    const int width = extent[1] - extent[0] + 1;
    const int height = extent[3] - extent[2] + 1;
    if (width <= 0 || height <= 0) {
        return;
    }

    const qint64 pixels = static_cast<qint64>(width) * static_cast<qint64>(height);
    const int stride =
            std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(pixels)
                                                             / initialAutoscaleTargetSamples))));

    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(
            std::min<qint64>(pixels, static_cast<qint64>(initialAutoscaleTargetSamples))));
    for (int y = extent[2]; y <= extent[3]; y += stride) {
        for (int x = extent[0]; x <= extent[1]; x += stride) {
            const double value = imageData->GetScalarComponentAsDouble(x, y, 0, 0);
            if (std::isfinite(value)) {
                samples.push_back(value);
            }
        }
    }

    if (samples.empty()) {
        return;
    }

    std::sort(samples.begin(), samples.end());
    double low = percentileFromSorted(samples, initialAutoscaleLowPercent);
    double high = percentileFromSorted(samples, initialAutoscaleHighPercent);

    const double *rawRange = imageData->GetScalarRange();
    const double rawMin = rawRange ? rawRange[0] : low;
    const double rawMax = rawRange ? rawRange[1] : high;
    if (!std::isfinite(low) || !std::isfinite(high) || low >= high) {
        low = rawMin;
        high = rawMax;
    }
    if (!std::isfinite(low) || !std::isfinite(high) || low >= high) {
        return;
    }

    lut->SetTableRange(low, high);
    lut->Build();
    qDebug().noquote()
            << QStringLiteral("[image-autoscale] %1 samples=%2 stride=%3 percentiles=%4..%5 range=%6..%7 raw=%8..%9")
                       .arg(QString::fromUtf8(context))
                       .arg(samples.size())
                       .arg(stride)
                       .arg(initialAutoscaleLowPercent, 0, 'f', 1)
                       .arg(initialAutoscaleHighPercent, 0, 'f', 1)
                       .arg(low, 0, 'g', 12)
                       .arg(high, 0, 'g', 12)
                       .arg(rawMin, 0, 'g', 12)
                       .arg(rawMax, 0, 'g', 12);
}

void vtkWindowImage::updateLargeImageMode(vtkImageData *imageData, const char *context)
{
    const qint64 pixels = imagePixelCount(imageData);
    const bool large = pixels >= largeImagePixelThreshold;
    this->largeImageModeActive = large;
    if (!imageData) {
        return;
    }
    int extent[6];
    imageData->GetExtent(extent);
    const qint64 width = std::max(0, extent[1] - extent[0] + 1);
    const qint64 height = std::max(0, extent[3] - extent[2] + 1);
    const double estimatedMb = static_cast<double>(pixels) * sizeof(float) / (1024.0 * 1024.0);
    qDebug().noquote()
            << QStringLiteral("[image] %1 dims=%2x%3 pixels=%4 est_float_mb=%5 large_mode=%6")
                       .arg(QString::fromUtf8(context))
                       .arg(width)
                       .arg(height)
                       .arg(pixels)
                       .arg(estimatedMb, 0, 'f', 1)
                       .arg(large);
}

void vtkWindowImage::setBaseDisplayAfterLoad(const visivo::removal::LayerDisplay &display)
{
    m_pendingBaseDisplay = display;
    // The layer was shown in a unit of its own (#882): the base opens in it.
    if (display.valid && !display.unit.isEmpty())
        this->brightnessControl()->wantUnit(display.unit);
    else if (display.valid)
        this->brightnessControl()->keepFileUnit();   // not the unit last used for that file (#920)
}

void vtkWindowImage::applyRemoteMasterLayer(const ImageLayerLoadResult &result, bool preserveView)
{
    // The master's actor is replaced: products bound to it follow to the new one.
    QStringList onMaster;
    {
        vtkImageSlice *oldMaster = this->layers->getLayerActor(this->layers->getMasterIndex());
        for (auto it = m_productLayerActor.cbegin(); it != m_productLayerActor.cend(); ++it)
            if (oldMaster && it.value().GetPointer() == oldMaster)
                onMaster << it.key();
    }
    // The model resets with the master: the list loses its selection and the window would
    // fall back to the base layer. A reload that keeps the view (a unit switch, the full
    // image replacing the preview, a streamed region) keeps the user's layer too.
    const int keepRow = preserveView ? ui->listLayer->currentIndex().row() : -1;
    auto *newActor = this->layers->updateMasterLayer(result);
    if (!newActor) {
        return;
    }
    for (const QString &id : std::as_const(onMaster))
        m_productLayerActor[id] = newActor;

    this->stack->SetActiveLayer(this->layers->getMasterIndex());
    this->layerController->activateLayer(this->layers->getMasterIndex());
    if (keepRow >= 0 && keepRow < this->layers->rowCount()) {
        // Selecting the row runs the same settings update as a click on it, and activates it.
        ui->listLayer->setCurrentIndex(this->layers->index(keepRow, 0));
        this->layerController->activateLayer(keepRow);
    }
    this->refreshColourBarTitle();
    auto *imageData = this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
    auto *lut = this->layers ? this->layers->getLookupTable(this->layers->getMasterIndex()) : nullptr;
    // Radio convention: render NaN pixels as transparent so the mosaic
    // footprint doesn't show as a bright white border around the data.
    if (lut) {
        lut->SetNanColor(0., 0., 0., 0.);
    }
    this->remoteDisplayingPreview = result.isPreview;
    this->m_displayAveraged = result.averaged;
    this->remoteFullImageDims = { result.fullWidth, result.fullHeight };
    // The base of a window rebuilt on a layer of another one (#861) shows what that
    // layer showed: set now, so the autoscale below leaves it alone.
    if (m_pendingBaseDisplay.valid) {
        // The range was read off a layer in the unit that layer was shown in; the base is shown
        // in the unit chosen for it (View > Units), which a window opened on that file may
        // already have restored (#879), or the one asked for (wantUnit, #882) and applied
        // when its offers arrive, when the colour range is rescaled with the data. Through the
        // file's unit, so it is right in either case.
        auto pending = std::exchange(m_pendingBaseDisplay, {});
        if (pending.unitScale > 0.0 && std::isfinite(pending.unitScale)) {
            pending.lo /= pending.unitScale;
            pending.hi /= pending.unitScale;
        }
        if (m_brightness && m_brightness->scale() > 0.0 && std::isfinite(m_brightness->scale())) {
            pending.lo *= m_brightness->scale();
            pending.hi *= m_brightness->scale();
        }
        this->applyLayerDisplay(this->layers->getMasterIndex(), pending);
        this->displayStateInitialized = true;
        this->userAdjustedDisplayState = true;
    }
    if (!this->displayStateInitialized && !this->userAdjustedDisplayState) {
        this->applyInitialAutoscale(imageData, lut, result.isPreview ? "remote preview" : "remote full");
        this->displayStateInitialized = true;
    } else if (lut) {
        lut->Build();
    }
    // A viewport-LOD reload swaps in a small sub-region; large-image mode reflects
    // the FULL image (unchanged) so don't recompute it from the sub-image dims.
    if (!preserveView) {
        this->updateLargeImageMode(imageData, "remote apply");
    }
    auto *renderWindow = ui && ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *renderer = renderWindow ? renderWindow->GetRenderers()->GetFirstRenderer() : nullptr;
    const bool validExtent = isImageExtentUsable(imageData);
    qDebug().noquote()
            << QStringLiteral("[remote-image] apply extents x=%1..%2 y=%3..%4 valid=%5")
                       .arg(imageData ? imageData->GetExtent()[0] : -1)
                       .arg(imageData ? imageData->GetExtent()[1] : -1)
                       .arg(imageData ? imageData->GetExtent()[2] : -1)
                       .arg(imageData ? imageData->GetExtent()[3] : -1)
                       .arg(validExtent);
    // Reset the camera only on a fresh load; a viewport-LOD reload MUST keep the
    // user's current zoom/pan (that camera is what drove the tile request).
    if (renderer && !preserveView) {
        this->fitImageView();
        // The view of a fresh load is the one just loaded: nothing to stream for it.
        this->m_lodCameraWatch.adopt(this->imageCameraPose());
        this->m_linkCameraTracker.adopt(this->imageCameraPose());
    }
    this->invalidateWcsOverlayCache();
    if (!validExtent) {
        hideCustomWcsOverlay(this->overlayXAxis, this->overlayYAxis, this->overlayXTitleActor,
                             this->overlayYTitleActor, this->overlayXTickActors,
                             this->overlayYTickActors);
    }
    if (this->probeValid) {
        this->refreshProbeOverlay();
        // The profile reads the new pixels (a unit switch reloads them), not the old ones.
        this->updateProbeProfile();
    }
    this->m_loadingActor->VisibilityOff();
    // A region placed before these pixels arrived (a rebuilt window gets its
    // regions while its image still loads) was measured on nothing: measure it
    // on the image now.
    this->updateRegionReadout();

    // ── Defer heavy work by one event-loop tick ─────────────────────────
    // The synchronous parts above (data swap, NaN-color, autoscale on a
    // strided sample) are cheap. The expensive parts are:
    //   - setupContourPipeline() — calls vtkImageData::GetScalarRange() over
    //     the full image (O(N) on tens of millions of pixels)
    //   - updateLUTCustomizer() — re-inits the LUT editor with the new data
    //   - renderWindow->Render() — GPU texture upload of the full-res image
    //   - requestWcsOverlayRender() — recomputes the WCS axis ticks
    // For a 7500×7500 image the GPU upload alone can take 200–500 ms and
    // freezes the UI thread the same way the cube viewer's volume upload
    // used to. Mirror the cube viewer fix (applyCubeOpenResult): pump
    // pending paint / status events first, then let the upload happen.
    QPointer<vtkWindowImage> self(this);
    QTimer::singleShot(50, this, [self]() {
        if (!self) return;
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

        QElapsedTimer renderTimer;
        renderTimer.start();
        // Point the contour overlay at the new real image data (the initial
        // call at construction time ran on a placeholder with no pixels).
        // Rebuilt only when contours are already visible — in the common case
        // (contours off during preview→full swap) we just mark the pipeline
        // dirty so setContoursVisible(true) rebuilds lazily. This avoids a
        // 10–20 s contour pass on multi-megapixel images while the user never
        // even asked for contours.
        if (self->m_contoursVisible) {
            self->setupContourPipeline();
        } else {
            self->m_contourPipelineDirty = true;
        }
        self->updateLUTCustomizer();
        if (self->ui && self->ui->vtk && self->ui->vtk->renderWindow()) {
            self->ui->vtk->renderWindow()->Render();
        }
        self->requestWcsOverlayRender();
        // Status-bar panels — computeBlankFraction is now stride-sampled
        // (~250k samples), so updateSanityPanel is cheap even on huge
        // images, but we still keep it here so the GPU upload above gets
        // first priority.
        self->updateDataStatePanel();
        self->updateSanityPanel();
        // An open histogram counts the pixels that are on screen now (a reload in another
        // unit, the full-resolution image replacing the preview).
        self->syncHistogramPanel(/*resample=*/true);
        qDebug().noquote()
                << QStringLiteral("[perf][image] deferred apply (GPU upload): %1 ms")
                           .arg(renderTimer.elapsed());
    });
    qDebug().noquote()
            << QStringLiteral("[remote-image] applied mode=%1 display=%2x%3 full=%4x%5")
                       .arg(result.isPreview ? QStringLiteral("preview") : QStringLiteral("full"))
                       .arg(imageData ? imageData->GetDimensions()[0] : 0)
                       .arg(imageData ? imageData->GetDimensions()[1] : 0)
                       .arg(result.fullWidth)
                       .arg(result.fullHeight);
}

void vtkWindowImage::startRemoteFullResolutionLoad()
{
    if (this->remoteFullImageWatcher.isRunning() || m_remoteFullInFlight) {
        return;
    }
    m_remoteFullInFlight = true;
    this->transitioningToFull = true;
    this->suspendLutEditorUpdates = true;
    qDebug().noquote()
            << QStringLiteral("[remote-image] requesting full-resolution image (tiled) dataset=%1")
                       .arg(this->remoteDatasetId);
    // Assemble the full-resolution image from pyramid tiles: each tile is a
    // bounded out-of-core read on the backend, so mosaics too large for a single
    // /v1/image/full call load without OOMing the backend. 512 px balances
    // request count against per-tile payload size.
    constexpr int kFullResTileSize = 512;
    this->remoteFullImageWatcher.setFuture(
            QtConcurrent::run(&fetchRemoteImageLayerTiled, this->remoteBackendUrl,
                              this->remoteDatasetId, this->filepath, kFullResTileSize,
                              this->remoteLoadGeneration, this->remoteSessionId,
                              this->remoteBackendToken));
}

bool vtkWindowImage::isBusy() const
{
    // The companion listing counts too: it ends in a layer load, and a second
    // import starting on top of it replaces the single layer watcher's future
    // and overwrites m_pendingVlkbDisplayName - layers silently lost or
    // mislabelled.
    //
    // m_layerLoadInFlight first: a QFutureWatcher stops reporting isRunning()
    // the moment its future FINISHES, which is before its finished() slot has
    // run. A layer asked for in that gap looked like an idle window, started
    // its own load, and setFuture() on the watcher threw away the pending
    // finished() of the layer before it - that layer was never applied. Three
    // VLKB cutouts finishing together lost one this way. The flag stays up
    // until the slot has run.
    // The master's two loads have the same gap, with the same flags.
    return m_layerLoadInFlight || m_remotePreviewInFlight || m_remoteFullInFlight
            || this->layerLoadWatcher.isRunning()
            || this->remoteImageWatcher.isRunning()
            || this->remoteFullImageWatcher.isRunning()
            || this->m_stokesListingWatcher.isRunning()
            // The source of a handover keeps its datasets and layers until the
            // replacement has what it needs (#577).
            || this->m_handoverActive;
}

QString vtkWindowImage::baseName() const
{
    return visivo::datasetDisplayName(this->filepath);
}

void vtkWindowImage::setWindowNote(const QString &note)
{
    QString title = visivo::isReceivedCopy(this->filepath)
            ? u"%1 - VisIVO Visual Analytics"_s.arg(visivo::datasetDisplayName(this->filepath))
            : u"VisIVO Visual Analytics"_s;
    if (!note.isEmpty())
        title += u" - %1"_s.arg(note);
    this->setWindowTitle(title);
}

void vtkWindowImage::setHandoverActive(bool on)
{
    m_handoverActive = on;
}

void vtkWindowImage::announceLayerQueueIdle()
{
    if (!m_pendingLayerLoads.isEmpty() || m_layerLoadInFlight || this->isBusy())
        return;
    const int failures = m_layerLoadFailures;
    m_layerLoadFailures = 0;
    emit this->layerQueueIdle(failures);
}

LinkedCameraSync::Pose vtkWindowImage::imageCameraPose() const
{
    LinkedCameraSync::Pose pose;
    auto *renderWindow = ui && ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *renderer = renderWindow ? renderWindow->GetRenderers()->GetFirstRenderer() : nullptr;
    auto *camera = renderer ? renderer->GetActiveCamera() : nullptr;
    if (!camera) {
        return pose;
    }
    camera->GetPosition(pose.position.data());
    camera->GetFocalPoint(pose.focalPoint.data());
    camera->GetViewUp(pose.viewUp.data());
    pose.viewAngle = camera->GetViewAngle();
    pose.parallelScale = camera->GetParallelScale();
    return pose;
}

bool vtkWindowImage::restoreImageCameraPose(const LinkedCameraSync::Pose &pose)
{
    auto *renderWindow = ui && ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *renderer = renderWindow ? renderWindow->GetRenderers()->GetFirstRenderer() : nullptr;
    auto *camera = renderer ? renderer->GetActiveCamera() : nullptr;
    if (!camera || !(pose.parallelScale > 0.0) || this->imageCameraPose() == pose)
        return false;
    camera->SetPosition(pose.position.data());
    camera->SetFocalPoint(pose.focalPoint.data());
    camera->SetViewUp(pose.viewUp.data());
    camera->SetParallelScale(pose.parallelScale);
    renderer->ResetCameraClippingRange();
    return true;
}

void vtkWindowImage::onImageCameraFrame()
{
    const LinkedCameraSync::Pose pose = this->imageCameraPose();
    // Issue #362: this frame went out with the labels of the camera before it.
    if (this->m_overlayFollow.frame(pose) && this->m_overlayRedrawTimer) {
        this->m_overlayRedrawTimer->start();
    }
    if (this->m_lodCameraWatch.moved(pose)) {
        this->onImageInteractionSettled();
    }
    this->onLinkedCameraFrame();
}

void vtkWindowImage::onImageInteractionSettled()
{
    // A camera pan/zoom ended — (re)arm the debounce so a burst of end-events
    // collapses into a single stream request once the view is quiet.
    if (this->m_viewportLodEnabled && this->m_lodSettleTimer) {
        this->m_lodSettleTimer->start();
    }
}

void vtkWindowImage::maybeStreamViewportLod()
{
    if (!this->m_viewportLodEnabled || this->isBusy() || this->m_viewportLodWatcher.isRunning()) {
        return;
    }
    // Don't re-stream while the user is drawing/probing (the master swap would
    // disturb the region/measurement in progress).
    if (this->probeModeActive || this->regionMode != RegionMode::None
        || this->m_measMode != MeasurementMode::None) {
        return;
    }
    auto *renderWindow = ui && ui->vtk ? ui->vtk->renderWindow() : nullptr;
    auto *renderer = renderWindow ? renderWindow->GetRenderers()->GetFirstRenderer() : nullptr;
    auto *camera = renderer ? renderer->GetActiveCamera() : nullptr;
    if (!renderer || !camera) {
        return;
    }
    // A pan or zoom still in progress (the mouse held still mid-drag): wait for
    // its end, as the debounce did when it listened to EndInteractionEvent.
    auto *interactor = renderWindow->GetInteractor();
    auto *style = interactor ? vtkInteractorStyle::SafeDownCast(interactor->GetInteractorStyle())
                             : nullptr;
    if (style && style->GetState() != VTKIS_NONE) {
        if (this->m_lodSettleTimer) {
            this->m_lodSettleTimer->start();
        }
        return;
    }
    // The size of the first renderer's viewport: the window's own, or the top-left panel's.
    const int *sz = renderer->GetSize();
    if (!sz || sz[0] <= 0 || sz[1] <= 0) {
        return;
    }
    // Raw viewport rectangle in WORLD coords (== full-res source pixels, since the
    // image world extent equals the full-res grid). NOT clamped to the currently
    // displayed sub-image — we must see the whole panned-to region to know which
    // tiles to fetch; viewportAssembly() clamps to the full image itself.
    const double *fp = camera->GetFocalPoint();
    const double halfH = camera->GetParallelScale();
    const double halfW = halfH * static_cast<double>(sz[0]) / static_cast<double>(sz[1]);
    const double rx0 = fp[0] - halfW, rx1 = fp[0] + halfW;
    const double ry0 = fp[1] - halfH, ry1 = fp[1] + halfH;
    const double viewportH = static_cast<double>(sz[1]);

    const ImageLod::TileGrid grid{ this->m_lodFullWidth, this->m_lodFullHeight,
                                   this->m_lodTileSize, this->m_lodNumLevels };
    const ImageLod::ViewportAssembly va =
            ImageLod::viewportAssembly(rx0, ry0, rx1, ry1, viewportH, grid, 1);
    if (!va.valid) {
        return;
    }
    const std::array<int, 5> sig{ { va.level, va.txMin, va.txMax, va.tyMin, va.tyMax } };
    if (sig == this->m_lodApplied) {
        return;   // same region + level already displayed
    }
    this->m_lodPending = sig;
    qDebug().noquote()
            << QStringLiteral("[viewport-lod] stream level=%1 tiles x[%2..%3] y[%4..%5] "
                              "view=[%6..%7, %8..%9] vpH=%10")
                       .arg(va.level).arg(va.txMin).arg(va.txMax).arg(va.tyMin).arg(va.tyMax)
                       .arg(rx0, 0, 'f', 0).arg(rx1, 0, 'f', 0)
                       .arg(ry0, 0, 'f', 0).arg(ry1, 0, 'f', 0)
                       .arg(viewportH, 0, 'f', 0);
    const int gen = ++this->m_lodGeneration;
    this->m_viewportLodWatcher.setFuture(QtConcurrent::run(
            &fetchRemoteImageLayerViewport, this->remoteBackendUrl, this->remoteDatasetId,
            this->filepath, this->m_lodFullWidth, this->m_lodFullHeight, this->m_lodNumLevels,
            this->m_lodTileSize, rx0, ry0, rx1, ry1,
            viewportH, gen, this->remoteSessionId, this->remoteBackendToken));
}

void vtkWindowImage::onViewportLodReady()
{
    const auto result = this->m_viewportLodWatcher.result();
    if (result.requestGeneration != this->m_lodGeneration) {
        qDebug().noquote() << QStringLiteral("[viewport-lod] discarded stale gen=%1 current=%2")
                                      .arg(result.requestGeneration).arg(this->m_lodGeneration);
        return;
    }
    if (!result.valid || !result.imageData) {
        qDebug().noquote() << QStringLiteral("[viewport-lod] stream failed: %1")
                                      .arg(QString::fromStdString(result.errorMessage));
        // The view may have moved while this (failed) fetch was in flight, and the
        // debounce that would have re-checked was dropped by the isRunning() guard.
        // Re-arm so a transient tile failure self-heals — but bounded so a dead
        // backend isn't polled forever.
        if (++this->m_lodConsecutiveFailures <= 3 && this->m_lodSettleTimer) {
            this->m_lodSettleTimer->start();
        }
        return;
    }
    this->m_lodConsecutiveFailures = 0;
    this->applyRemoteMasterLayer(result, /*preserveView=*/true);
    this->m_lodApplied = this->m_lodPending;   // this view is now displayed
    this->watchImagePyramid(result);
    // The view may have moved again while the tiles were fetching — re-check.
    this->maybeStreamViewportLod();
}

void vtkWindowImage::watchImagePyramid(const ImageLayerLoadResult &result)
{
    if (result.pyramidState != "building") {
        return;
    }
    this->showImagePyramidProgress(result.pyramidProgress);
    if (!this->m_pyramidPollTimer) {
        this->m_pyramidPollTimer = new QTimer(this);
        this->m_pyramidPollTimer->setSingleShot(true);
        this->m_pyramidPollTimer->setInterval(2000);
        QObject::connect(this->m_pyramidPollTimer, &QTimer::timeout, this,
                         &vtkWindowImage::probeImagePyramid);
    }
    if (!this->m_pyramidPollTimer->isActive() && !this->m_pyramidProbeWatcher.isRunning()) {
        this->m_pyramidPollTimer->start();
    }
}

void vtkWindowImage::showImagePyramidProgress(double progress)
{
    // In the data-state panel, not the status bar's message: the cursor
    // readout writes there at every mouse move.
    this->m_pyramidBuildProgress = progress;
    this->updateDataStatePanel();
}

void vtkWindowImage::probeImagePyramid()
{
    // The coarsest tile: one small read, and its answer carries the build's state.
    const int level = std::max(0, this->m_lodNumLevels - 1);
    const int tileSize = this->m_lodTileSize;
    const QString url = this->remoteBackendUrl, dataset = this->remoteDatasetId;
    const QString session = this->remoteSessionId, token = this->remoteBackendToken;
    this->m_pyramidProbeWatcher.setFuture(QtConcurrent::run(
            [url, dataset, session, token, level, tileSize]() -> QPair<QString, double> {
                BackendClient client(url, token);
                client.setSessionId(session);
                const auto t = client.requestImageTile(dataset, level, 0, 0, tileSize);
                if (!t.valid) {
                    return { QString(), 0.0 };
                }
                return { t.pyramidState, t.pyramidProgress };
            }));
}

void vtkWindowImage::onImagePyramidProbed()
{
    const auto [state, progress] = this->m_pyramidProbeWatcher.result();
    if (state.isEmpty()) {
        // No answer (a dropped tunnel, a busy backend): ask again, a few times.
        if (++this->m_pyramidProbeFailures <= 5) {
            this->m_pyramidPollTimer->start();
        }
        return;
    }
    this->m_pyramidProbeFailures = 0;
    if (state != u"building"_s) {
        this->m_pyramidBuildProgress = -1.0;
        this->updateDataStatePanel();
    }
    if (state == u"building"_s) {
        this->showImagePyramidProgress(progress);
        this->m_pyramidPollTimer->start();
        return;
    }
    if (state == u"ready"_s) {
        // The view on screen was assembled from sampled tiles: stream it again,
        // averaged, keeping the camera where it is.
        this->m_lodApplied = { -1, -1, -1, -1, -1 };
        this->maybeStreamViewportLod();
        // Not streamed now (a load in flight, a region being drawn, the probe
        // on): ask again until it is.
        if (!this->m_viewportLodWatcher.isRunning()) {
            if (this->m_viewportLodEnabled) {
                this->m_pyramidPollTimer->start();
            }
        } else {
            this->statusBar()->showMessage(u"Averaged overviews ready."_s, 3000);
        }
    } else if (state == u"failed"_s) {
        this->statusBar()->showMessage(
                u"The averaged overviews of this image could not be built; "
                u"its coarse levels stay sampled."_s, 6000);
    }
}

void vtkWindowImage::showPersistentStatusMessage(const QString &text, int minDurationMs)
{
    this->statusMessageClearTimer.stop();
    this->persistentStatusActive = true;
    this->statusMessageMinDurationMs = minDurationMs;
    this->statusMessageElapsed.restart();
    this->statusBar()->showMessage(text);
}

void vtkWindowImage::clearPersistentStatusMessage()
{
    if (!this->persistentStatusActive) {
        this->statusBar()->clearMessage();
        return;
    }

    const int remaining = this->statusMessageMinDurationMs - this->statusMessageElapsed.elapsed();
    if (remaining <= 0) {
        this->persistentStatusActive = false;
        this->statusBar()->clearMessage();
        return;
    }

    this->statusMessageClearTimer.start(remaining);
}

void vtkWindowImage::setLayerImportEnabled(bool enabled)
{
    // Layer stacking via local FITS files is a visualization-only feature that
    // reads files directly on the client desktop for rendering purposes only.
    // It is not an authoritative data operation and is kept as an adapter.
    ui->actionAddFITS->setEnabled(enabled);
    // The sidebar button is the same action: it must grey out with it, or a
    // second load would be started while the first is still running.
    if (ui->btnAddLayer)
        ui->btnAddLayer->setEnabled(enabled);
}









void vtkWindowImage::updateDataStatePanel()
{
    if (!this->dataStateLabel) {
        return;
    }

    auto *imageData = this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
    QString representation = this->remoteDisplayingPreview ? u"Preview image"_s : u"Full image"_s;
    // Below full resolution, what a displayed pixel is (issue #85): the mean of
    // its block of source pixels, or one source pixel of the block.
    if (imageData) {
        double spacing[3];
        imageData->GetSpacing(spacing);
        const int block = qRound(spacing[0]);
        if (spacing[0] > 1.001) {
            representation += this->m_displayAveraged
                    ? u" (each pixel the mean of %1\u00d7%1)"_s.arg(block)
                    : u" (sampled: 1 pixel in %1\u00d7%1)"_s.arg(block);
        }
    }
    if (this->m_pyramidBuildProgress >= 0.0) {
        representation += u" | Building averaged overviews\u2026 %1%"_s.arg(
                qRound(100.0 * this->m_pyramidBuildProgress));
    }
    const QString loadedBounds = formatImageBoundsSummary(imageData);
    const QString datasetBounds = (this->remoteFullImageDims[0] > 0 && this->remoteFullImageDims[1] > 0)
            ? u"x=0..%1 y=0..%2"_s.arg(this->remoteFullImageDims[0] - 1).arg(this->remoteFullImageDims[1] - 1)
            : loadedBounds;
    const QString axis3 = u"Axis3: n/a"_s;
    const QString degenerateSummary = this->remoteDegenerateAxesSummary;
    // In a narrow window the bounds are left out first; the tooltip has the whole line.
    QList<ReadoutLabel::Field> fields{
        { representation, 0 },
        { u"Loaded: %1"_s.arg(loadedBounds), 2 },
        { u"Dataset: %1"_s.arg(datasetBounds), 3 },
        { u"WCS: %1"_s.arg(this->currentWcsFrameLabel()), 1 },
        { axis3, 4 },
    };
    if (!degenerateSummary.isEmpty())
        fields.append({ u"Collapsed axes"_s, 1 });
    this->dataStateLabel->setFields(fields, u" | "_s);
    const QString about =
            u"Persistent data state: origin, representation, loaded bounds, dataset bounds, "
            u"current WCS frame."_s;
    this->dataStateLabel->setToolTip(
            u"%1\n%2%3"_s.arg(about, this->dataStateLabel->fullText(),
                              degenerateSummary.isEmpty() ? QString()
                                                          : u"\n"_s + degenerateSummary));
}

void vtkWindowImage::updateWcsStatusIndicator()
{
    if (!this->wcsStatusLabel) {
        return;
    }
    if (this->remoteWcsStatus.compare(u"ok"_s, Qt::CaseInsensitive) == 0) {
        this->wcsStatusLabel->clear();
        this->wcsStatusLabel->setToolTip({});
        this->wcsStatusLabel->hide();
        this->wcsDiagnosticPublished = false;
        return;
    }

    const bool degraded = this->remoteWcsStatus.compare(u"degraded"_s, Qt::CaseInsensitive) == 0;
    const QString message =
            this->remoteWcsWarningMessage.isEmpty()
            ? (degraded ? u"Remote dataset opened with degraded WCS metadata."_s
                        : u"Remote dataset opened with sanitized WCS metadata."_s)
            : this->remoteWcsWarningMessage;
    this->wcsStatusLabel->setText(degraded ? u"WCS degraded"_s : u"WCS repaired"_s);
    this->wcsStatusLabel->setStyleSheet(
            degraded
                    ? u"QLabel { padding-left: 8px; font-weight: 700; color: #b54708; }"_s
                    : u"QLabel { padding-left: 8px; font-weight: 600; color: #9a6700; }"_s);
    this->wcsStatusLabel->setToolTip(message);
    this->wcsStatusLabel->show();
    if (!this->wcsDiagnosticPublished) {
        DiagnosticsManager::instance()->publish(
                DiagnosticsLevel::Warning,
                DiagnosticsCategory::WCS, QStringLiteral("vtkWindowImage"), message,
                this->remoteDatasetId, this->remoteSessionId, QStringLiteral("dataset-open"));
        this->wcsDiagnosticPublished = true;
    }
}

void vtkWindowImage::updateSanityPanel()
{
    if (!this->sanityLabel) {
        return;
    }

    // In dynamic-spectrum mode, the celestial-WCS checks would always
    // complain ("RA/Dec missing") because the axes are time/frequency.
    // setDynamicSpectrumMode() already pinned a fixed label; don't
    // overwrite it.
    if (m_dynamicSpectrumMode) {
        return;
    }

    std::array<QString, 3> ctype = this->remoteDatasetCtype;
    std::array<QString, 3> cunit = this->remoteDatasetCunit;
    std::array<double, 3> crval = this->remoteDatasetCrval;
    std::array<double, 3> crpix = this->remoteDatasetCrpix;
    std::array<double, 3> cdelt = this->remoteDatasetCdelt;
    auto *imageData = this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr;
    const auto report = buildImageSanityReport(
            ctype, cunit, crval, crpix, cdelt, imageData,
            visivo::plutoview::isCartesianViewPath(this->selectedLayerPath()));
    this->sanityLabel->setText(report.summary);
    this->sanityLabel->setToolTip(report.details);
}













void vtkWindowImage::vtkRender()
{
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::changeLegendWCS()
{
    const int wcs = this->selectedWcsFrame();
    this->applyDefaultWcsFormatForSelectedFrame();
    this->invalidateWcsOverlayCache();
    qDebug().noquote()
            << QStringLiteral("[wcs] overlay using selected frame %1")
                       .arg(wcs == WCS_GALACTIC ? u"Galactic"_s
                                                : (wcs == WCS_J2000 ? u"FK5"_s : u"Ecliptic"_s));
    this->updateDataStatePanel();
    this->updateSanityPanel();
    this->refreshWcsOverlayImmediately();
    // The row / column profile of the probe is in the frame shown: draw it again in this one.
    this->updateProbeProfile();
}

void vtkWindowImage::onColorMapActivated(const QString &name)
{
    if (!visivo::colourmap::isMoreMaps(name)) {
        this->changeCurrentColorMap();
        return;
    }
    if (visivo::colourmap::stepping(ui->comboLut))
        return;   // a wheel turn or key passing over it, which the combo puts back
    // "More maps…" asks for the registry picker; the combo returns to the layer's own
    // map whatever the pick (changeCurrentColorMap applies the pick).
    const auto state = this->layerController->layerViewState(this->currentLayerIndex());
    const QString current = state.valid ? QString::fromStdString(state.colorMapName) : QString();
    const QString picked = visivo::colourmap::pickFromRegistry(this, current);
    visivo::colourmap::show(ui->comboLut, picked.isEmpty() ? current : picked);
    if (!picked.isEmpty())
        this->changeCurrentColorMap();
}

void vtkWindowImage::changeCurrentColorMap()
{
    this->applyColorMap(ui->comboLut->currentText());
}

void vtkWindowImage::applyColorMap(const QString &name)
{
    qDebug().noquote() << QStringLiteral("[image] color map change index=%1 map=%2")
                                  .arg(this->currentLayerIndex())
                                  .arg(name);
    const QString before = this->currentColorMapName();
    this->layerController->setCurrentColorMap(this->currentLayerIndex(), name.toStdString());
    this->markDisplayStateAdjusted("color map");
    this->followColorMapChange(before);
    this->vtkRender();
}

QString vtkWindowImage::currentColorMapName() const
{
    return QString::fromStdString(
            this->layerController->layerViewState(this->currentLayerIndex()).colorMapName);
}

void vtkWindowImage::followColorMapChange(const QString &before)
{
    // An editor left on the old map would put it back with its Apply (#1138). Only for a map
    // that changed: the same one picked again must not drop what is being typed in the editor.
    if (this->currentColorMapName() != before)
        this->updateLUTCustomizer();
}

// ── Copilot actions ──────────────────────────────────────────────────────────
// The image viewer handles the directive types that make sense in 2-D (colour
// map, camera). Cube-only types (goto_channel, render/blend mode, threshold) are
// ignored. Display-only and reversible: a snapshot is taken before each batch.

void vtkWindowImage::applyCopilotActions(const QList<QJsonObject> &actions)
{
    // Only these directive types apply in 2-D; if the batch has none (all
    // cube-only), do nothing — don't overwrite the undo slot or claim a change.
    // Map a scale name to a LutScale::Mode; returns false for an unknown scale.
    auto parseScale = [](const QString &raw, LutScale::Mode &out) -> bool {
        const QString s = raw.trimmed().toLower();
        if (s == u"linear"_s) { out = LutScale::Mode::Linear; return true; }
        if (s == u"log"_s)    { out = LutScale::Mode::Log;    return true; }
        if (s == u"sqrt"_s)   { out = LutScale::Mode::Sqrt;   return true; }
        if (s == u"square"_s) { out = LutScale::Mode::Square; return true; }
        if (s == u"power"_s)  { out = LutScale::Mode::Power;  return true; }
        return false;
    };

    int applicable = 0;
    bool batchSetsColormap = false;
    bool batchSetsScale = false;
    bool batchResetsCamera = false;
    for (const QJsonObject &a : actions) {
        const QString t = a.value(u"type"_s).toString();
        LutScale::Mode m{};
        if (t == u"set_colormap"_s) { ++applicable; batchSetsColormap = true; }
        else if (t == u"reset_camera"_s) { ++applicable; batchResetsCamera = true; }
        else if (t == u"set_scaling"_s && parseScale(a.value(u"scale"_s).toString(), m)) {
            ++applicable; batchSetsScale = true;
        }
    }
    if (applicable == 0)
        return;

    auto *renderer = (ui && ui->vtk && ui->vtk->renderWindow())
            ? ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer()
            : nullptr;

    this->m_copilotUndo = CopilotSnapshot{};
    this->m_copilotUndo.valid = true;
    // Snapshot the CURRENT layer index, so Undo restores that exact layer even if
    // the user switches layers before undoing. Capture only what the batch touches.
    this->m_copilotUndo.layerIndex = this->currentLayerIndex();
    const int idx = this->m_copilotUndo.layerIndex;
    if (batchSetsColormap && this->layerController) {
        this->m_copilotUndo.colormap = QString::fromStdString(
                this->layerController->layerViewState(idx).colorMapName);
        this->m_copilotUndo.colormapCaptured = true;
    }
    if (batchSetsScale && this->layers && idx >= 0 && idx < this->layers->rowCount()) {
        this->m_copilotUndo.scaleMode = this->layers->scaleMode(idx);
        this->m_copilotUndo.scaleGamma = this->layers->scaleGamma(idx);
        // Log clamps the LUT table range to positive; capture it so Undo can put
        // back a range that spanned negatives (e.g. a linear [-5, 10]).
        if (auto *lut = this->layers->getLookupTable(idx)) {
            const double *r = lut->GetTableRange();
            this->m_copilotUndo.lutRange[0] = r ? r[0] : 0.0;
            this->m_copilotUndo.lutRange[1] = r ? r[1] : 1.0;
        }
        this->m_copilotUndo.scaleCaptured = true;
    }
    if (batchResetsCamera && renderer) {
        if (auto *cam = renderer->GetActiveCamera()) {
            cam->GetPosition(this->m_copilotUndo.camPos);
            cam->GetFocalPoint(this->m_copilotUndo.camFoc);
            cam->GetViewUp(this->m_copilotUndo.camUp);
            this->m_copilotUndo.camScale = cam->GetParallelScale();
            this->m_copilotUndo.cameraCaptured = true;
        }
    }

    for (const QJsonObject &a : actions) {
        const QString type = a.value(u"type"_s).toString();
        if (type == u"set_colormap"_s) {
            const QString want = a.value(u"name"_s).toString().trimmed();
            for (const std::string &n : ColorMaps::GetColorMapNames()) {
                const QString qn = QString::fromStdString(n);
                if (qn.compare(want, Qt::CaseInsensitive) == 0) {
                    // The name itself, not the combo's text: the combo shows only what it
                    // lists (MinMax is not a colour map to pick from there).
                    visivo::colourmap::show(ui->comboLut, qn);
                    this->applyColorMap(qn);
                    break;
                }
            }
        } else if (type == u"set_scaling"_s && this->layers) {
            LutScale::Mode mode{};
            if (parseScale(a.value(u"scale"_s).toString(), mode)
                && idx >= 0 && idx < this->layers->rowCount()) {
                // Log needs positive values in range; skip (like the LUT editor)
                // rather than collapse to a degenerate range on an all-≤0 image.
                bool ok = true;
                if (mode == LutScale::Mode::Log) {
                    auto *img = this->layers->getImageData(idx);
                    const double floor = img
                            ? sampledPositiveFloor(img, initialAutoscaleTargetSamples)
                            : 0.0;
                    if (!(floor > 0.0) || !std::isfinite(floor)) {
                        ok = false;
                        this->statusBar()->showMessage(
                                tr("Log scale needs positive values in the visible range."), 3000);
                    }
                }
                if (ok) {
                    // Canonical per-layer stretch API (same one the LUT editor
                    // uses), keeping its gamma. dataChanged re-renders; Undo
                    // restores mode+gamma+range exactly.
                    this->layers->setScaleMode(idx, mode, this->layers->scaleGamma(idx));
                    this->updateLUTCustomizer();
                }
            }
        } else if (type == u"reset_camera"_s && renderer) {
            this->fitImageView();
        }
        // Cube-only directive types are silently ignored on a 2-D image.
    }
    this->vtkRender();
    this->statusBar()->showMessage(
            tr("Copilot applied %n visualisation change(s), Undo available.", "", applicable),
            6000);
}

void vtkWindowImage::undoCopilotActions()
{
    if (!this->m_copilotUndo.valid)
        return;
    const CopilotSnapshot s = this->m_copilotUndo;
    this->m_copilotUndo.valid = false;

    if (s.colormapCaptured && !s.colormap.isEmpty() && this->layerController) {
        // Restore the captured layer's colormap directly (not the now-current one).
        const QString before = this->currentColorMapName();
        this->layerController->setCurrentColorMap(s.layerIndex, s.colormap.toStdString());
        this->followColorMapChange(before);
        // Reflect in the combo only if that layer is still selected.
        if (ui->comboLut && this->currentLayerIndex() == s.layerIndex)
            visivo::colourmap::show(ui->comboLut, s.colormap);
    }
    if (s.scaleCaptured && this->layers && s.layerIndex >= 0
        && s.layerIndex < this->layers->rowCount()) {
        // Restore the pre-batch LUT range FIRST (a log stretch clamped it to
        // positive), so setScaleMode rebuilds from the original range, then
        // restore the captured stretch (mode + gamma) exactly.
        //
        // Forced linear for that one call: the saved range is the unclamped one
        // and the table may still be logarithmic from the batch, in which case a
        // plain SetTableRange is refused and the restore silently does nothing —
        // setScaleMode would then rebuild from the clamped range this is trying
        // to undo. setScaleMode installs the real mode immediately after.
        if (auto *lut = this->layers->getLookupTable(s.layerIndex))
            LutScale::setRange(lut, LutScale::Mode::Linear, s.lutRange[0], s.lutRange[1]);
        this->layers->setScaleMode(s.layerIndex, s.scaleMode, s.scaleGamma);
        if (this->currentLayerIndex() == s.layerIndex)
            this->updateLUTCustomizer();
    }
    if (s.cameraCaptured && ui && ui->vtk && ui->vtk->renderWindow()) {
        if (auto *ren = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer()) {
            if (auto *cam = ren->GetActiveCamera()) {
                cam->SetPosition(s.camPos[0], s.camPos[1], s.camPos[2]);
                cam->SetFocalPoint(s.camFoc[0], s.camFoc[1], s.camFoc[2]);
                cam->SetViewUp(s.camUp[0], s.camUp[1], s.camUp[2]);
                cam->SetParallelScale(s.camScale);
                ren->ResetCameraClippingRange();
            }
        }
    }
    this->vtkRender();
    this->statusBar()->showMessage(tr("Reverted the copilot's visualisation changes."), 4000);
}

void vtkWindowImage::changeCurrentColorScale()
{
    const int index = this->currentLayerIndex();
    const bool requestedLog = ui && ui->radioLog && ui->radioLog->isChecked();
    qDebug().noquote() << QStringLiteral("[image] color scale request index=%1 log=%2 large_mode=%3")
                                  .arg(index)
                                  .arg(requestedLog)
                                  .arg(this->largeImageModeActive);

    if (!this->layers || !this->layerController || index < 0 || index >= this->layers->rowCount()) {
        qWarning().noquote()
                << QStringLiteral("[image] color scale rejected invalid state index=%1 rows=%2 layers=%3 controller=%4")
                           .arg(index)
                           .arg(this->layers ? this->layers->rowCount() : -1)
                           .arg(reinterpret_cast<quintptr>(this->layers), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->layerController.get()), 0, 16);
        return;
    }

    auto *imageData = this->layers->getImageData(index);
    auto *lut = this->layers->getLookupTable(index);
    if (!imageData || !lut) {
        qWarning().noquote()
                << QStringLiteral("[image] color scale rejected missing objects image=%1 lut=%2")
                           .arg(reinterpret_cast<quintptr>(imageData), 0, 16)
                           .arg(reinterpret_cast<quintptr>(lut), 0, 16);
        return;
    }

    const double *lutRange = lut->GetTableRange();
    const double rangeMin = lutRange ? lutRange[0] : 0.0;
    const double rangeMax = lutRange ? lutRange[1] : 0.0;
    if (static_cast<int>(this->savedLinearDisplayRanges.size()) <= index) {
        this->savedLinearDisplayRanges.resize(static_cast<std::size_t>(index + 1),
                                              { std::numeric_limits<double>::quiet_NaN(),
                                                std::numeric_limits<double>::quiet_NaN() });
    }
    qDebug().noquote()
            << QStringLiteral("[image] color scale state index=%1 range=%2..%3")
                       .arg(index)
                       .arg(rangeMin, 0, 'g', 12)
                       .arg(rangeMax, 0, 'g', 12);

    if (requestedLog) {
        if (!lut->UsingLogScale()) {
            this->savedLinearDisplayRanges[static_cast<std::size_t>(index)] = { rangeMin, rangeMax };
        }
        const double positiveFloor = sampledPositiveFloor(imageData, initialAutoscaleTargetSamples);
        if (positiveFloor <= 0.0 || !std::isfinite(positiveFloor)) {
            qWarning().noquote()
                    << QStringLiteral("[image] log scale rejected index=%1 raw_range=%2..%3 no positive samples")
                               .arg(index)
                               .arg(rangeMin, 0, 'g', 12)
                               .arg(rangeMax, 0, 'g', 12);
            if (ui && ui->radioLinear) {
                const QSignalBlocker blockLog(ui->radioLog);
                const QSignalBlocker blockLinear(ui->radioLinear);
                ui->radioLinear->setChecked(true);
                ui->radioLog->setChecked(false);
            }
            this->statusBar()->showMessage(
                    u"Log scale requires at least some positive values in the visible range."_s, 3000);
            this->layerController->setCurrentLogScale(index, false);
            this->vtkRender();
            return;
        }

        const double adjustedMax =
                std::max({ rangeMax, positiveFloor * 10.0, positiveFloor * (1.0 + 1e-6) });
        lut->SetTableRange(positiveFloor, adjustedMax);
        lut->Build();
        qDebug().noquote()
                << QStringLiteral("[image] log scale applied index=%1 raw_range=%2..%3 positive_floor=%4 adjusted=%5..%6 clamped=%7")
                           .arg(index)
                           .arg(rangeMin, 0, 'g', 12)
                           .arg(rangeMax, 0, 'g', 12)
                           .arg(positiveFloor, 0, 'g', 12)
                           .arg(positiveFloor, 0, 'g', 12)
                           .arg(adjustedMax, 0, 'g', 12)
                           .arg(rangeMin <= 0.0);
    } else if (lut->UsingLogScale()) {
        const auto saved = this->savedLinearDisplayRanges[static_cast<std::size_t>(index)];
        if (std::isfinite(saved[0]) && std::isfinite(saved[1]) && saved[0] < saved[1]) {
            // The table is still logarithmic here — that is the branch condition —
            // and the saved range is the signed one from before log was turned on,
            // so it has to go in as linear or VTK refuses it.
            LutScale::setRange(lut, LutScale::Mode::Linear, saved[0], saved[1]);
            lut->Build();
            qDebug().noquote()
                    << QStringLiteral("[image] linear scale restore index=%1 restored=%2..%3")
                               .arg(index)
                               .arg(saved[0], 0, 'g', 12)
                               .arg(saved[1], 0, 'g', 12);
        }
    }

    qDebug().noquote() << QStringLiteral("[image] color scale accepted index=%1 log=%2")
                                  .arg(index)
                                  .arg(requestedLog);
    this->layerController->setCurrentLogScale(index, requestedLog);
    this->markDisplayStateAdjusted(requestedLog ? "log scale" : "linear scale");
    this->vtkRender();
}

void vtkWindowImage::changeCurrentLayerOpacity()
{
    const double opacity = ui->sliderOpacity->sliderPosition() / 100.;
    qDebug().noquote() << QStringLiteral("[image] opacity change index=%1 opacity=%2")
                                  .arg(this->currentLayerIndex())
                                  .arg(opacity, 0, 'g', 6);
    this->layerController->setCurrentOpacity(this->currentLayerIndex(), opacity);
    this->markDisplayStateAdjusted("opacity");
    this->vtkRender();
}

void vtkWindowImage::showCurrentLayerSettings()
{
    int index = this->currentLayerIndex();

    // If nothing is selected but layers exist, auto-select the first one
    if (index < 0 && this->layers && this->layers->rowCount() > 0) {
        ui->listLayer->setCurrentIndex(this->layers->index(0, 0));
        return; // currentChanged signal will re-invoke this function
    }

    const bool hasLayers = this->layers && this->layers->rowCount() > 0;
    ui->frameLayerControls->setEnabled(hasLayers);
    if (!hasLayers) {
        return;
    }

    const auto state = this->layerController->layerViewState(index);
    if (!state.valid) {
        return;
    }

    const QSignalBlocker blockCombo(ui->comboLut);
    const QSignalBlocker blockLog(ui->radioLog);
    const QSignalBlocker blockLinear(ui->radioLinear);
    const QSignalBlocker blockOpacity(ui->sliderOpacity);
    visivo::colourmap::show(ui->comboLut, QString::fromStdString(state.colorMapName));
    if (state.usingLogScale) {
        ui->radioLog->setChecked(true);
    } else {
        ui->radioLinear->setChecked(true);
    }
    ui->sliderOpacity->setValue(state.opacityPercent);

    this->layerController->activateLayer(index);
    this->refreshColourBarTitle();
    // An open histogram follows the active layer and its colour range.
    this->syncHistogramPanel(/*resample=*/false);
    this->vtkRender();
}

void vtkWindowImage::markDisplayStateAdjusted(const char *reason)
{
    this->userAdjustedDisplayState = true;
    qDebug().noquote() << QStringLiteral("[image] display state adjusted reason=%1")
                                  .arg(QString::fromUtf8(reason ? reason : "unknown"));
}

// ── FITS header dialog (shown on primary tag click) ──────────────────────────


// ── Layout B viewer toolbar ──────────────────────────────────────────────────


// ── Sidebar ───────────────────────────────────────────────────────────────────

// ── Contours ─────────────────────────────────────────────────────────────────
// Drawn by the shared ContourLayer / ContourSets; the tool, its settings and
// the overlay's lifecycle are in vtkWindowImage_Contours.cpp.







// ── Beam ellipse indicator ───────────────────────────────────────────────────

void vtkWindowImage::setUnitAndBeamSource(const QString &unitNote, const QString &beamSource,
                                          const QString &unitSource)
{
    m_intensityUnitNote = unitNote;
    m_intensityUnitSource = unitSource;
    m_beamSource = beamSource;
    this->refreshUnitAndBeamRows();
}

void vtkWindowImage::setIntensityUnit(const QString &unit, const QString &note,
                                      const QString &source)
{
    // A display scale (mJy for Jy...) belongs to the unit it was made for: back to the
    // unit as it is, the colour range and the contours keeping their physical values.
    const double oldScale = (unit != remoteDatasetBunit && m_brightness) ? m_brightness->reset() : 1.0;
    remoteDatasetBunit = unit;
    m_intensityUnitNote = note;
    m_intensityUnitSource = source;
    this->brightnessControl()->setFileUnit(unit);
    this->refreshShownUnit();
    if (oldScale != 1.0)
        this->reloadForBrightnessUnit(1.0 / oldScale);
    else
        this->syncHistogramPanel(/*resample=*/true);   // same values, another unit name
}

QString vtkWindowImage::selectedLayerPath() const
{
    QStringList paths;
    if (this->layers) {
        const int master = this->layers->getMasterIndex();
        for (int row = 0; row < this->layers->rowCount(); ++row)
            paths << (row == master ? this->filepath : this->layers->layerFilepath(row));
    }
    return visivo::layerctx::pathOfLayer(paths, this->currentLayerIndex(), this->filepath);
}

QString vtkWindowImage::selectedLayerBunit()
{
    const QString path = this->selectedLayerPath();
    if (path == this->filepath)
        return this->remoteDatasetBunit;
    auto cached = this->m_layerBunit.constFind(path);
    if (cached != this->m_layerBunit.constEnd())
        return cached.value();
    // Another layer has its own unit (a model in Jy/pixel over a map in Jy/beam):
    // the base image's would label its values wrongly.
    const QString bunit = visivo::layerctx::headerKeyword(this->selectedLayerCards(), u"BUNIT"_s);
    this->m_layerBunit.insert(path, bunit);
    return bunit;
}

QStringList vtkWindowImage::selectedLayerCards()
{
    return this->layerCardsForPath(this->selectedLayerPath());
}

QStringList vtkWindowImage::layerCardsForPath(const QString &path)
{
    if (path.isEmpty())
        return {};
    auto cached = this->m_layerCards.constFind(path);
    if (cached != this->m_layerCards.constEnd())
        return cached.value();
    // Read once. Remembered even when it failed: with the backend unreachable,
    // every selection would otherwise wait for the timeout again.
    BackendClient client(this->remoteBackendUrl, this->remoteBackendToken);
    const auto header = client.fileHeader(path);
    const QStringList cards = header.valid ? header.cards : QStringList();
    this->m_layerCards.insert(path, cards);
    return cards;
}

void vtkWindowImage::readLayerCardsAsync(const QString &path)
{
    if (path.isEmpty() || m_layerCards.contains(path) || m_layerCardsPending.contains(path))
        return;
    m_layerCardsPending.insert(path);
    const QString url = this->remoteBackendUrl;
    const QString token = this->remoteBackendToken;
    auto *watcher = new QFutureWatcher<QStringList>(this);
    QObject::connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher, path]() {
        // Remembered even when the read failed, as layerCardsForPath does.
        m_layerCards.insert(path, watcher->result());
        m_layerCardsPending.remove(path);
        watcher->deleteLater();
        this->refreshPolarisationActions();
    });
    watcher->setFuture(QtConcurrent::run([url, token, path]() -> QStringList {
        BackendClient client(url, token);
        const auto header = client.fileHeader(path);
        return header.valid ? header.cards : QStringList();
    }));
}

void vtkWindowImage::refreshUnitAndBeamRows()
{
    this->refreshHiMassGate();   // the HI mass needs the beam of a per-beam map (#863)
    this->syncBrightnessRow();   // the Show-as row follows the selected layer (#882)
    if (m_unitValueLabel) {
        // The note says how the BASE image's unit was inferred; it is not true of
        // another layer's, which shows its own BUNIT as the header gives it.
        const bool base = this->selectedLayerPath() == this->filepath;
        const QString note = base ? m_intensityUnitNote : QString();
        const QString shown = visivo::beam::unitDisplay(this->selectedLayerBunit(), note,
                                                        base ? m_intensityUnitSource : QString());
        InspectorPanel::applyValueStyle(m_unitValueLabel, shown);
        // The whole value in the tooltip: a narrow Inspector elides it.
        const QString why = !note.isEmpty()
                ? note
                : (base ? QString()
                        : u"BUNIT of the selected layer: %1"_s.arg(
                                visivo::datasetDisplayName(this->selectedLayerPath())));
        m_unitValueLabel->setToolTip(why.isEmpty() ? shown : shown + u"\n"_s + why);
    }
    const QString selected = this->selectedLayerPath();
    const bool baseSelected = selected == this->filepath;
    // The unit can be typed for the base image only: another layer's header is
    // its own file's.
    if (m_unitControl)
        m_unitControl->setUnit(this->remoteDatasetBunit, m_intensityUnitNote,
                               baseSelected ? m_intensityUnitSource : QString());
    if (m_beamControl) {
        if (baseSelected) {
            const double pa = std::isfinite(m_beamPaDeg) ? m_beamPaDeg : 0.0;
            m_beamControl->setBeam(m_beamMajorDeg, m_beamMinorDeg, pa, m_beamSource);
        } else {
            // The selected layer's own beam, from its header (a map at another
            // resolution has another beam); none when the header has none.
            const QStringList cards = this->selectedLayerCards();
            const auto deg = [&cards](const QString &key) {
                bool ok = false;
                const double v = visivo::layerctx::headerKeyword(cards, key).toDouble(&ok);
                return ok ? v : std::numeric_limits<double>::quiet_NaN();
            };
            const double bmaj = deg(u"BMAJ"_s), bmin = deg(u"BMIN"_s), bpa = deg(u"BPA"_s);
            const bool has = std::isfinite(bmaj) && std::isfinite(bmin) && bmaj > 0.0 && bmin > 0.0;
            m_beamControl->setBeam(has ? bmaj : std::numeric_limits<double>::quiet_NaN(),
                                   has ? bmin : std::numeric_limits<double>::quiet_NaN(),
                                   std::isfinite(bpa) ? bpa : 0.0,
                                   has ? u"header"_s : u"none"_s);
        }
        // Setting a beam writes the base image's: not offered while another
        // layer's beam is on show, which it would not change.
        m_beamControl->setEnabled(baseSelected);
        m_beamControl->setToolTip(baseSelected
                                          ? QString()
                                          : u"The selected layer's beam, from its header. Select "
                                            u"the base image to set a beam."_s);
    }
    // styleValueLabel, not setText: the row's value elides to its room from the
    // text it was given, so a plain setText would be elided from the old one.
    if (m_activeLayerValueLabel) {
        visivo::dock::styleValueLabel(m_activeLayerValueLabel,
                                      visivo::datasetDisplayName(selected));
        m_activeLayerValueLabel->setToolTip(
                VisivoTheme::wrappingToolTip(QFileInfo(selected).absoluteFilePath()));
    }
    this->refreshLayerCountRow();
}

void vtkWindowImage::refreshLayerCountRow()
{
    if (m_layerCountValueLabel)
        visivo::dock::styleValueLabel(
                m_layerCountValueLabel,
                QString::number(this->layers ? this->layers->rowCount() : 1));
}

void vtkWindowImage::setBeamInfo(double majorDeg, double minorDeg, double paDeg)
{
    m_beamMajorDeg = majorDeg;
    m_beamMinorDeg = minorDeg;
    m_beamPaDeg    = paDeg;
    this->refreshUnitAndBeamRows();
    if (!std::isfinite(majorDeg) || !std::isfinite(minorDeg)
        || majorDeg <= 0.0 || minorDeg <= 0.0) {
        if (m_beamActor) m_beamActor->VisibilityOff();
        return;
    }
    const double cdelt = std::abs(this->remoteDatasetCdelt[0]);
    if (cdelt <= 0.0) return;
    const double majPx = majorDeg / cdelt;
    const double minPx = minorDeg / cdelt;
    const int nSides = 64;
    const double paRad = paDeg * M_PI / 180.0;

    vtkNew<vtkPoints> points;
    points->SetNumberOfPoints(nSides);
    vtkNew<vtkCellArray> poly;
    poly->InsertNextCell(nSides);
    for (int i = 0; i < nSides; ++i) {
        const double theta = 2.0 * M_PI * i / nSides;
        const double lx = (minPx / 2.0) * std::cos(theta);
        const double ly = (majPx / 2.0) * std::sin(theta);
        const double rx = lx * std::cos(paRad) - ly * std::sin(paRad);
        const double ry = lx * std::sin(paRad) + ly * std::cos(paRad);
        points->SetPoint(i, rx, ry, 0.0);
        poly->InsertCellPoint(i);
    }
    vtkNew<vtkPolyData> ellipseData;
    ellipseData->SetPoints(points);
    ellipseData->SetPolys(poly);
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(ellipseData);

    if (!m_beamActor) m_beamActor = vtkSmartPointer<vtkActor>::New();
    m_beamActor->SetMapper(mapper);
    m_beamActor->GetProperty()->SetColor(1.0, 1.0, 1.0);
    m_beamActor->GetProperty()->SetOpacity(0.6);
    m_beamActor->GetProperty()->EdgeVisibilityOn();
    m_beamActor->GetProperty()->SetEdgeColor(1.0, 1.0, 1.0);
    m_beamActor->SetPosition(majPx / 2.0 + 5.0, majPx / 2.0 + 5.0, 0.0);
    m_beamActor->VisibilityOn();

    auto *ren = ui->vtk->renderWindow()
                        ? ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer()
                        : nullptr;
    if (ren && !ren->HasViewProp(m_beamActor)) {
        ren->AddActor(m_beamActor);
    }
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

// ── Dynamic spectrum / beamformed mode ──────────────────────────────────────


// ── Dynamic-spectrum tool slots ─────────────────────────────────────────────




// ─────────────────────────────────────────────────────────────────────────────


// ── Measurement tools (Ruler / Angle) ────────────────────────────────────────






// ── Histogram panel ──────────────────────────────────────────────────────────


// ── Annotations ──────────────────────────────────────────────────────────────











// ── Blink / Compare ──────────────────────────────────────────────────────────



// ── Stokes / Radio polarimetry analysis ─────────────────────────────────────










// ── Bias-corrected P: P_debiased = √(max(0, Q² + U² − σ²)) ─────────────────
// σ is the per-channel noise. We estimate it as the MAD-σ of the Q and U
// pixel distributions averaged together. This is the simplest "ad-hoc"
// debiasing; for rigorous work the noise map should be supplied.

// ── Spectral index map: α = log(S_B/S_A) / log(ν_B/ν_A) ───────────────────
// Per-pixel formula on two layers at different frequencies. Both layers
// must share the same pixel grid (same WCS, same extent).

// ── Faraday Rotation Measure: per-pixel linear fit of PA vs λ² ─────────────
// Requires ≥ 3 frequency pairs (Q_i, U_i, ν_i). For each pixel:
//   PA_i = ½·atan2(U_i, Q_i)
//   λ_i² = (c/ν_i)²
//   linear fit:  PA = PA₀ + RM · λ²   →  slope = RM (rad m⁻²)
// NOTE: no PA unwrapping — only valid in the "low-RM" regime where the n·π
// ambiguity does not flip between channels. For aggressive RM use the
// future backend-side RM synthesis tool.




// ── VLKB layer support ────────────────────────────────────────────────────────

void vtkWindowImage::addLayerFromBackendPath(const QString &backendPath,
                                              const QString &displayName)
{
    if (this->isBusy() || !m_pendingLayerLoads.isEmpty()) {
        // Queued, not dropped. Selecting six datasets in the VLKB inventory
        // fires six of these at once, and the viewer loads one layer at a time:
        // ignoring the rest meant the user got one cutout and a log line.
        m_pendingLayerLoads.append({ backendPath, displayName, false });
        this->showPersistentStatusMessage(
                u"Queued VLKB layer \"%1\" (%2 waiting)…"_s.arg(displayName)
                        .arg(m_pendingLayerLoads.size()));
        // The queue may be non-empty while nothing is actually loading — the
        // previous load finished between the two checks — so give it a push
        // rather than waiting for an event that has already happened.
        this->pumpLayerQueue();
        return;
    }
    // Reuse the standard addLayerImage pipeline, which picks the local reader or
    // the backend depending on whether this machine can see the file. The VLKB
    // cutout is written on the BACKEND's filesystem, so with a remote backend
    // that is the backend path - and it loads either way.
    m_pendingVlkbDisplayName = displayName;
    this->addLayerImage(backendPath.toStdString());
    // Override the generic "Loading layer..." message with the VLKB-specific label.
    this->showPersistentStatusMessage(u"Loading VLKB layer \"%1\"..."_s.arg(displayName));
}

void vtkWindowImage::setLayerDisplayName(int row, const QString &name)
{
    if (this->layers)
        this->layers->setLayerDisplayName(row, name);
}
