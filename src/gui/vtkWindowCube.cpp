#include "vtkWindowCube.h"
#include "ReadoutLabel.h"
#include "StatusMessageRoom.h"
#include "LteInputGate.h"
#include "CommandGate.h"
#include "HiMassBlock.h"
#include "ImageFitController.h"
#include "FieldSelection.h"
#include "WindowCloseShortcut.h"
#include "ToolRowText.h"
#include "ViewHintLabel.h"
#include "MovieExporter.h"

#include "FilterFitsDialog.h"
#include "FitsHeaderEditorDialog.h"
#include "ui_vtkWindowCube.h"
#include "CubeWcsUtil.h"
#include "vtk/RayVoxelPick.h"
#include "vtk/CubeAxesEdgeOnVtk.h"
#include "vtk/IsoSurfaceLook.h"
#include "BoxAxisTicks.h"
#include "CubeViewportGeometry.h"
#include "ViewResetKey.h"
#include "Pane2DView.h"
#include "LUTCustomizerWidget.h"
#include "LutPanelDock.h"
#include "PaneToolbar.h"
#include "PixelHistogramWidget.h"
#include "CubeStatsUtil.h"
#include "CubeStatRows.h"
#include "ContourSettingsPanel.h"
#include "ContourToolBlock.h"
#include "CubeToolGate.h"
#include "ViewerModeState.h"

#include "qcustomplot.h"
#include "ColorMaps.h"
#include "ColourMapPicker.h"
#include "ChannelOverlay.h"
#include "AssistantPanel.h"
#include "CopilotActionRouter.h"
#include "CubeUiAssembler.h"
#include "RegionSessionController.h"
#include "SessionDataTree.h"
#include "WorkspaceChrome.h"
#include "app/DatasetName.h"
#include "app/DatasetRelease.h"
#include "VrDatasetKeeper.h"
#include "app/PlutoCartesianView.h"
#include "BrightnessUnitControl.h"
#include "ValueLineEdit.h"
#include "DatasetBeamControl.h"
#include "DatasetUnitControl.h"
#include "InspectorPanel.h"
#include "theme/DockWidgets.h"
#include "theme/SegmentedToggle.h"
#include "app/ProductRegistry.h"
#include "app/HostMemory.h"

#include <QEvent>
#include <QIcon>
#include "CubeVRController.h"
#include "VrHeadsetDialog.h"
#include "DiagnosticsWindow.h"
#include "theme/SegmentedToggle.h"
#include "CatalogueOverlayUtils.h"
#include "CatalogueTableModel.h"
#include "LUTCustomizerDialog.h"
#include "MomentDisplayRange.h"
#include "MomentMapController.h"
#include "NoiseController.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "theme/ToolDialogStyle.h"
#include "ToolRunStrip.h"
#include "ProductOrigin.h"
#include "ToolResultDialog.h"
#include "RegionMeasure.h"
#include "ToolResultRecord.h"
#include "ResultPlotRow.h"
#include "ResultPlotRowModel.h"
#include "ProfileWidget.h"
#include "PvController.h"
#include "vtkWindowImage.h"
#include "PvPathGeometry.h"
#include "RegionListExport.h"
#include "PvDiagramWidget.h"
#include "LutHistogram.h"
#include "DrawingToolInteractorStyle.h"
#include "LutWindowLevelStyle.h"
#include "RemoteLevels.h"
#include "ThresholdShare.h"
#include "CinematicGate.h"
#include "VolumeOpacityRamp.h"
#include "ColourBarTicks.h"
#include "ProductPaneDisplay.h"
#include "RaytraceOverlay.h"
#include "RaytraceViewport.h"
#include "OrbitPath.h"
#include "VolumeColorbar.h"
#include "ColourBarColumn.h"
#include "LutColourBar.h"
#include "IsoLegend.h"
#include "RemoteCameraPreset.h"
#include "RemoteRenderWidget.h"
#include "SidebarPanel.h"
#include "Settings.h"
#include "CubeLodStatus.h"
#include "CubeLodVolumes.h"
#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <QVTKInteractor.h>
#include <vtkActor.h>
#include <vtkAxisActor2D.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkColorTransferFunction.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkFlyingEdges2D.h>
#include <vtkFlyingEdges3D.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkInteractorStyleImage.h>
#include <vtkCubeSource.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkCallbackCommand.h>
#include <vtkCommand.h>
#include <vtkCubeAxesActor.h>
#include <vtkOutlineFilter.h>
#include <vtkPropPicker.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkPlaneSource.h>
#include <vtkPiecewiseFunction.h>
#include <vtkTexture.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkSphereSource.h>
#include <vtkStringArray.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkRenderWindow.h>
#include <vtkScalarBarActor.h>
#include <vtkBillboardTextActor3D.h>
#include <vtkTextActor.h>
#include <vtkTransform.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkDataArray.h>
#include <vtkIdTypeArray.h>
#include <vtkPointData.h>
#include <vtkTextProperty.h>
#include <vtkTrivialProducer.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>
#include <vtkTextureObject.h>
#include <vtkRenderStepsPass.h>
#include <vtkSSAOPass.h>
#include <vtkRenderPass.h>

#include <QFileInfo>
#include <QActionGroup>
#include <QScopeGuard>
#include <QRegularExpression>
#include <QSet>
#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QGuiApplication>
#include <QCheckBox>
#include <QComboBox>
#include "ColourSheet.h"
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLineEdit>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>
#include <QListWidget>
#include <QWidgetAction>
#include <QMouseEvent>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleValidator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include "ChannelMapsSettings.h"
#include "ChannelMapsWindow.h"

#include <QFileDialog>
#include <QStandardPaths>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLocale>
#include <QList>
#include <QMetaObject>
#include <QAbstractSpinBox>
#include <QGridLayout>
#include <QMenu>
#include <QShortcut>
#include <QSettings>
#include <QMessageBox>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QAbstractButton>
#include <QCoreApplication>
#include <QScrollArea>
#include <QScrollBar>
#include <QWheelEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QGroupBox>
#include <QSlider>
#include <QSpinBox>
#include <QTableView>
#include <QThread>
#include <QtConcurrentRun>
#include <QVBoxLayout>
#include <QVTKOpenGLNativeWidget.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <cstring>
#include <limits>
#include <sstream>
#include "CubeRegionGeom.h"
#include "RegionCubeSampling.h"

using namespace Qt::StringLiterals;
using namespace CubeWcs;
using namespace CubeGeom;
using namespace CubeStats;

namespace {
constexpr double pi = 3.14159265358979323846;

// §5.4b: a lightweight click filter so a custom QWidgetAction row in the LUT popover acts
// like a menu item (a QWidgetAction's default widget doesn't trigger on click by itself).
// No Q_OBJECT needed — eventFilter is virtual, and we carry a plain std::function callback.
class RowClickFilter : public QObject
{
public:
    using QObject::QObject;
    std::function<void()> onClick;
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if (ev->type() == QEvent::MouseButtonRelease && onClick) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() != Qt::LeftButton)
                return false;   // only a left click activates
            // Ignore a release that drifted outside the row (drag-out cancel).
            if (auto *w = qobject_cast<QWidget *>(obj))
                if (!w->rect().contains(me->position().toPoint()))
                    return false;
            onClick();
            return true;
        }
        return QObject::eventFilter(obj, ev);
    }
};

const QString kMomentBackendTooltip =
        QStringLiteral("Moment computation requires a backend-visible dataset. Use File → Open Remote or copy the dataset to the backend host.");
const QString kPvBackendTooltip =
        QStringLiteral("PV computation requires a backend-visible dataset. Use File → Open Remote or copy the dataset to the backend host.");
const QString kIsosurfaceBackendTooltip =
        QStringLiteral("Isosurface extraction requires a backend-visible dataset.");
const QString kNoiseBackendTooltip =
        QStringLiteral("Noise estimation requires a backend-visible dataset. Use File → Open Remote or copy the dataset to the backend host.");




// RemotePvFetchResult moved to PvTypes.h (included via PvController.h)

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
    const qsizetype total = static_cast<qsizetype>(extent[1] - extent[0] + 1)
            * static_cast<qsizetype>(extent[3] - extent[2] + 1)
            * static_cast<qsizetype>(std::max(1, extent[5] - extent[4] + 1));
    if (total <= 0) {
        return 0.0;
    }

    // Fast path: float / single-component scalars (the backend always returns
    // float32 volumes). Iterating with a raw pointer is ~100× faster than the
    // virtual GetScalarComponentAsDouble loop — the slow path used to take
    // ~3 s on a 512×512×200 cube and was being called 3× per full-res swap,
    // accounting for the entire observed UI freeze.
    if (imageData->GetScalarType() == VTK_FLOAT && imageData->GetNumberOfScalarComponents() == 1) {
        const auto *values = static_cast<const float *>(imageData->GetScalarPointer());
        qsizetype blanked = 0;
        for (qsizetype i = 0; i < total; ++i) {
            if (!std::isfinite(values[i])) {
                ++blanked;
            }
        }
        return static_cast<double>(blanked) / static_cast<double>(total);
    }

    // Generic fallback for non-float / multi-component scalars.
    qsizetype blanked = 0;
    for (int z = extent[4]; z <= extent[5]; ++z) {
        for (int y = extent[2]; y <= extent[3]; ++y) {
            for (int x = extent[0]; x <= extent[1]; ++x) {
                if (!std::isfinite(imageData->GetScalarComponentAsDouble(x, y, z, 0))) {
                    ++blanked;
                }
            }
        }
    }
    return static_cast<double>(blanked) / static_cast<double>(total);
}



















SanityReport buildCubeSanityReport(const std::array<QString, 3> &ctype,
                                   const std::array<QString, 3> &cunit,
                                   const std::array<double, 3> &crval,
                                   const std::array<double, 3> &crpix,
                                   const std::array<double, 3> &cdelt,
                                   double blankFraction)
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

    for (int axis = 0; axis < 3; ++axis) {
        if (axisHasAnyMetadata(ctype[axis], cunit[axis], crval[axis], crpix[axis], cdelt[axis])
            && !axisHasLinearWcs(ctype[axis], crval[axis], crpix[axis], cdelt[axis])) {
            warnings << u"Axis %1 has incomplete WCS metadata."_s.arg(axis + 1);
        }
    }

    const bool axis0Celestial = isCelestialLikeAxis(ctype[0]);
    const bool axis1Celestial = isCelestialLikeAxis(ctype[1]);
    if (axis0Celestial != axis1Celestial) {
        warnings << u"Only one spatial axis looks celestial; the spatial WCS pairing is incomplete."_s;
    } else if (axis0Celestial && !pairRecognized()) {
        warnings << u"Celestial axis pairing is not recognized as FK5, Galactic, or Ecliptic."_s;
    } else if (!axis0Celestial && !axis1Celestial
               && !(axisHasLinearWcs(ctype[0], crval[0], crpix[0], cdelt[0])
                    && axisHasLinearWcs(ctype[1], crval[1], crpix[1], cdelt[1])
                    && isLinearSpatialAxis(ctype[0]) && isLinearSpatialAxis(ctype[1]))) {
        // A complete linear WCS (X/Y of a simulation) is not missing metadata,
        // as the image viewer's check reads it.
        unknowns << u"Celestial WCS metadata unavailable; slice/moment overlays may fall back to voxel coordinates."_s;
    }

    const QString spectralType = upperCtype(ctype[2]);
    if (isLinearSpatialAxis(spectralType)
        && axisHasLinearWcs(ctype[2], crval[2], crpix[2], cdelt[2])) {
        // The Z of a simulation box: a length, not an ambiguous spectral axis.
    } else if (spectralType.isEmpty()) {
        unknowns << u"Spectral-axis metadata incomplete; axis 3 falls back to generic/channel semantics."_s;
    } else if ((spectralType.startsWith(u"FREQ"_s) || spectralType.contains(u"VRAD"_s)
                || spectralType.contains(u"VOPT"_s) || spectralType.contains(u"VELO"_s))
               && cunit[2].trimmed().isEmpty()) {
        warnings << u"Spectral axis has physical semantics but no unit is declared."_s;
    } else if (!spectralType.contains(u"CHAN"_s) && !spectralType.startsWith(u"FREQ"_s)
               && !spectralType.contains(u"VRAD"_s) && !spectralType.contains(u"VOPT"_s)
               && !spectralType.contains(u"VELO"_s)) {
        unknowns << u"Spectral-axis semantics are ambiguous (CTYPE3=%1)."_s.arg(ctype[2]);
    }

    if (blankFraction >= 0.2) {
        warnings << u"Current loaded cube block is heavily blanked/NaN (%1%)."_s.arg(blankFraction * 100.0, 0, 'f', 1);
    }

    if (!warnings.isEmpty() || !unknowns.isEmpty()) {
        unknowns << u"Backend preview/full/ROI preserve dataset coordinates, but incomplete metadata lowers WCS confidence."_s;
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
        details = u"No common FITS/WCS issues detected in the current cube metadata."_s;
    }
    report.details = details;
    return report;
}

QString formatCubeBoundsSummary(vtkImageData *imageData)
{
    if (!imageData) {
        return u"unavailable"_s;
    }

    double bounds[6];
    imageData->GetBounds(bounds);
    return u"x=%1..%2 y=%3..%4 z=%5..%6"_s.arg(std::lround(bounds[0]))
            .arg(std::lround(bounds[1]))
            .arg(std::lround(bounds[2]))
            .arg(std::lround(bounds[3]))
            .arg(std::lround(bounds[4]))
            .arg(std::lround(bounds[5]));
}





struct SanitizedCubeStats
{
    std::array<double, 2> visibleRange{ 0., 0. };
    double invisibleSentinel{ -1.0 };
};

SanitizedCubeStats sanitizeCubeScalarsInPlace(vtkImageData *image)
{
    if (!image) {
        return { { 0., 0. }, -1.0 };
    }

    if (image->GetScalarType() != VTK_FLOAT || image->GetNumberOfScalarComponents() != 1) {
        double scalarRange[2] = { 0., 0. };
        image->GetScalarRange(scalarRange);
        const double range = scalarRange[1] - scalarRange[0];
        const double sentinel = range > 0.0 ? (scalarRange[0] - 0.01 * range) : (scalarRange[0] - 1.0);
        return { { scalarRange[0], scalarRange[1] }, sentinel };
    }

    int extent[6];
    image->GetExtent(extent);
    const auto voxelCount = static_cast<qsizetype>(extent[1] - extent[0] + 1)
            * static_cast<qsizetype>(extent[3] - extent[2] + 1)
            * static_cast<qsizetype>(extent[5] - extent[4] + 1);
    if (voxelCount <= 0) {
        return { { 0., 0. }, -1.0 };
    }

    auto *values = static_cast<float *>(image->GetScalarPointer());
    double rangeMin = std::numeric_limits<double>::infinity();
    double rangeMax = -std::numeric_limits<double>::infinity();
    for (qsizetype i = 0; i < voxelCount; ++i) {
        const float value = values[i];
        if (!std::isfinite(value)) {
            continue;
        }

        rangeMin = std::min(rangeMin, static_cast<double>(value));
        rangeMax = std::max(rangeMax, static_cast<double>(value));
    }

    if (!std::isfinite(rangeMin) || !std::isfinite(rangeMax)) {
        rangeMin = 0.;
        rangeMax = 0.;
    }

    const double range = rangeMax - rangeMin;
    float invisibleSentinel =
            static_cast<float>(range > 0.0 ? (rangeMin - 0.01 * range) : (rangeMin - 1.0));
    // Strictly below the minimum once narrowed to float, guaranteed. On a cube
    // whose values are large — a range of [1e10, 1e10 + 1024], say — one per
    // cent of the span is smaller than the gap between neighbouring floats up
    // there, so the subtraction rounds straight back to rangeMin and the
    // sentinel stops being distinguishable from real data. Anything that later
    // asks "is this a blank?" by comparing against the minimum then answers no
    // — the 3-D picker's MinIP would return a blank.
    {
        const float rangeMinF = static_cast<float>(rangeMin);
        if (!(invisibleSentinel < rangeMinF))
            invisibleSentinel = std::nextafter(rangeMinF, -std::numeric_limits<float>::infinity());
    }

    qsizetype replaced = 0;
    for (qsizetype i = 0; i < voxelCount; ++i) {
        if (!std::isfinite(values[i])) {
            values[i] = invisibleSentinel;
            ++replaced;
        }
    }

    if (replaced > 0) {
        image->Modified();
        qDebug().noquote()
                << QStringLiteral("[nan] replaced %1 NaN voxels with sentinel %2")
                           .arg(replaced)
                           .arg(invisibleSentinel, 0, 'g', 12);
    }
    qDebug().noquote()
            << QStringLiteral("[nan] cube visible range after sanitization min=%1 max=%2")
                       .arg(rangeMin, 0, 'g', 12)
                       .arg(rangeMax, 0, 'g', 12);
    return { { rangeMin, rangeMax }, invisibleSentinel };
}

struct SanitizedCubeFullStats
{
    std::array<double, 2> visibleRange{ 0., 0. };
    double invisibleSentinel{ -1.0 };
    double mean{ 0. };
    double rms{ 0. };
    // Fraction of NaN/inf voxels that were replaced by the sentinel during
    // sanitization. Carried in the result so updateSanityPanel does not need
    // to rescan the (possibly multi-GB) volume on the GUI thread.
    double blankFraction{ 0. };
};

// Worker-thread variant: combines sanitize + range + mean/rms in two passes
// over the voxel buffer, instead of three (sanitize=2 passes, stats=1 pass).
// Designed to run off the GUI thread so the swap to full-resolution data is
// cheap (no scan needed in applyCubeOpenResult when result.preSanitized=true).
SanitizedCubeFullStats sanitizeAndStatsCubeInPlace(vtkImageData *image)
{
    SanitizedCubeFullStats stats;
    if (!image) {
        return stats;
    }

    if (image->GetScalarType() != VTK_FLOAT || image->GetNumberOfScalarComponents() != 1) {
        double scalarRange[2] = { 0., 0. };
        image->GetScalarRange(scalarRange);
        const double range = scalarRange[1] - scalarRange[0];
        stats.visibleRange = { scalarRange[0], scalarRange[1] };
        stats.invisibleSentinel =
                range > 0.0 ? (scalarRange[0] - 0.01 * range) : (scalarRange[0] - 1.0);
        return stats;
    }

    int extent[6];
    image->GetExtent(extent);
    const auto voxelCount = static_cast<qsizetype>(extent[1] - extent[0] + 1)
            * static_cast<qsizetype>(extent[3] - extent[2] + 1)
            * static_cast<qsizetype>(extent[5] - extent[4] + 1);
    if (voxelCount <= 0) {
        return stats;
    }

    auto *values = static_cast<float *>(image->GetScalarPointer());
    double rangeMin = std::numeric_limits<double>::infinity();
    double rangeMax = -std::numeric_limits<double>::infinity();
    double sum = 0.;
    double sumSq = 0.;
    qsizetype finiteCount = 0;
    for (qsizetype i = 0; i < voxelCount; ++i) {
        const float value = values[i];
        if (!std::isfinite(value)) {
            continue;
        }
        const double d = static_cast<double>(value);
        if (d < rangeMin) rangeMin = d;
        if (d > rangeMax) rangeMax = d;
        sum += d;
        sumSq += d * d;
        ++finiteCount;
    }

    if (!std::isfinite(rangeMin) || !std::isfinite(rangeMax)) {
        rangeMin = 0.;
        rangeMax = 0.;
    }

    const double range = rangeMax - rangeMin;
    float invisibleSentinel =
            static_cast<float>(range > 0.0 ? (rangeMin - 0.01 * range) : (rangeMin - 1.0));
    // Strictly below the minimum once narrowed to float, guaranteed. On a cube
    // whose values are large — a range of [1e10, 1e10 + 1024], say — one per
    // cent of the span is smaller than the gap between neighbouring floats up
    // there, so the subtraction rounds straight back to rangeMin and the
    // sentinel stops being distinguishable from real data. Anything that later
    // asks "is this a blank?" by comparing against the minimum then answers no
    // — the 3-D picker's MinIP would return a blank.
    {
        const float rangeMinF = static_cast<float>(rangeMin);
        if (!(invisibleSentinel < rangeMinF))
            invisibleSentinel = std::nextafter(rangeMinF, -std::numeric_limits<float>::infinity());
    }

    qsizetype replaced = 0;
    for (qsizetype i = 0; i < voxelCount; ++i) {
        if (!std::isfinite(values[i])) {
            values[i] = invisibleSentinel;
            ++replaced;
        }
    }

    if (replaced > 0) {
        image->Modified();
    }

    stats.visibleRange = { rangeMin, rangeMax };
    stats.invisibleSentinel = invisibleSentinel;
    if (finiteCount > 0) {
        stats.mean = sum / static_cast<double>(finiteCount);
        stats.rms = std::sqrt(sumSq / static_cast<double>(finiteCount));
    }
    stats.blankFraction = static_cast<double>(replaced) / static_cast<double>(voxelCount);
    return stats;
}






/// Give the voxels of the view's cube outside @p mask the invisible value, in
/// place. The mask's index maps assume one unit a voxel, as for the volume.
void maskImage(vtkImageData *image, const visivo::defmask::GridMask &mask,
               const CubeLodGeometry::Sampling &display, float invisible)
{
    const double *spacing = image->GetSpacing();
    if (mask.voxels.isEmpty() || image->GetScalarType() != VTK_FLOAT
        || image->GetNumberOfScalarComponents() != 1 || std::abs(spacing[0] - 1.) > 1e-9
        || std::abs(spacing[1] - 1.) > 1e-9 || std::abs(spacing[2] - 1.) > 1e-9)
        return;
    int extent[6];
    image->GetExtent(extent);
    const double *origin = image->GetOrigin();
    auto *voxels = static_cast<float *>(image->GetScalarPointer());
    visivo::defmask::applyMask(voxels, voxels,
                               { extent[1] - extent[0] + 1, extent[3] - extent[2] + 1,
                                 extent[5] - extent[4] + 1 },
                               { origin[0] + extent[0], origin[1] + extent[2],
                                 origin[2] + extent[4] },
                               display, mask, invisible);
}

AsyncIsosurfaceResult computeIsosurface(vtkSmartPointer<vtkImageData> image, double isoValue,
                                        int requestId, QVector<double> levels = {})
{
    QElapsedTimer timer;
    timer.start();
    AsyncIsosurfaceResult result;
    result.requestId = requestId;

    if (!image) {
        return result;
    }

    // One surface at the threshold, or one per level (issue #526), each from its
    // own pass: flying edges is linear in the voxels and the levels are few.
    if (levels.isEmpty())
        levels << isoValue;
    const bool several = levels.size() > 1;
    for (const double level : levels) {
        const vtkSmartPointer<vtkPolyData> mesh = visivo::isolook::surface(image, level);
        if (!several) {
            result.mesh = mesh;
        } else if (mesh->GetNumberOfPolys() > 0) {
            result.levelMeshes << mesh;
            result.levelValues << level;
        } else {
            result.skippedLevels << level;
        }
    }
    if (several && !result.levelMeshes.isEmpty())
        result.mesh = result.levelMeshes.first();
    result.meshInDisplayCoordinates = true;
    qDebug().noquote()
            << QStringLiteral("[perf][isosurface] compute: %1 ms").arg(timer.elapsed());
    return result;
}

/// Assemble the volume from its Z-slabs straight into the image's buffer,
/// releasing each slab once copied, so a multi-GB load holds at most the image
/// plus the slabs still to copy, never a stitched intermediate as well.
vtkSmartPointer<vtkImageData> decodeRemoteVolume(QList<QByteArray> &slabs, int width, int height,
                                                 int depth)
{
    const qsizetype expectedBytes = static_cast<qsizetype>(width) * height
            * static_cast<qsizetype>(depth) * static_cast<qsizetype>(sizeof(float));
    qsizetype total = 0;
    for (const auto &s : slabs)
        total += s.size();
    if (width <= 0 || height <= 0 || depth <= 0 || total != expectedBytes) {
        return nullptr;
    }
    vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, width - 1, 0, height - 1, 0, depth - 1);
    image->SetOrigin(0., 0., 0.);
    image->SetSpacing(1., 1., 1.);
    image->AllocateScalars(VTK_FLOAT, 1);
    auto *dst = static_cast<char *>(image->GetScalarPointer());
    for (auto &s : slabs) {
        std::memcpy(dst, s.constData(), static_cast<std::size_t>(s.size()));
        dst += s.size();
        s = QByteArray();   // give the slab back before the next one is copied
    }
    return image;
}

vtkSmartPointer<vtkImageData> decodeRemoteVolume(const QByteArray &data, int width, int height, int depth)
{
    const qsizetype expectedBytes = static_cast<qsizetype>(width) * height
            * static_cast<qsizetype>(depth) * static_cast<qsizetype>(sizeof(float));
    if (width <= 0 || height <= 0 || depth <= 0 || data.size() != expectedBytes) {
        return nullptr;
    }

    vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, width - 1, 0, height - 1, 0, depth - 1);
    image->SetOrigin(0., 0., 0.);
    image->SetSpacing(1., 1., 1.);
    image->AllocateScalars(VTK_FLOAT, 1);
    std::memcpy(image->GetScalarPointer(), data.constData(), static_cast<std::size_t>(expectedBytes));
    return image;
}


// Pick a downsample factor that brings the preview voxel count into the
// caller's MB target. All voxels are float32 (4 bytes) so the math is
// just ``(nx/f) * (ny/f) * (nz/f) * 4 <= target_bytes``.
//
// Why uniform-per-axis instead of axis-asymmetric: the backend's
// /v1/cube/preview takes a single integer parameter that's applied
// equally to all three axes. Asymmetric downsampling would require a
// new backend endpoint. Uniform is "wrong" for very flat cubes but
// preserves the spatial structure, which is what the preview is for.
//
// Floor at 1 (don't UPsample a small cube), ceiling at 64 (beyond
// that we lose too much spatial detail even on huge cubes, better to
// pay slightly more bandwidth).
//
// Returns 1 for cubes that already fit (preview == full).
static int computePreviewDownsample(int nx, int ny, int nz, double targetMb)
{
    if (nx <= 0 || ny <= 0 || nz <= 0) return 4;   // fall back to legacy
    const double targetVoxels = (targetMb * 1024.0 * 1024.0) / 4.0;
    const double totalVoxels  = static_cast<double>(nx)
                                * static_cast<double>(ny)
                                * static_cast<double>(nz);
    if (totalVoxels <= targetVoxels) return 1;
    const double ratio  = totalVoxels / targetVoxels;
    const double factor = std::cbrt(ratio);
    int f = static_cast<int>(std::ceil(factor));
    return std::clamp(f, 1, 64);
}

RemoteCubePreviewResult fetchRemotePreview(const QString &backendUrl, const QString &datasetId,
                                           int downsample, const QString &sessionId,
                                           const QString &backendToken)
{
    qDebug().noquote() << QStringLiteral("[preview-debug] fetcher start ds=%1 down=%2").arg(datasetId).arg(downsample);
    RemoteCubePreviewResult result;
    BackendClient client(backendUrl, backendToken);
    client.setSessionId(sessionId);
    // The cube's brick pyramid first (#320, #321). When one is ready the
    // backend previews from it, and a power-of-two stride is one of its levels
    // exactly: every preview voxel is the mean of a whole block. Rounded up,
    // so the preview stays within the size the stride was chosen for. Its
    // levels are also the ones a refined box can be read at later. Asking
    // never starts a build; an older backend without the route answers 404,
    // which leaves the stride as it is.
    result.pyramid = client.requestPyramidStatus(datasetId, /*build=*/false);
    int stride = std::max(1, downsample);
    if (result.pyramid.ready() && stride > 1) {
        int pow2 = 1;
        while (pow2 < stride)
            pow2 *= 2;
        stride = pow2;
    }
    const auto response = client.requestPreview(datasetId, stride);
    qDebug().noquote() << QStringLiteral("[preview-debug] fetcher response valid=%1 error=%2 w=%3 h=%4 d=%5")
                                  .arg(response.valid).arg(response.error)
                                  .arg(response.width).arg(response.height).arg(response.depth);
    if (!response.valid) {
        result.errorMessage = response.error.isEmpty() ? u"Remote preview request failed."_s
                                                       : response.error;
        return result;
    }

    if (response.scalarType != u"float32"_s) {
        result.errorMessage = u"Unsupported remote preview scalar type."_s;
        return result;
    }

    result.cubeImageData = decodeRemoteVolume(response.data, response.width, response.height,
                                              response.depth);
    if (!result.cubeImageData) {
        result.errorMessage = u"Invalid remote preview payload."_s;
        return result;
    }

    result.valid = true;
    result.cubeRange = { response.rangeMin, response.rangeMax };
    result.dataExtent = { 0, response.width - 1, 0, response.height - 1, 0, response.depth - 1 };
    result.hasDefaultThreshold = response.hasDefaultThreshold;
    result.defaultThreshold = response.defaultThreshold;
    result.hasDefaultRange = response.hasDefaultRange;
    result.defaultRangeLow = response.defaultRangeLow;
    result.defaultRangeHigh = response.defaultRangeHigh;
    result.defaultMask = response.defaultMask;
    result.defaultMaskData = response.defaultMaskData;
    // How the preview samples the cube, from the answer (an older backend
    // sends no source and only makes strided previews of the stride asked).
    const int s = response.stride > 0 ? response.stride : stride;
    result.source = response.source.isEmpty() ? u"strided"_s : response.source;
    result.level = response.level;
    result.sampling = result.source == u"pyramid"_s ? CubeLodGeometry::Sampling::blockMean(s)
                                                    : CubeLodGeometry::Sampling::strided(s);
    if (std::abs(result.sampling.offset - response.voxelOffset) > 1e-6 && response.stride > 0)
        qWarning().noquote() << QStringLiteral("[preview] voxel_offset %1 differs from the %2 "
                                               "preview's %3")
                                        .arg(response.voxelOffset)
                                        .arg(result.source)
                                        .arg(result.sampling.offset);
    return result;
}


RemoteCubeSubvolumeResult fetchRemoteSubvolume(const QString &backendUrl, const QString &datasetId,
                                               const std::array<int, 6> &roi, const QString &sessionId,
                                               const QString &backendToken)
{
    RemoteCubeSubvolumeResult result;

    BackendClient client(backendUrl, backendToken);
    client.setSessionId(sessionId);
    auto response = client.requestSubvolume(datasetId, roi[0], roi[1], roi[2], roi[3], roi[4],
                                            roi[5], /*keepSlabs=*/true);
    if (!response.valid) {
        result.errorMessage =
                response.error.isEmpty() ? u"Remote subvolume request failed."_s : response.error;
        return result;
    }

    if (response.scalarType != u"float32"_s) {
        result.errorMessage = u"Unsupported remote subvolume scalar type."_s;
        return result;
    }

    // Slabs from the binary route are copied into the image one at a time and
    // released; the JSON fallback (an old backend) still arrives stitched.
    result.cubeImageData = response.slabs.isEmpty()
            ? decodeRemoteVolume(response.data, response.width, response.height, response.depth)
            : decodeRemoteVolume(response.slabs, response.width, response.height, response.depth);
    response.data = QByteArray();
    if (!result.cubeImageData) {
        result.errorMessage = u"Invalid remote subvolume payload."_s;
        return result;
    }

    result.cubeImageData->SetOrigin(static_cast<double>(roi[0]), static_cast<double>(roi[2]),
                                    static_cast<double>(roi[4]));
    result.cubeImageData->SetSpacing(1., 1., 1.);
    result.cubeImageData->Modified();

    result.valid = true;
    result.dataExtent = roi;
    // Sanitize + compute range/mean/rms here on the worker thread so the GUI
    // does not stall scanning the full volume when swapping to full-resolution.
    const auto stats = sanitizeAndStatsCubeInPlace(result.cubeImageData);
    result.cubeRange = stats.visibleRange;
    result.invisibleSentinel = stats.invisibleSentinel;
    result.cubeMean = stats.mean;
    result.cubeRms = stats.rms;
    result.blankFraction = stats.blankFraction;
    return result;
}

// fetchRemotePv() moved to PvController.cpp

AsyncIsosurfaceResult fetchRemoteIsosurface(const QString &backendUrl, const QString &datasetId,
                                            double isoValue, int requestId, const QString &sessionId,
                                            const QString &backendToken,
                                            const QVector<double> &levels = {},
                                            const visivo::defmask::GridMask &mask = {})
{
    AsyncIsosurfaceResult result;
    result.requestId = requestId;

    BackendClient client(backendUrl, backendToken);
    client.setSessionId(sessionId);
    const auto response = client.requestIsosurfaceLevels(
            datasetId, levels.isEmpty() ? QVector<double>{ isoValue } : levels,
            mask.voxels.isEmpty() ? QJsonObject() : visivo::defmask::requestJson(mask));
    qDebug().noquote()
            << QStringLiteral("[remote-iso] response valid=%1 error=%2 num_points=%3 num_polys=%4")
                       .arg(response.valid)
                       .arg(response.error)
                       .arg(response.numPoints)
                       .arg(response.numPolys);
    qDebug().noquote()
            << QStringLiteral("[remote-iso] decode points bytes=%1 polys bytes=%2")
                       .arg(response.pointsData.size())
                       .arg(response.polysData.size());
    if (!response.valid) {
        result.errorMessage =
                response.error.isEmpty() ? u"Remote isocontour request failed."_s : response.error;
        return result;
    }

    result.mesh = visivo::isolook::fromPayload(response.pointsData, response.polysData,
                                               response.normalsData, response.numPoints,
                                               response.numPolys);
    if (!result.mesh) {
        result.errorMessage = u"Invalid remote isocontour payload."_s;
        return result;
    }
    // Several levels: one mesh each (an older backend sends none of these, and
    // the first-surface mesh above is then all there is).
    if (!levels.isEmpty() && !response.surfaces.isEmpty()) {
        for (const auto &surface : response.surfaces) {
            auto mesh = visivo::isolook::fromPayload(surface.pointsData, surface.polysData,
                                                     surface.normalsData, surface.numPoints,
                                                     surface.numPolys);
            if (!mesh) {
                result.errorMessage = u"Invalid remote isocontour payload."_s;
                result.mesh = nullptr;
                return result;
            }
            result.levelMeshes << mesh;
            result.levelValues << surface.value;
        }
    }
    result.skippedLevels = response.skippedLevels;
    if (response.stride.size() == 3)
        result.stride = { response.stride[0], response.stride[1], response.stride[2] };
    result.sampledFor = response.sampledFor;
    result.meshInDisplayCoordinates = false;
    qDebug().noquote()
            << QStringLiteral("[remote-iso] mesh points=%1 polys=%2")
                       .arg(result.mesh->GetNumberOfPoints())
                       .arg(result.mesh->GetNumberOfPolys());
    return result;
}

} // anonymous namespace

// ── Other fields of the run on this window's grid (issue #525) ───────────────

RemoteFieldVolumeResult fetchRemoteFieldVolume(const QString &backendUrl, const QString &sessionId,
                                               const QString &backendToken, const QString &name,
                                               const QString &datasetId,
                                               const std::array<int, 3> &shownDims,
                                               const std::optional<std::array<int, 6>> &roi,
                                               int stride)
{
    RemoteFieldVolumeResult out;
    out.name = name;
    out.datasetId = datasetId;
    out.valueScale = BackendClient::displayValueScale(datasetId);

    vtkSmartPointer<vtkImageData> image;
    if (roi) {
        const auto sub = fetchRemoteSubvolume(backendUrl, out.datasetId, *roi, sessionId,
                                              backendToken);
        if (!sub.valid) {
            out.errorMessage = sub.errorMessage;
            return out;
        }
        image = sub.cubeImageData;
        out.visibleRange = sub.cubeRange;
        out.invisibleSentinel = sub.invisibleSentinel;
    } else {
        const auto preview = fetchRemotePreview(backendUrl, out.datasetId, stride, sessionId,
                                                backendToken);
        if (!preview.valid) {
            out.errorMessage = preview.errorMessage;
            return out;
        }
        image = preview.cubeImageData;
        const auto sanitized = sanitizeCubeScalarsInPlace(image);
        out.visibleRange = sanitized.visibleRange;
        out.invisibleSentinel = sanitized.invisibleSentinel;
    }
    int dims[3] = { 0, 0, 0 };
    image->GetDimensions(dims);
    if (dims[0] != shownDims[0] || dims[1] != shownDims[1] || dims[2] != shownDims[2]) {
        out.errorMessage = u"%1 comes as %2 x %3 x %4, not the %5 x %6 x %7 the box is drawn on "
                           u"(a sampled copy built another way, or a cropped region)."_s
                                   .arg(name).arg(dims[0]).arg(dims[1]).arg(dims[2])
                                   .arg(shownDims[0]).arg(shownDims[1]).arg(shownDims[2]);
        return out;
    }
    out.image = image;
    out.valid = true;
    return out;
}

vtkWindowCube::vtkWindowCube(const QString &filepath, const QString &backendUrl,
                             const QString &datasetId, int remoteWidth, int remoteHeight,
                             int remoteDepth, const std::array<double, 3> &remoteSpacing,
                             const std::array<double, 3> &remoteOrigin,
                             const std::array<QString, 3> &remoteCtype,
                             const std::array<QString, 3> &remoteCunit,
                             const std::array<double, 3> &remoteCrval,
                             const std::array<double, 3> &remoteCrpix,
                             const std::array<double, 3> &remoteCdelt,
                             const QString &remoteDegenerateAxesSummary,
                             const QString &remoteSpectralAxisType,
                             const QString &remoteSpectralAxisUnit,
                             const QString &remoteWcsStatus,
                             const QString &remoteWcsWarningMessage,
                             const QString &remoteSessionId,
                             const QString &remoteBackendToken,
                             const QString &recommendedLoadMode,
                             qint64 fileSizeBytes,
                             qint64 fullResThresholdBytes,
                             QWidget *parent)
    : QMainWindow(parent),
      ui(new Ui::vtkWindowCube),
      filepath(filepath),
      remoteBackendUrl(backendUrl),
      remoteDatasetId(datasetId),
      remoteSessionId(remoteSessionId),
      remoteBackendToken(remoteBackendToken),
      remoteDatasetWidth(remoteWidth),
      remoteDatasetHeight(remoteHeight),
      remoteDatasetDepth(remoteDepth),
      remoteDatasetSpacing(remoteSpacing),
      remoteDatasetOrigin(remoteOrigin),
      remoteDatasetCtype(remoteCtype),
      remoteDatasetCunit(remoteCunit),
      remoteDatasetCrval(remoteCrval),
      remoteDatasetCrpix(remoteCrpix),
      remoteDatasetCdelt(remoteCdelt),
      remoteDegenerateAxesSummary(remoteDegenerateAxesSummary),
      remoteSpectralAxisType(remoteSpectralAxisType),
      remoteSpectralAxisUnit(remoteSpectralAxisUnit),
      remoteWcsStatus(remoteWcsStatus),
      remoteWcsWarningMessage(remoteWcsWarningMessage),
      recommendedLoadMode(recommendedLoadMode),
      datasetFileSizeBytes(fileSizeBytes),
      datasetFullResThresholdBytes(fullResThresholdBytes),
      lutCustomizer(nullptr),
      profileWidget(nullptr),
      level(15)
{
    // Cmd+W closes it, as the title bar's button does (WindowCloseShortcut.h).
    visivo::installCloseWindowShortcut(this);
    // #5: mint this window's product scope BEFORE any product can be registered — it salts
    // every product id and tags each product's ownerId (see scopedProductId).
    this->m_windowScope = ProductRegistry::instance().newOwnerScope();
    ui->setupUi(this);
    this->setupViewerToolbar();

    // Pre-create the QActions and QActionGroups the sidebar's "Cube Extras"
    // page binds to. Menu placement, tooltips, presets and signal handlers
    // are configured further down in the constructor — but the pointers must
    // exist before setupSidebar() so the sidebar can wire its widgets.
    this->actionShowCuttingPlane = new QAction(u"Show Cutting Plane"_s, this);
    this->actionShowCuttingPlane->setCheckable(true);
    this->actionShowCuttingPlane->setChecked(true);
    this->actionShow3dWcsAxes = new QAction(u"WCS Box in the 3-D View"_s, this);
    this->actionShow3dWcsAxes->setCheckable(true);
    this->actionShow3dWcsAxes->setChecked(false);
    this->actionPlaySlices = new QAction(u"Play Slices"_s, this);
    this->actionPlaySlices->setCheckable(true);
    this->actionPlaySlices->setChecked(false);
    this->actionPickSpectrum3d = new QAction(u"Pick Spectrum on Plane Click"_s, this);
    this->actionPickSpectrum3d->setCheckable(true);
    this->actionPickSpectrum3d->setChecked(false);
    this->cuttingPlaneOpacityGroup = new QActionGroup(this);
    this->cuttingPlaneOpacityGroup->setExclusive(true);
    this->animationFpsGroup = new QActionGroup(this);
    this->animationFpsGroup->setExclusive(true);
    this->animationModeGroup = new QActionGroup(this);
    this->animationModeGroup->setExclusive(true);

    this->setupSidebar();
    this->setupWorkspaceDocks();
    // The file path is shown in the Layout B path-pill toolbar; the OS title
    // bar carries the brand name to avoid duplicate context. A copy another
    // application sent has no meaningful path: its sender's name is the title.
    this->setWindowTitle(visivo::isReceivedCopy(this->filepath)
                                 ? u"%1 - VisIVO Visual Analytics"_s.arg(
                                           visivo::datasetDisplayName(this->filepath))
                                 : u"VisIVO Visual Analytics"_s);
    this->setAttribute(Qt::WA_DeleteOnClose);
    // The dataset this window shows is its own to free (#683).
    this->holdBackendDataset(this->remoteDatasetId);
    qDebug().noquote()
            << QStringLiteral("[wcs] remote metadata loaded ctype=%1,%2,%3 cdelt=%4,%5,%6")
                       .arg(this->remoteDatasetCtype[0], this->remoteDatasetCtype[1],
                            this->remoteDatasetCtype[2])
                       .arg(this->remoteDatasetCdelt[0], 0, 'g', 12)
                       .arg(this->remoteDatasetCdelt[1], 0, 'g', 12)
                       .arg(this->remoteDatasetCdelt[2], 0, 'g', 12);
    this->cubeOpenStateLabel = new QLabel(this);
    this->cubeOpenStateLabel->setStyleSheet(u"QLabel { font-weight: 600; padding-left: 8px; }"_s);
    this->cubeOpenStateLabel->hide();
    this->statusBar()->addPermanentWidget(this->cubeOpenStateLabel);
    this->hoverReadoutLabel = new ReadoutLabel(this);
    // Compact cursor readout (spec §1.1): JetBrains Mono 10 px. The strip leaves it room for
    // a representative line, so it does not reflow as the cursor moves; what does not fit is
    // left out field by field (ReadoutLabel, #1067).
    this->hoverReadoutLabel->setStyleSheet(
            u"QLabel { padding-left: 8px; font-family: 'JetBrains Mono','SF Mono',monospace;"
            u" font-size: 10px; }"_s);
    this->hoverReadoutLabel->reserveFor(
            u"α 12h30m49.42s  δ +12d23m28.0s  ·  -1.37e-02 mJy/beam"_s);
    this->hoverReadoutLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->statusBar()->addPermanentWidget(this->hoverReadoutLabel, 1);
    m_uiAssembler->initStatusBarLabels(this->statusBar());
    this->momentProvenanceLabel = new QLabel(this);
    this->momentProvenanceLabel->setStyleSheet(u"QLabel { padding-left: 8px; color: palette(window-text); }"_s);
    this->momentProvenanceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->statusBar()->addPermanentWidget(this->momentProvenanceLabel);
    // It says how the ACTIVE pane's product was made, so it follows the focus.
    QObject::connect(this, &vtkWindowCube::activePaneChanged, this,
                     [this](int) { updateActiveProductSummary(); });
    this->catalogueInfoLabel = new QLabel(this);
    this->catalogueInfoLabel->setStyleSheet(u"QLabel { padding-left: 8px; color: palette(window-text); }"_s);
    this->catalogueInfoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->statusBar()->addPermanentWidget(this->catalogueInfoLabel);
    {
        auto *barRoom = visivo::StatusMessageRoom::attach(this->statusBar());
        barRoom->givesWay(m_uiAssembler->dataStateLabel(), visivo::StatusMessageRoom::DataState);
        barRoom->givesWay(m_uiAssembler->sanityLabel(), visivo::StatusMessageRoom::Sanity);
        barRoom->givesWay(this->momentProvenanceLabel, visivo::StatusMessageRoom::Selection);
        barRoom->givesWay(this->catalogueInfoLabel, visivo::StatusMessageRoom::Selection);
    }
    this->updateCatalogueInfoPanel();
    this->updateMomentProvenancePanel();
    // "Show WCS Axes" and "Show 3D WCS Axes" are different overlays in different
    // views, and sitting next to each other in the Display group they read as
    // one entry duplicated. Each says which view it belongs to.
    this->actionShowWcsAxes = new QAction(u"Sky Grid on the 2-D Panes"_s, this);
    this->actionShowWcsAxes->setCheckable(true);
    this->actionShowWcsAxes->setChecked(this->showWcsAxes);
    this->actionShowWcsAxes->setToolTip(
            u"Draw the RA/Dec (or Galactic, or ecliptic) grid and tick labels over "
            u"the slice and moment panes. The frame and the format come from the "
            u"WCS menu."_s);
    ui->menuView->addSeparator();
    ui->menuView->addAction(this->actionShowControlsSidebar);
    ui->menuView->addAction(this->actionShowWcsAxes);
    ui->menuView->addSeparator();
    // (The 3D/2D views are now central panes, not dockable views — their
    // show/hide is driven by the Inspector's 1/2/4 pane control.)
    this->actionResetLayout = new QAction(u"Reset Layout"_s, this);
    ui->menuView->addAction(this->actionResetLayout);
    QObject::connect(this->actionResetLayout, &QAction::triggered,
                     this, &vtkWindowCube::resetWorkspaceLayout);

    // Focus mode (§4.2): collapse both docks to rails and thin the status rail; a
    // toggle, not a mode — leaving it restores the exact pair it collapsed.
    auto *focusAct = new QAction(u"Focus mode"_s, this);
    m_actFocusMode = focusAct;
    focusAct->setCheckable(true);
#ifdef Q_OS_MACOS
    focusAct->setShortcut(QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_F));
#else
    focusAct->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
#endif
    ui->menuView->addAction(focusAct);
    QObject::connect(focusAct, &QAction::toggled, this, [this](bool on) {
        if (!this->m_workspaceChrome)
            return;
        if (on) {
            this->m_focusPrevSessionCollapsed = this->m_workspaceChrome->sessionCollapsed();
            this->m_focusPrevInspectorCollapsed = this->m_workspaceChrome->inspectorCollapsed();
            this->m_workspaceChrome->setSessionCollapsed(true);
            this->m_workspaceChrome->setInspectorCollapsed(true);
        } else {
            this->m_workspaceChrome->setSessionCollapsed(this->m_focusPrevSessionCollapsed);
            this->m_workspaceChrome->setInspectorCollapsed(this->m_focusPrevInspectorCollapsed);
        }
        this->m_workspaceChrome->setStatusRailCompact(on);
    });

    // ── View → Rendering submenu (SSR mode toggle) ────────────────────────────
    this->setupRenderModeUi();

    // Centre toolbar + per-pane headers (Step 1). Runs after setupRenderModeUi()
    // so the render-mode badge exists to re-host into the 3D pane header, and
    // after hoverReadoutLabel exists to re-host as the toolbar cursor readout.
    this->setupPaneChrome();

    // Install the additive status rail AFTER setupRenderModeUi() (which appends
    // the render-mode/FPS badges as permanent widgets) so the rail's four slots
    // land to the right of every window-owned status widget, then start polling.
    if (this->m_workspaceChrome) {
        this->m_workspaceChrome->installStatusRail();
        this->m_workspaceChrome->installSessionDock(
                this->filepath, visivo::datasetDisplayName(this->filepath), u"cube"_s,
                this->m_windowScope);
        // Tree-selection = pane-selection: activate (or mount) the matching pane.
        connect(this->m_workspaceChrome, &WorkspaceChrome::sessionRowActivated, this,
                &vtkWindowCube::activateSessionView);
        // …and selecting a row focuses the pane that already shows it, so the dock's
        // DISPLAY section describes the row you just highlighted.
        connect(this->m_workspaceChrome, &WorkspaceChrome::sessionRowSelected, this,
                &vtkWindowCube::focusSessionViewIfVisible);
        // (#4) A pane-number badge click activates that pane (badge is 1-based).
        connect(this->m_workspaceChrome, &WorkspaceChrome::sessionPaneBadgeActivated, this,
                [this](int paneNumber) { setActivePane(paneNumber - 1); });
        // "Show in ▸": right-click a product → mount it in a chosen pane.
        connect(this->m_workspaceChrome, &WorkspaceChrome::sessionRowContextMenu, this,
                &vtkWindowCube::showSessionRowContextMenu);
        // (#580) Delete key and "Remove from Session" on the product rows.
        this->setupSessionRemoval();
        connect(this->m_workspaceChrome, &WorkspaceChrome::sessionProductReopen, this,
                &vtkWindowCube::reopenProductFromFile);
        // A window attached to a product later gets its box and its watcher.
        connect(&ProductRegistry::instance(), &ProductRegistry::productUpdated, this,
                [this](const AnalysisProduct &p) {
                    if (p.ownerId == this->m_windowScope)
                        this->refreshProductChecks();
                });
        // (#883) The box of every product row that has a window to put away.
        connect(this->m_workspaceChrome->sessionTree(), &SessionDataTree::productVisibilityRequested,
                this, &vtkWindowCube::setProductShown);
        // A product that is not a measurement of a region is another object than the
        // region the Inspector shows properties of: Provenance gets the place alone (#883).
        // A click on "2D Slice" brings the channels back into a pane that shows a map.
        connect(this->m_workspaceChrome->sessionTree(), &SessionDataTree::viewRowClicked, this,
                &vtkWindowCube::showSliceFromRowClick);
        connect(this->m_workspaceChrome->sessionTree(), &SessionDataTree::productPicked, this,
                [this](const QString &productId) {
                    if (!m_regionPropertiesBlock || productId.isEmpty())
                        return;
                    const AnalysisProduct p = ProductRegistry::instance().product(productId);
                    // A spectrum or a statistics row measured on a region stays with it.
                    if (!p.productId.isEmpty() && p.kind != u"region"_s
                        && visivo::originKind(p.origin) != u"region"_s)
                        this->closeRegionProperties();
                });
        // A PV's path is on the maps only while its row is selected (or its pane is active):
        // the row the USER selects is followed (the tree's own pane-to-row sync is not a
        // selection), and a selected PV becomes the current one (#1028).
        connect(this->m_workspaceChrome, &WorkspaceChrome::sessionRowSelected, this,
                [this](const QString &, const QString &productId) {
                    this->onSessionProductSelected(productId);
                });
        // Whatever moves the tree's selection (the user, a product registering itself, the tree
        // following the pane in front, a removal), the PV path rule reads the same row, and a
        // highlighted PV is the current one. Not while a path is drawn or edited: the tool keeps
        // what it works on (a row the user picks ends that, in onSessionProductSelected).
        connect(this->m_workspaceChrome->sessionTree(), &SessionDataTree::productSelected, this,
                [this](const QString &productId) {
                    if (pvWidgetFor(productId) && !pvPathInProgress())
                        makePvCurrent(productId);
                    m_sessionSelectedProduct = productId;
                    refreshPvViewState();
                });
        // Removing the current row, by any route, leaves the tree on a neighbour nobody chose.
        connect(this->m_workspaceChrome->sessionTree(), &SessionDataTree::currentRowRemoved, this,
                [this]() {
                    m_rowFollow.forget();
                    syncSessionTreeToActivePane();
                });
        // Reverse sync: activating a pane by any route highlights its Session-tree row.
        connect(this, &vtkWindowCube::activePaneChanged, this, [this](int pane) {
            syncSessionTreeToActivePane();
            refreshPvViewState();   // the path follows the active pane
            applyMomentToolGate();   // §5.1b: probe/region/PV disabled while a moment is active
            updateActiveMapStats();   // 2D stats block follows the active pane
            updateSpectrumTarget();   // Spectrum panel follows the active pane
        });
        // setupInspector()/start() run at the END of the constructor — the
        // Analysis-tab tools reference QActions created later below.
    }

    // ── Volume Rendering submenu ──────────────────────────────────────────
    ui->menuView->addSeparator();
    this->m_menuVolumeRendering = ui->menuView->addMenu(u"Volume Rendering"_s);
    // Enabled only when Volume mode is active; starts disabled (Volume is off by default).
    this->m_menuVolumeRendering->setEnabled(ui->actionVolume->isChecked());

    auto *blendGroup = new QActionGroup(this);
    blendGroup->setExclusive(true);

    this->m_actionComposite = this->m_menuVolumeRendering->addAction(u"Composite"_s);
    this->m_actionComposite->setCheckable(true);
    this->m_actionComposite->setChecked(true);
    this->m_actionComposite->setToolTip(CubeUiAssembler::blendTooltip(0));
    blendGroup->addAction(this->m_actionComposite);

    this->m_actionMIP = this->m_menuVolumeRendering->addAction(u"MIP (Max Intensity)"_s);
    this->m_actionMIP->setCheckable(true);
    this->m_actionMIP->setToolTip(CubeUiAssembler::blendTooltip(1));
    blendGroup->addAction(this->m_actionMIP);

    this->m_actionMinIP = this->m_menuVolumeRendering->addAction(u"MinIP (Min Intensity)"_s);
    this->m_actionMinIP->setCheckable(true);
    this->m_actionMinIP->setToolTip(CubeUiAssembler::blendTooltip(2));
    blendGroup->addAction(this->m_actionMinIP);

    QObject::connect(blendGroup, &QActionGroup::triggered, this, [this](QAction *action) {
        int idx = 0;
        if (action == this->m_actionMIP)   idx = 1;
        if (action == this->m_actionMinIP) idx = 2;
        this->applyVolumeBlendMode(idx);
        if (this->m_uiAssembler)
            this->m_uiAssembler->syncVolumeModeSidebar(idx);
        if (this->m_linkViews && !this->m_applyingLinkedUpdate)
            this->broadcastLinkedBlendMode();
    });

    QObject::connect(this->actionShowWcsAxes, &QAction::toggled, this, [this](bool checked) {
    this->showWcsAxes = checked;
    this->lastSliceOverlayVisibleBounds = { std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN() };
    this->lastMomentOverlayVisibleBounds = { std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN() };
    this->lastSliceOverlayViewportSize = { -1, -1 };
    this->lastMomentOverlayViewportSize = { -1, -1 };
    this->set2dWcsOverlayVisible(checked);
    // The gutter (and thus the image fit) depends on showWcsAxes: with the axes
    // off the image grows into the freed left/bottom margin. Reset both fit caches
    // so the hidden pane re-fits when next shown, then re-letterbox the visible one.
    this->m_slice2dFitSize = { -1, -1 };
    this->m_moment2dFitSize = { -1, -1 };
    this->layout2dPane(/*force=*/true);
    this->requestWcsOverlayRender();
    });

    // ── Cutting plane visibility + opacity submenu (View menu) ────────────
    // QAction itself was pre-created above setupSidebar(); here we configure
    // its tooltip and place it in the menu.
    ui->menuView->addSeparator();
    this->actionShowCuttingPlane->setToolTip(
            u"Show the 2D slice mapped as a textured plane inside the 3D cube view."_s);
    ui->menuView->addAction(this->actionShowCuttingPlane);
    QObject::connect(this->actionShowCuttingPlane, &QAction::toggled, this, [this](bool checked) {
        this->setRemoteCuttingPlaneVisible(checked);
        this->updateVolumeBar();   // Isosurface: the plane's bar comes and goes with it (#840)
        if (ui->vtkCube->renderWindow()) {
            ui->vtkCube->renderWindow()->Render();
        }
        // Mirror to remote renderer.
        QVariantMap cmd;
        cmd[u"type"_s]    = u"set_cutting_plane"_s;
        cmd[u"visible"_s] = checked;
        this->sendRemoteRenderStateCommand(cmd);
    });
    {
        auto *opacityMenu = ui->menuView->addMenu(u"Cutting Plane Opacity"_s);
        m_menuCuttingPlaneOpacity = opacityMenu;
        // cuttingPlaneOpacityGroup was pre-created above setupSidebar().
        const std::array<int, 5> presets { 25, 50, 75, 100, 0 };
        const int defaultPercent = 50;   // match setupCubeRenderer's plane opacity
        for (int pct : presets) {
            const QString label =
                    pct == 0 ? u"Transparent (0%)"_s : u"%1%"_s.arg(pct);
            auto *action = opacityMenu->addAction(label);
            action->setCheckable(true);
            action->setChecked(pct == defaultPercent);
            action->setData(pct);
            this->cuttingPlaneOpacityGroup->addAction(action);
        }
        QObject::connect(this->cuttingPlaneOpacityGroup, &QActionGroup::triggered, this,
                         [this](QAction *action) {
                             this->setCuttingPlaneOpacity(action->data().toInt() / 100.0);
                         });
    }

    // ── 3D WCS axes (vtkCubeAxesActor) toggle ────────────────────────────
    this->actionShow3dWcsAxes->setToolTip(
            u"Show a labeled bounding box in the 3D cube view with RA / DEC / "
            u"Velocity ticks derived from the WCS metadata."_s);
    ui->menuView->addAction(this->actionShow3dWcsAxes);
    QObject::connect(this->actionShow3dWcsAxes, &QAction::toggled, this,
                     [this](bool checked) { this->apply3dWcsAxesVisibility(checked); });

    // Colour bars on the 2-D slices, all at once (a simulation with several
    // quantities crowds a small screen; a field's own bar has its box in the
    // Inspector). Exports have their own colour-bar option.
    this->m_actColourBars = new QAction(u"Colour Bars"_s, this);
    this->m_actColourBars->setCheckable(true);
    this->m_actColourBars->setChecked(true);
    this->m_actColourBars->setToolTip(
            u"Show or hide the colour bars on the 2-D slice, the maps and PV diagrams in "
            u"the panes and the 3-D view, the added fields' included. Saved images and "
            u"figures keep their own colour-bar option."_s);
    QObject::connect(this->m_actColourBars, &QAction::toggled, this,
                     [this](bool on) { this->setColourBarsShown(on); });

    // ── Pattern B: size-aware loading policy actions ────────────────────
    // Shown for every cube, but only meaningful when the backend
    // signalled ``preview_only`` (large cubes). For small cubes both
    // actions stay available — operator can re-trigger a full-res reload
    // after parameter changes or call up the crop dialog manually.
    {
        ui->menuView->addSeparator();
        auto *loadFullAction =
                ui->menuView->addAction(u"Load Full Resolution"_s);
        m_actLoadFullRes = loadFullAction;
        loadFullAction->setToolTip(
                u"Fetch the entire cube at full resolution from the backend. "
                u"For very large cubes this can be slow and memory-intensive; "
                u"prefer Crop Full Resolution when only a region is needed."_s);
        QObject::connect(loadFullAction, &QAction::triggered, this, [this]() {
            // Size guard — when the user picks "Load Full Resolution"
            // on a cube above the LocalFullThresholdMb setting (default
            // 256 MB, but tunable), pop a warning suggesting Remote.
            // For a 22 GB cube the local fetch downloads tens of GB
            // over the link, then spikes the desktop's RAM/VRAM; in
            // most cases the user has already seen the auto-picked
            // remote stream and just doesn't realise it's full quality.
            const QString warnWorkDir =
                    QDir::home().absoluteFilePath(qApp->applicationName());
            Settings warnSettings(warnWorkDir);
            const double warnCubeMb =
                    (static_cast<double>(this->remoteDatasetWidth)
                     * static_cast<double>(this->remoteDatasetHeight)
                     * static_cast<double>(this->remoteDatasetDepth)
                     * 4.0) / (1024.0 * 1024.0);
            const int warnThreshold = warnSettings.getLocalFullThresholdMb();
            if (warnCubeMb > static_cast<double>(warnThreshold)
                && !this->remoteBackendUrl.isEmpty()) {
                // Two different situations, and this dialog used to describe
                // only the remote one — "without the transfer" and "downloading
                // to this desktop" are both meaningless when the backend is a
                // process on this machine, where the honest cost is memory and
                // the honest default is to load it (user).
                const bool localBackend = this->backendIsLocal();
                QMessageBox box(this);
                box.setIcon(QMessageBox::Warning);
                box.setWindowTitle(
                        (localBackend || !this->m_serverSideRenderingAvailable)
                                ? u"Large cube - this needs the whole volume in memory"_s
                                : u"Large cube, remote rendering recommended"_s);
                box.setText(localBackend
                        ? QStringLiteral(
                                  "This cube is %1 GB at full resolution, above the %2 MB "
                                  "local-load threshold.\n\nThe backend is on this machine, so "
                                  "nothing is downloaded over a network - but the whole volume "
                                  "has to be resident here, in RAM and as a 3-D GPU texture.\n\n"
                                  "%3")
                                  .arg(warnCubeMb / 1024.0, 0, 'f', 2)
                                  .arg(warnThreshold)
                                  .arg(this->m_serverSideRenderingAvailable
                                               ? u"Rendering it in the backend process instead "
                                                 u"uses the same GPU for the same volume and "
                                                 u"adds a per-frame encode; what it avoids is "
                                                 u"holding the cube in THIS process."_s
                                               : u"This backend cannot render server-side (no "
                                                 u"EGL context), so loading it here is the only "
                                                 u"way to the full grid."_s)
                        : QStringLiteral(
                                  "This cube is %1 GB at full resolution, well above the "
                                  "%2 MB local-load threshold.\n\nDownloading the full "
                                  "cube to this desktop will use the full size in RAM "
                                  "and may take a long time.\n\n%3")
                                  .arg(warnCubeMb / 1024.0, 0, 'f', 2)
                                  .arg(warnThreshold)
                                  .arg(this->m_serverSideRenderingAvailable
                                               ? u"Remote rendering (GPU on the backend) is "
                                                 u"already configured and will give you "
                                                 u"full-quality, fully interactive 3D without "
                                                 u"the transfer."_s
                                               : u"This backend cannot render server-side (no "
                                                 u"EGL context), so there is no alternative to "
                                                 u"the download, consider Crop Full Resolution "
                                                 u"for a region instead."_s));
                // Only when the backend can actually do it: with no EGL there,
                // this button led straight into a refused request (verified —
                // the probe returns false on macOS).
                QPushButton *btnRemote =
                        this->m_serverSideRenderingAvailable
                                ? box.addButton(u"Use Remote Rendering"_s,
                                                QMessageBox::AcceptRole)
                                : nullptr;
                auto *btnLocal = box.addButton(
                        localBackend ? u"Load It Here"_s : u"Download Locally Anyway"_s,
                        localBackend ? QMessageBox::AcceptRole
                                     : QMessageBox::DestructiveRole);
                box.addButton(QMessageBox::Cancel);
                box.setDefaultButton((localBackend || !btnRemote) ? btnLocal : btnRemote);
                box.exec();
                if (btnRemote && box.clickedButton() == btnRemote) {
                    this->applyRenderMode(RenderMode::Remote, true);
                    return;
                }
                if (box.clickedButton() != btnLocal) {
                    return;  // Cancel or [X]
                }
                // Falls through to the local fetch path below.
            }
            this->startFullResolutionLoad();
        });

        auto *cropFullAction =
                ui->menuView->addAction(u"Crop Full Resolution…"_s);
        m_actCropFullRes = cropFullAction;
        cropFullAction->setToolTip(
                u"Open the sub-cube extraction dialog to fetch only an X/Y/Z "
                u"region at full resolution. Recommended over Load Full "
                u"Resolution for cubes above the backend's size threshold."_s);
        QObject::connect(cropFullAction, &QAction::triggered, this,
                         [this]() { this->exportSubCubeAsFits(); });
    }

    // ── Slice animation (play/pause + FPS + mode) ────────────────────────
    ui->menuView->addSeparator();
    this->actionPlaySlices->setToolTip(
            u"Auto-advance the slice index, animating the cutting plane through "
            u"the cube along the spectral axis."_s);
    ui->menuView->addAction(this->actionPlaySlices);
    QObject::connect(this->actionPlaySlices, &QAction::toggled, this,
                     [this](bool checked) { this->setSliceAnimationActive(checked); });
    {
        auto *fpsMenu = ui->menuView->addMenu(u"Animation Speed"_s);
        m_menuAnimationSpeed = fpsMenu;
        // animationFpsGroup was pre-created above setupSidebar().
        const std::array<int, 5> fpsPresets { 2, 5, 10, 15, 30 };
        for (int fps : fpsPresets) {
            auto *action = fpsMenu->addAction(u"%1 fps"_s.arg(fps));
            action->setCheckable(true);
            action->setChecked(fps == this->animationFps);
            action->setData(fps);
            this->animationFpsGroup->addAction(action);
        }
        QObject::connect(this->animationFpsGroup, &QActionGroup::triggered, this,
                         [this](QAction *action) {
                             this->animationFps = std::max(1, action->data().toInt());
                             if (this->sliceAnimationTimer.isActive()) {
                                 this->sliceAnimationTimer.start(
                                         std::max(1, 1000 / this->animationFps));
                             }
                         });
    }
    {
        auto *modeMenu = ui->menuView->addMenu(u"Animation Mode"_s);
        m_menuAnimationMode = modeMenu;
        // animationModeGroup was pre-created above setupSidebar().
        struct Entry { AnimationMode mode; QString label; };
        const std::array<Entry, 3> entries {
            Entry{ AnimationMode::Loop,   u"Loop"_s },
            Entry{ AnimationMode::Bounce, u"Bounce"_s },
            Entry{ AnimationMode::Once,   u"Stop at End"_s },
        };
        for (const auto &e : entries) {
            auto *action = modeMenu->addAction(e.label);
            action->setCheckable(true);
            action->setChecked(e.mode == this->animationMode);
            action->setData(static_cast<int>(e.mode));
            this->animationModeGroup->addAction(action);
        }
        QObject::connect(this->animationModeGroup, &QActionGroup::triggered, this,
                         [this](QAction *action) {
                             this->animationMode =
                                     static_cast<AnimationMode>(action->data().toInt());
                             this->animationDirection = +1;
                         });
    }
    this->sliceAnimationTimer.setSingleShot(false);
    QObject::connect(&this->sliceAnimationTimer, &QTimer::timeout, this,
                     &vtkWindowCube::advanceSliceAnimation);

    // ── 3D spectral picker toggle ────────────────────────────────────────
    this->actionPickSpectrum3d->setToolTip(
            u"When enabled, clicking on the cutting plane inside the 3D view "
            u"extracts the spectral profile at that voxel into the probe plot."_s);
    // NOT in View: this is a tool, and it is listed in Tools ▸ Spectral and in
    // Inspector ▸ Analysis, where the gate can say whether the 3-D view it needs
    // is even on screen.
    QObject::connect(this->actionPickSpectrum3d, &QAction::toggled, this, [this](bool checked) {
        if (checked) {
            // Give the 3-D pane the focus first. Otherwise the pane container
            // swallows the activating press and the user has to click twice —
            // which reads as the tool ignoring the first click.
            for (int i = 0; i < 4; ++i)
                if (m_slots[i].view.kind == ViewId::View3D && m_slots[i].frame
                    && m_slots[i].frame->isVisible()) {
                    this->setActivePane(i);
                    break;
                }
            this->install3dPickObserver();
            ui->vtkCube->setCursor(Qt::CrossCursor);
            // The Remote view is a picture of the backend's: only its plane is read.
            const bool streamed = this->m_renderStack
                    && this->m_renderStack->currentWidget() == this->m_remoteRenderContainer;
            this->statusBar()->showMessage(
                    streamed ? u"3D pick armed: click the cutting plane."_s
                             : u"3D pick armed: click the volume, the isosurface or the cutting "
                               u"plane. The blend mode decides which voxel along the ray you "
                               u"get - MIP the brightest, Composite the front surface."_s,
                    6000);
        } else {
            this->remove3dPickObserver();
            ui->vtkCube->unsetCursor();
            this->hidePick3dMarker();
            this->statusBar()->clearMessage();
            // The picker STARTS the live spectrum when nothing else has (see
            // handle3dPickEvent), so it must end it too — otherwise the live
            // product outlives the tool and, now that placement may borrow a
            // pane, keeps that pane lent for good.
            //
            // The owner test is the ACTION, not probeModeActive: a successful
            // pick sets that flag itself (handle3dPickEvent, deliberately, so
            // updateProbePlot does not early-return), so it is true here even
            // when Extract Spectrum was never armed.
            if (!ui->actionExtractSpectrum->isChecked()) {
                this->probeModeActive = false;   // the pick's own flag, undone with it
                this->stopLiveSpectrum();
                // …and the crosshairs it drew: the overlay is drawn on the probe
                // flag, so clearing the flag without a redraw leaves a marker on
                // the slice for a probe that is no longer running.
                this->probeFrozen = false;
                this->refreshProbeOverlay();
                if (auto *win = this->active2dWin())
                    win->Render();
            }
        }
        this->refreshPaneActiveStyles();   // paint / clear the armed border
    });

    this->updateDataStatePanel();
    this->updateSanityPanel();
    this->updateWcsStatusIndicator();

    // ── Diagnostics + Command palette (replicated across windows) ────────
    // These two entries make the app-wide "View → Diagnostics" and "⌘K"
    // affordances reachable from this child window too, so the user does
    // not have to switch back to the main window.
    ui->menuView->addSeparator();
    auto *actionDiagnostics = new QAction(u"Diagnostics"_s, this);
    actionDiagnostics->setToolTip(u"Open the application-wide diagnostics log window."_s);
    ui->menuView->addAction(actionDiagnostics);
    m_actDiagnostics = actionDiagnostics;
    QObject::connect(actionDiagnostics, &QAction::triggered, this,
                     []() { DiagnosticsWindow::showSingleton(); });

    auto *actionCommandPalette = new QAction(u"Command Palette…"_s, this);
    actionCommandPalette->setShortcut(QKeySequence(QStringLiteral("Ctrl+K")));
    actionCommandPalette->setShortcutContext(Qt::ApplicationShortcut);
    actionCommandPalette->setToolTip(
            u"Quick action search, same palette as the main window (⌘K)."_s);
    ui->menuView->addAction(actionCommandPalette);
    m_actCommandPalette = actionCommandPalette;
    QObject::connect(actionCommandPalette, &QAction::triggered, this, [this]() {
        // Find the MainWindow instance and ask it to open the palette. We
        // don't link against MainWindow here to avoid a circular include;
        // instead we walk top-level widgets and use a metacall.
        for (QWidget *w : QApplication::topLevelWidgets()) {
            if (w->inherits("MainWindow")) {
                QMetaObject::invokeMethod(w, "openCommandPalette", Qt::QueuedConnection);
                return;
            }
        }
    });

    // ── Camera ROI action – View menu + Tools sidebar ─────────────────────
    this->actionCameraRoi = new QAction(u"Use Camera ROI"_s, this);
    this->actionCameraRoi->setCheckable(true);
    this->actionCameraRoi->setChecked(this->useCameraRoiRefinement);
    this->actionCameraRoi->setToolTip(
            u"When enabled, the high-resolution cube is loaded only for the current camera viewport.\n"
            u"Unchecked: full dataset is used for refinement."_s);
    ui->menuCamera->addSeparator();
    ui->menuCamera->addAction(this->actionCameraRoi);
    QObject::connect(this->actionCameraRoi, &QAction::toggled, this,
                     [this](bool checked) {
                         this->useCameraRoiRefinement = checked;
                         this->currentRemoteRefinementModeLabel =
                                 checked ? u"Viewport ROI"_s : u"Full"_s;
                         this->updateDataStatePanel();
                         qDebug().noquote()
                                 << QStringLiteral("[remote-roi] mode toggled to %1")
                                            .arg(checked ? u"Camera ROI"_s : u"Full"_s);
                         if (this->remoteHighResCubeWatcher.isRunning()) {
                             this->pendingRemoteRefinementReload = true;
                             qDebug().noquote()
                                     << QStringLiteral("[remote-roi] scheduling refinement reload");
                             return;
                         }
                         const bool hadHighRes = this->usingHighResCube;
                         this->usingHighResCube = false;
                         qDebug().noquote()
                                 << QStringLiteral("[remote-roi] starting refinement reload");
                         if (!this->requestHighResCube()) {
                             // Refused (not enough memory for the new region): the
                             // image on screen is still the one loaded before.
                             this->usingHighResCube = hadHighRes;
                         }
                     });
    this->statusMessageClearTimer.setSingleShot(true);
    QObject::connect(&this->statusMessageClearTimer, &QTimer::timeout, this, [this]() {
        this->persistentStatusActive = false;
        this->statusBar()->clearMessage();
    });
    this->remoteSliceDebounceTimer.setSingleShot(true);
    QObject::connect(&this->remoteSliceDebounceTimer, &QTimer::timeout, this, [this]() {
        this->requestRemoteSlice(this->pendingRemoteSliceIndex);
    });
    // Idle-triggered neighbour prefetch — fires `idlePrefetchDelayMs`
    // after the LAST applyRemoteSliceResult that was allowed to schedule
    // a prefetch (user-initiated). Re-armed on every user request so
    // a scroll burst suppresses it cleanly.
    this->idlePrefetchTimer.setSingleShot(true);
    QObject::connect(&this->idlePrefetchTimer, &QTimer::timeout, this, [this]() {
        this->prefetchNeighborRemoteSlices(this->currentRequestedRemoteSliceIndex);
    });
    this->remoteFullResolutionStateTimer.setSingleShot(true);
    QObject::connect(&this->remoteFullResolutionStateTimer, &QTimer::timeout, this, [this]() {
        if (this->remoteCubeDisplayState != RemoteCubeDisplayState::LoadingFullResolution
            || !this->remoteHighResCubeWatcher.isRunning()) {
            return;
        }

        this->setCubeOpenStateLabel(u"Loading full resolution..."_s);
    });
    this->isosurfaceDebounceTimer.setSingleShot(true);
    QObject::connect(&this->isosurfaceDebounceTimer, &QTimer::timeout, this, [this]() {
        qDebug().noquote()
                << QStringLiteral("[remote-iso] debounce fired checked=%1")
                           .arg(ui->actionIsosurface->isChecked());
        if (!ui->actionIsosurface->isChecked()) {
            return;
        }
        // A swap of the data is still being applied: try again, so the surface hidden
        // until then is always replaced.
        if (this->cubeOpenWatcher.isRunning()) {
            this->isosurfaceDebounceTimer.start(150);
            return;
        }

        qDebug().noquote()
                << QStringLiteral("[remote-iso] launching remote compute threshold=%1")
                           .arg(ui->lineThreshold->text());
        this->startAsyncIsosurface(ui->lineThreshold->value());
    });

    // Backend-authoritative mode: initialize with a placeholder until the first
    // remote preview or full-resolution subvolume arrives from the backend.
    {
        vtkNew<vtkImageData> placeholder;
        placeholder->SetExtent(0, 0, 0, 0, 0, 0);
        placeholder->AllocateScalars(VTK_FLOAT, 1);
        static_cast<float *>(placeholder->GetScalarPointer())[0] = 0.f;
        this->cubeDisplaySource->SetOutput(placeholder);
        this->currentCubeVisibleRange = { 0., 0. };
        this->currentCubeInvisibleSentinel = -1.0;
        this->lowerBound = 0.f;
        this->upperBound = 1.f;
    }

    // Issue #362: one redraw of a 2-D view once its camera settles, so the axis labels computed
    // after the last frame are on screen (onSliceCameraFrame, onMomentCameraFrame).
    for (QTimer *redraw : { &this->m_sliceOverlayRedraw, &this->m_momentOverlayRedraw }) {
        redraw->setSingleShot(true);
        redraw->setInterval(LinkedCameraSync::kOverlayRedrawDelayMs);
    }
    QObject::connect(&this->m_sliceOverlayRedraw, &QTimer::timeout, this, [this]() {
        if (this->sliceWin)
            this->sliceWin->Render();
    });
    QObject::connect(&this->m_momentOverlayRedraw, &QTimer::timeout, this, [this]() {
        if (this->momentWin)
            this->momentWin->Render();
    });

    // Setup Renderers
    this->setupCubeRenderer();
    this->setupSliceRenderer();
    this->setupMomentRenderer();
    // The region list's actors and its select/move/reshape observers on both.
    this->setupRegionList();
    // SAMP: send this cube, or the sky position of a clicked pixel.
    this->setupSamp();
    // §3.0: bind the moment host widget now that momentWin has its renderer +
    // (manual) QVTKInteractor with the probe/region/PV observers — same order as the
    // pre-§3.0 changeImageRenderer swap, which is known to preserve the interactor.
    if (m_vtkMoment)
        m_vtkMoment->setRenderWindow(this->momentWin);
    // The layout restored by the pane chrome names the slice's colours: its table is made now.
    m_sliceRendererReady = true;
    this->applyPendingSliceLook();

    // Attach the cutting-plane texture now that setupSliceRenderer() has
    // wired sliceColors with a real input and LUT — connecting it earlier
    // (e.g. inside setupCubeRenderer) feeds the first 3D Render a broken
    // texture and the entire scene fails to draw.
    this->remoteCuttingPlaneTexture = vtkSmartPointer<vtkTexture>::New();
    this->remoteCuttingPlaneTexture->SetInputConnection(this->m_planeColours.outputPort());
    this->remoteCuttingPlaneTexture->InterpolateOn();
    this->remoteCuttingPlaneTexture->RepeatOff();
    this->remoteCuttingPlaneActor->SetTexture(this->remoteCuttingPlaneTexture);
    // Attached here, not on the first slice. Deferring it looked tidier — the
    // texture is transparent until a slice arrives — but the deferred path is
    // not reached in every flow, and the plane then showed its border and
    // never the data. The border actor covers the empty-texture case instead,
    // without touching when the texture is bound.

    this->updateDataStatePanel();
    this->updateSanityPanel();
    QTimer::singleShot(0, this, [this]() {
        if (!this->isVisible()) {
            return;
        }

        QElapsedTimer timer;
        timer.start();
        ui->vtkCube->renderWindow()->Render();
        qDebug().noquote()
                << QStringLiteral("[perf][cube] warm-up render: %1 ms").arg(timer.elapsed());
    });
    // Backend-authoritative: no local applyCubeOpenResult here.
    // The first content arrives via requestRemotePreview() below.
    QObject::connect(&this->cubeOpenWatcher, &QFutureWatcher<CubeOpenStageResult>::finished, this,
                     [this]() {
                         if (this->m_closeWhenIdle)
                             return;   // closed while it loaded: nothing more to show
                         this->setCubeOpenActionsEnabled(true);

                         const auto result = this->cubeOpenWatcher.result();
                         if (!result.valid || !result.cubeImageData) {
                             this->setCubeOpenStateLabel(u"Preview"_s);
                             if (!result.errorMessage.isEmpty()) {
                                 this->persistentStatusActive = false;
                                 this->statusMessageClearTimer.stop();
                                 this->statusBar()->showMessage(result.errorMessage);
                             } else {
                                 this->clearPersistentStatusMessage();
                             }
                             return;
                         }

                         this->setCubeOpenStateLabel(u"Loading full resolution..."_s);
                         this->showPersistentStatusMessage(u"Loading full resolution..."_s);
                         QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                         QElapsedTimer applyTimer;
                         applyTimer.start();
                         this->applyCubeOpenResult(result);
                         qDebug().noquote()
                                 << QStringLiteral("[perf][cube] apply full result: %1 ms")
                                            .arg(applyTimer.elapsed());
                         ++this->currentFullCubeGeneration;
                         this->setCubeOpenStateLabel({ });
                         this->clearPersistentStatusMessage();
                     });
    QObject::connect(&this->remotePreviewWatcher, &QFutureWatcher<RemoteCubePreviewResult>::finished, this,
                     [this]() {
                         // Closed while it loaded: no preview, no automatic
                         // full-resolution fetch, no dialog for a hidden window.
                         if (this->m_closeWhenIdle)
                             return;
                         qDebug().noquote() << QStringLiteral("[preview-debug] watcher::finished fired");
                         const int requestId =
                                 this->remotePreviewWatcher.property("requestId").toInt();
                         if (requestId != this->currentRemotePreviewRequestId) {
                             qDebug().noquote() << QStringLiteral("[preview-debug] stale requestId=%1 vs current=%2, return")
                                                           .arg(requestId).arg(this->currentRemotePreviewRequestId);
                             return;
                         }

                         this->setCubeOpenActionsEnabled(true);

                         const auto result = this->remotePreviewWatcher.result();
                         // The preview is fetched on open and can take tens of seconds
                         // through a tunnel. If the view switched to rendering on the
                         // backend meanwhile, applying it now would push the proxy's
                         // threshold, render mode and slice into that session and
                         // start work (slice, isosurface, full-resolution fetches)
                         // that keeps doing so afterwards. Keep it for a switch back
                         // to Local, which is the only place it is shown.
                         if (result.valid && result.cubeImageData
                             && (this->m_effectiveRenderMode == RenderMode::Remote
                                 || this->m_remoteSwitchInProgress)) {
                             this->m_deferredPreview = result;
                             // What the remote session needs from it, and nothing
                             // the session would be told: the data range the
                             // threshold controls work in (still the 0..1
                             // placeholder until now) and the 2-D slice at the
                             // channel on screen.
                             const double span = result.cubeRange[1] - result.cubeRange[0];
                             this->lowerBound = static_cast<float>(result.cubeRange[0] + 0.03 * span);
                             this->upperBound = static_cast<float>(result.cubeRange[1]);
                             this->m_boundsFromData = true;
                             this->widenThresholdBoundsToRemoteRange();
                             this->refreshContourBoundsFromData();
                             this->requestRemoteSlice(this->clampRemoteSliceIndex(ui->spinSlice->value() - 1));
                             qDebug().noquote() << QStringLiteral(
                                     "[remote-plane] preview valid, deferred: the view renders on the backend");
                             return;
                         }
                         this->applyRemotePreviewResult(result);
                     });
    QObject::connect(&this->remoteHighResCubeWatcher,
                     &QFutureWatcher<RemoteCubeSubvolumeResult>::finished, this, [this]() {
                         if (this->m_closeWhenIdle)
                             return;   // closed while it loaded
                         const int requestId =
                                 this->remoteHighResCubeWatcher.property("requestId").toInt();
                         if (requestId != this->currentRemoteHighResRequestId) {
                             return;
                         }

                         const auto result = this->remoteHighResCubeWatcher.result();
                         if (!result.valid || !result.cubeImageData) {
                             this->persistentStatusActive = false;
                             this->statusMessageClearTimer.stop();
                             this->setRemoteCubeDisplayState(RemoteCubeDisplayState::Preview);
                             this->statusBar()->showMessage(result.errorMessage.isEmpty()
                                                                    ? u"Could not load full-resolution cube."_s
                                                                    : result.errorMessage);
                             if (this->pendingRemoteRefinementReload) {
                                 this->pendingRemoteRefinementReload = false;
                                 this->usingHighResCube = false;
                                 qDebug().noquote()
                                         << QStringLiteral("[remote-roi] starting refinement reload");
                                 this->requestHighResCube();
                             }
                             return;
                         }

                         this->usingHighResCube = true;
                         this->setDisplaySampling({});   // the cube's own voxels
                         this->m_deferredPreview.reset();   // superseded by the full grid
                         this->applyCubeOpenResult({ true,
                                                     { },
                                                     result.cubeImageData,
                                                     nullptr,
                                                     result.cubeRange,
                                                     { 0., 0. },
                                                     result.dataExtent,
                                                     result.cubeMean,
                                                     result.cubeRms,
                                                     /*preSanitized=*/true,
                                                     result.invisibleSentinel,
                                                     result.blankFraction });
                         if (auto *cubeImage = vtkImageData::SafeDownCast(
                                     this->cubeDisplaySource->GetOutputDataObject(0))) {
                             double bounds[6];
                             cubeImage->GetBounds(bounds);
                             qDebug().noquote()
                                     << QStringLiteral("[remote-roi] applied roi=%1..%2,%3..%4,%5..%6 bounds=%7,%8,%9,%10,%11,%12")
                                                .arg(this->currentRemoteRoi[0])
                                                .arg(this->currentRemoteRoi[1])
                                                .arg(this->currentRemoteRoi[2])
                                                .arg(this->currentRemoteRoi[3])
                                                .arg(this->currentRemoteRoi[4])
                                                .arg(this->currentRemoteRoi[5])
                                                .arg(bounds[0], 0, 'g', 12)
                                                .arg(bounds[1], 0, 'g', 12)
                                                .arg(bounds[2], 0, 'g', 12)
                                                .arg(bounds[3], 0, 'g', 12)
                                                .arg(bounds[4], 0, 'g', 12)
                                                .arg(bounds[5], 0, 'g', 12);
                         }
                         this->setRemoteCubeDisplayState(RemoteCubeDisplayState::FullResolution);
                         this->clearPersistentStatusMessage();
                         if (this->pendingRemoteRefinementReload) {
                             this->pendingRemoteRefinementReload = false;
                             this->usingHighResCube = false;
                             qDebug().noquote()
                                     << QStringLiteral("[remote-roi] starting refinement reload");
                             this->requestHighResCube();
                         }
                     });
    // ── Moment computation – delegated to MomentMapController ────────────────
    this->momentController = new MomentMapController(
            this->filepath,
            this->remoteBackendUrl,
            this->remoteDatasetId,
            this->remoteSessionId,
            this->remoteBackendToken,
            this->remoteDatasetDepth,
            this->lowerBound,
            this,
            [this]() {
                this->updateBackendDerivedActionsAvailability();
                // When the controller transitions from busy→idle we don't yet know
                // whether onCompleted will be called (it fires right after this in
                // the same watcher lambda).  Schedule a deferred check for the next
                // event-loop tick: if we're still in Computing state by then,
                // onCompleted was not called → the computation failed.
                if (!this->momentController->isBusy()
                    && this->m_momentCardState == MomentCardState::Computing) {
                    QMetaObject::invokeMethod(
                            this,
                            [this]() {
                                if (this->m_momentCardState == MomentCardState::Computing) {
                                    this->setMomentCardState(MomentCardState::Error);
                                    const QString errMsg =
                                            this->momentController && !this->momentController->lastError().isEmpty()
                                            ? this->momentController->lastError()
                                            : QStringLiteral("Moment computation failed.");
                                    DiagnosticsManager::instance()->publish(
                                            DiagnosticsLevel::Warning,
                                            DiagnosticsCategory::Scientific,
                                            QStringLiteral("MomentMap"),
                                            errMsg,
                                            this->remoteDatasetId,
                                            this->remoteSessionId,
                                            QStringLiteral("moment"));
                                }
                            },
                            Qt::QueuedConnection);
                }
            },
            [this](const MomentMapComputeResult &result,
                   const MomentMapController::Config &config,
                   const QString &summary,
                   const QString &details) {
                // Build the Provenance recipe BEFORE applyMomentMapResult — it ends
                // by registering the product, and registerAnalysisProduct reads these
                // params (§3.0b (c)). Same fields as the status summary.
                this->m_momentProvenanceParams.clear();
                this->m_momentProvenanceParams.insert(
                        u"Order"_s, MomentMapController::describeMomentOrder(config.order));
                this->m_momentProvenanceParams.insert(
                        u"Channels"_s,
                        u"%1–%2"_s.arg(config.channelStart + 1).arg(config.channelEnd + 1));
                this->m_momentProvenanceParams.insert(
                        u"Mask"_s, MomentMapController::describeMask(config));
                this->m_momentProvenanceParams.insert(u"Scope"_s,
                                                      MomentMapController::describeMomentScope(this->remoteBackendUrl));
                this->m_momentProvenanceParams.insert(
                        u"Unit"_s, result.momentUnit.isEmpty() ? u"-"_s : result.momentUnit);

                // Mark the moment available BEFORE applying — mountView() reads
                // momentProvenanceState.valid to decide render vs empty state (§3.1).
                this->momentProvenanceState.valid = true;
                QElapsedTimer applyTimer;
                applyTimer.start();
                this->applyMomentMapResult(
                        { result.imageData,
                          { result.imageRange[0], result.imageRange[1] },
                          config.order, config.channelStart, config.channelEnd,
                          config.maskEnabled, config.thresholdValue, config.thresholdAuto });
                qDebug().noquote()
                        << QStringLiteral("[perf][moment] UI apply: %1 ms")
                                   .arg(applyTimer.elapsed());

                this->momentProvenanceState.summary = summary;
                // Append WCS-specific fields that require window state.
                this->momentProvenanceState.details =
                        details
                        + u"\nAxis 3 semantics: %1\nWCS frame: %2"_s
                                  .arg(this->spectralAxisTitle())
                                  .arg(this->currentWcsFrameLabel());
                if (!this->m_intensityUnitNote.isEmpty())
                    this->momentProvenanceState.details +=
                            u"\nIntensity unit: %1"_s.arg(this->m_intensityUnitNote);
                this->updateMomentProvenancePanel();

                // Transition card to Ready and update info label with provenance.
                this->setMomentCardState(MomentCardState::Ready);
                // A moment is now visible — make "Export Moment Map as FITS…"
                // selectable from the Tools menu. The action stays enabled
                // for the rest of the window's life (the user can re-export
                // the same moment, or recompute and re-export).
                if (this->m_actExportMomentFits) {
                    this->m_actExportMomentFits->setEnabled(true);
                }

                // Diagnostics — success.
                DiagnosticsManager::instance()->publish(
                        DiagnosticsLevel::Info,
                        DiagnosticsCategory::Scientific,
                        QStringLiteral("MomentMap"),
                        QStringLiteral("Moment computation completed: ") + summary,
                        this->remoteDatasetId,
                        this->remoteSessionId,
                        QStringLiteral("moment"));

                this->clearPersistentStatusMessage();

                // Show a transient WCS warning for sanitized/degraded WCS.
                if (!result.wcsStatus.isEmpty() && result.wcsStatus != u"ok"_s) {
                    const QString warnText = result.wcsWarningMessage.isEmpty()
                            ? u"Moment map WCS: %1"_s.arg(result.wcsStatus)
                            : u"Moment map WCS (%1): %2"_s.arg(result.wcsStatus,
                                                                result.wcsWarningMessage);
                    this->statusBar()->showMessage(warnText, 8000);
                }
            },
            this);
    // Moments and PV are computed on the axis the window shows (issue #496).
    this->momentController->setSpectralChoiceProvider(
            [this]() { return this->spectralChoiceForProducts(); });
    // ── Noise estimation – delegated to NoiseController ───────────────────────
    this->noiseController = new NoiseController(
            this->remoteBackendUrl, this->remoteDatasetId,
            this->remoteSessionId, this->remoteBackendToken,
            this->remoteDatasetWidth, this->remoteDatasetHeight, this->remoteDatasetDepth,
            this,
            [this]() { this->updateBackendDerivedActionsAvailability(); },
            this);
    // The estimate's result is a tab of the results row, keyed by the product it was recorded as
    // (registered just before the window is handed over): the same region again replaces it.
    this->noiseController->setResultHost([this](QWidget *dlg) {
        const QString key = m_lastStatisticsProductId.isEmpty()
                ? QString() : visivo::resultrow::resultKey(m_lastStatisticsProductId);
        // Before the tab opens: opening refreshes the product boxes, which look here.
        if (!m_lastStatisticsProductId.isEmpty())
            m_recordedProducts.insert(m_lastStatisticsProductId);
        // The tool's own title from the record it was registered with, the name the tab has
        // when the product's row reopens it (the image window's rule).
        const AnalysisProduct product = ProductRegistry::instance().product(m_lastStatisticsProductId);
        this->addResultPlot(dlg, visivo::resultTabTitle(product.resultView, u"Noise Estimation"_s),
                            key);
    });
    // A run started from the block on screen has produced its map: the button is lit only
    // while the block is open, and it has nothing left to ask. A failed run, a headless one
    // (copilot, recipe) and one from a block closed since never get here (#969).
    QObject::connect(this->momentController, &MomentMapController::blockRunFinished, this,
                     [this]() { ToolRowText::releasePanelTool(ui->actionComputeMoment); });
    // One place that reacts to a moment computation actually STARTING, for both
    // entry points (the 2-D mode toggle and the moment-order actions).
    QObject::connect(this->momentController, &MomentMapController::computationStarted, this,
                     [this](const MomentMapController::Config &cfg) {
                         QString detail = u"Moment %1 · channels %2–%3"_s
                                                  .arg(cfg.order)
                                                  .arg(cfg.channelStart + 1)
                                                  .arg(cfg.channelEnd + 1);
                         if (cfg.maskEnabled) {
                             detail += cfg.thresholdAuto
                                     ? u" · mask auto (\u2248 3\u03c3)"_s
                                     : u" · mask \u2265 %1"_s.arg(cfg.thresholdValue, 0, 'g', 4);
                         }
                         this->setMomentCardState(MomentCardState::Computing, detail);
                         DiagnosticsManager::instance()->publish(
                                 DiagnosticsLevel::Info,
                                 DiagnosticsCategory::Scientific,
                                 QStringLiteral("MomentMap"),
                                 QStringLiteral("Moment computation started: ") + detail,
                                 this->remoteDatasetId,
                                 this->remoteSessionId,
                                 QStringLiteral("moment"));
                     });

    // The estimate is a product like any other: a statistics row in Session Data
    // whose Provenance holds σ/MAD. No renderer — there is nothing to draw in a
    // pane — and no Provenance reveal, because the tool's own result dialog is
    // already opening on top.
    QObject::connect(this->noiseController, &NoiseController::noiseProvenanceReady, this,
                     [this](const QString &stableKey, const QString &label,
                            const QVariantMap &params) {
                         m_lastStatisticsProductId = this->registerAnalysisProduct(
                                 u"noise"_s, label, params,
                                 /*window=*/nullptr,
                                 this->scopedProductId(stableKey),
                                 /*renderer=*/QString());
                     });
    // σ, measured once, is the currency of the tools that need a noise level:
    // the moment mask, the line-width mask and the Kinematic Lasso use it from
    // now on (each says so where its threshold is set).
    QObject::connect(this->noiseController, &NoiseController::noiseEstimated, this,
                     [this](double sigma, const QString &where) {
                         this->m_noiseSigma = sigma;
                         this->m_noiseWhere = where;
                         if (this->momentController)
                             this->momentController->setNoiseEstimate(sigma, where);
                         this->m_lassoLevels = {};   // σ scales the lasso's cost
                         this->refreshLassoNoiseLabel();
                         // A selection grown (or growing) with the old σ is grown again,
                         // or Isolate would record a σ its mask was not made with; a grow
                         // in flight is marked pending and Isolate waits for it.
                         if (this->m_lassoHasSeed)
                             this->requestLassoSelection();
                     });
    // …and the recipe of the window that reported it, emitted right after, so
    // reopening the row shows that window again rather than a reconstruction.
    QObject::connect(this->noiseController, &NoiseController::noiseResultViewReady, this,
                     [this](const QVariantMap &record) {
                         if (!m_lastStatisticsProductId.isEmpty())
                             ProductRegistry::instance().setResultView(
                                     m_lastStatisticsProductId, record);
                     });

    // ── PV diagram backend fetch – delegated to PvController ─────────────────
    this->pvController = new PvController(
            this->remoteBackendUrl, this->remoteDatasetId,
            this->remoteSessionId, this->remoteBackendToken,
            this,
            [this]() { this->updateBackendDerivedActionsAvailability(); },
            [this](const RemotePvFetchResult &result) {
                // The user moved to another PV (or started a new path) while this was computed:
                // the answer belongs to a cut that is not the current one, and must not be shown
                // on it (#1028).
                if (this->m_pvRequestEpoch != this->m_pvEpoch) {
                    this->clearPersistentStatusMessage();
                    this->refreshPvOverlay();
                    return;
                }
                // The Y axis: the backend's own channel coordinates (the same axis
                // its CTYPE label names, channel 0 first, possibly decreasing). The
                // local FITS-axis-3 reconstruction is only the fallback for an older
                // backend — it can disagree with the label on a cube whose spectral
                // axis is not NAXIS3.
                QVector<double> spectral = result.spectralCoordinates;
                if (spectral.size() != result.depth) {
                    spectral.resize(result.depth);
                    for (int z = 0; z < result.depth; ++z) {
                        bool ok = false;
                        spectral[z] = this->spectralAxisValue(static_cast<double>(z), &ok);
                        if (!ok) {
                            spectral[z] = static_cast<double>(z);
                        }
                    }
                }

                // Y-axis label: prefer backend-reported type, fall back to local descriptor.
                QString yLabel = !result.spectralAxisType.isEmpty()
                        ? (!result.spectralAxisUnit.isEmpty()
                                   ? u"%1 (%2)"_s.arg(result.spectralAxisType,
                                                       result.spectralAxisUnit)
                                   : result.spectralAxisType)
                        : this->spectralAxisTitle();
                // The frame the coordinates are in, as on every other spectral axis.
                if (!result.spectralFrame.isEmpty())
                    yLabel += u" [%1]"_s.arg(result.spectralFrame);

                // Build the path-info struct shown in the PV diagram header.
                const auto &verts = result.capturedVertices;
                const int usedWidth = result.widthPixels > 0 ? result.widthPixels
                                                              : result.capturedWidthPixels;
                PvDiagramWidget::PvPathInfo pvInfo;
                pvInfo.startPoint    = verts.size() >= 1
                        ? this->formatSpatialPointSummary(verts.front()) : QString{};
                pvInfo.endPoint      = verts.size() >= 2
                        ? this->formatSpatialPointSummary(verts.back())  : QString{};
                // The vertices the user placed; a smooth curve is cut along many
                // more samples, which are not vertices.
                const auto &controlVerts = result.capturedControlVertices.empty()
                        ? verts : result.capturedControlVertices;
                pvInfo.vertexCount   = result.capturedControlVertices.empty() && result.vertexCount > 0
                        ? result.vertexCount : static_cast<int>(controlVerts.size());
                pvInfo.widthPixels   = usedWidth;
                pvInfo.lengthPixels  = result.totalLength;
                pvInfo.spectralAxisLabel = yLabel;
                pvInfo.spatialUnit   = result.spatialUnit.isEmpty()
                        ? u"pixels"_s : result.spatialUnit;
                pvInfo.pixelScaleArcsecPerPixel = result.pixelScaleArcsecPerPixel;
                pvInfo.bunit = result.bunit;
                // The width on the sky next to pixels; the backend's own number, so
                // the panel, the provenance and the FITS header say the same.
                pvInfo.stepArcsec = result.pixelScaleArcsecPerPixel;
                this->m_pvStepArcsec = result.pixelScaleArcsecPerPixel;
                pvInfo.spectralUnit = result.spectralAxisUnit;
                const bool offsetsArcsec = !result.positionsArcsec.isEmpty()
                        && result.positionsArcsec.size() == result.positions.size();
                // The vertices' marks on the offset axis: the user's own vertices,
                // numbered as on the image. The backend reports an offset for every
                // sample it cut along, so with a smooth curve each control vertex
                // takes the offset of the sample it sits on.
                const std::vector<std::size_t> markAt = pvpath::controlIndices(
                        controlVerts.size(),
                        result.capturedControlVertices.empty() ? 1 : pvpath::kSmoothSamplesPerSegment,
                        verts.size());
                // The backend drops consecutive duplicate points (rounded to 0.001
                // pixel), so its offsets can be fewer than the samples sent. Then each
                // mark takes the length of the path sent up to its sample instead:
                // duplicates add nothing to it, so the offsets are the same.
                const bool backendOffsets = result.vertexOffsetsArcsec.size() == int(verts.size());
                // Each step on the sky through the backend's pixel → arcsec matrix
                // (non-square or skewed pixels), else the scalar scale.
                const bool skyMatrix = result.skyMatrixArcsec.size() == 4;
                std::vector<double> alongArcsec(verts.size(), 0.0);
                for (std::size_t k = 1; k < verts.size(); ++k) {
                    const double dx = verts[k][0] - verts[k - 1][0];
                    const double dy = verts[k][1] - verts[k - 1][1];
                    const double step = skyMatrix
                            ? std::hypot(result.skyMatrixArcsec[0] * dx + result.skyMatrixArcsec[1] * dy,
                                         result.skyMatrixArcsec[2] * dx + result.skyMatrixArcsec[3] * dy)
                            : std::hypot(dx, dy) * result.pixelScaleArcsecPerPixel;
                    alongArcsec[k] = alongArcsec[k - 1] + step;
                }
                const bool clientOffsets = !backendOffsets
                        && (skyMatrix || result.pixelScaleArcsecPerPixel > 0.0);
                if (!markAt.empty() && (backendOffsets || clientOffsets)) {
                    QStringList marks;
                    for (std::size_t i = 0; i < markAt.size(); ++i) {
                        const double arcsec = backendOffsets
                                ? result.vertexOffsetsArcsec[int(markAt[i])]
                                : alongArcsec[markAt[i]];
                        pvInfo.vertexOffsets.push_back(
                                offsetsArcsec || !(result.pixelScaleArcsecPerPixel > 0.0)
                                        ? arcsec : arcsec / result.pixelScaleArcsecPerPixel);
                        marks << u"%1 at %2\""_s.arg(pvpath::vertexName(std::size_t(i)))
                                         .arg(arcsec, 0, 'f', 1);
                    }
                    pvInfo.vertexOffsetsText = marks.join(u", "_s);
                }
                const bool partialBand = result.channelEnd >= 0
                        && (result.channelStart > 0 || result.channelEnd < this->remoteDatasetDepth - 1);
                if (partialBand) {
                    pvInfo.channelsText = u"%1 - %2 of %3"_s.arg(result.channelStart + 1)
                                                  .arg(result.channelEnd + 1)
                                                  .arg(this->remoteDatasetDepth);
                }
                if (result.skyMatrixArcsec.size() == 4)
                    this->m_pvSkyMatrix = { result.skyMatrixArcsec[0], result.skyMatrixArcsec[1],
                                            result.skyMatrixArcsec[2], result.skyMatrixArcsec[3] };
                // What Save as FITS exports: the cut this diagram shows.
                this->m_pvShownVertices = result.capturedVertices;
                this->m_pvShownWidth = result.capturedWidthPixels;

                // A path with no diagram yet becomes a PV of its own on its first result: a new
                // widget and a new product, numbered after the ones that are still there. The
                // others keep their diagrams and their paths (#1028).
                if (!this->pvDiagramWidget) {
                    QList<int> taken;
                    for (auto it = m_pvEntries.cbegin(); it != m_pvEntries.cend(); ++it)
                        taken << it->number;
                    const int number = pvpath::nextDiagramNumber(taken);
                    const QString id = this->scopedProductId(pvpath::diagramIdStem(number));
                    qDebug().noquote() << QStringLiteral("[pv] creating PvDiagramWidget %1").arg(id);
                    this->createPvDiagram(id, number);
                    this->syncPvEditButtons();
                }

                // The path is finished and its diagram is up: the tool goes off, as every tool
                // does after its result. The path stays on the image (pvDiagramWidget is
                // non-null now) and its diagram follows it; Edit path in the diagram, or
                // Extract PV Diagram again, resumes editing it, and then stays on until it is
                // switched off. A path the user is changing or replacing while this one was
                // computed (a drag, or a queued edit) keeps the tool on; once that edit has
                // returned and nothing is in progress, it goes off too (the first diagram may
                // have been overtaken by a drag, or may have failed).
                // (A queued live edit makes the controller busy: the user is already editing.)
                const bool idle = this->pvValid && !this->pvDragging
                        && this->m_pvEdit == PvEdit::None
                        && !(this->pvController && this->pvController->isBusy());
                const bool pathFinished = idle && (!result.interactive || !m_pvResumedEditing);
                if (pathFinished && ToolRowText::releasePanelTool(this->actionExtractPvDiagram)) {
                    this->statusBar()->showMessage(
                            u"PV diagram ready. Edit path (in the diagram) changes this path; New path "
                            u"or Tools ▸ Extract PV Diagram starts another cut."_s,
                            8000);
                }
                this->refreshPvOverlay();
                if (this->active2dWin())
                    this->active2dWin()->Render();

                // Choose spatial axis (prefer physical arcsec when available).
                const bool hasArcsec = !result.positionsArcsec.isEmpty()
                        && result.positionsArcsec.size() == result.positions.size();
                const QVector<double> &pvPositions =
                        hasArcsec ? result.positionsArcsec : result.positions;
                const QString xLabel = hasArcsec
                        ? u"Offset Along Path (%1)"_s.arg(
                                  result.spatialUnit.isEmpty() ? u"arcsec"_s
                                                               : result.spatialUnit)
                        : u"Offset Along Path (pixels)"_s;

                // #5: register the PV as a first-class pane product (renderer "pvdiagram") and
                // host the widget in a pane. Determine the target pane BEFORE setPvData so its
                // internal show() lands inside a visible pane (not as a stray top-level window):
                //   • recompute (a visible pane already shows it) → refresh that pane in place,
                //   • else first FREE visible pane (no-steal),
                //   • else park it hidden and let the tree row activate it later.
                // The cut it was taken along. This product registered NO
                // parameters at all, so its row said "PV diagram" and nothing
                // else: with two cuts taken, neither row could be told from the
                // other, and neither said where on the sky it ran.
                // From the CAPTURED request, never the live drawing state: the
                // user can start a new path while the extraction runs, and the
                // row would then describe a cut this diagram was not taken along.
                const auto &pvVerts = result.capturedVertices.empty() ? this->pvPolylineVertices
                                                                      : result.capturedVertices;
                const int pvWidth = result.capturedVertices.empty() ? this->pvWidthPixels
                                                                    : result.capturedWidthPixels;
                const QVariantMap pvOrigin = visivo::encodePvPathOrigin(pvVerts, pvWidth);
                QVariantMap pvParams;
                pvParams.insert(u"Path"_s, u"%1 points"_s.arg(result.capturedControlVertices.empty()
                                                                  ? pvVerts.size()
                                                                  : result.capturedControlVertices.size()));
                pvParams.insert(u"Width"_s,
                                pvpath::widthText(pvWidth, result.pixelScaleArcsecPerPixel));
                if (result.capturedControlVertices.empty() && pvVerts.size() > 2)
                    pvParams.insert(u"Vertices"_s, pvpath::vertexListText(pvVerts));
                if (result.channelEnd >= 0
                    && (result.channelStart > 0 || result.channelEnd < this->remoteDatasetDepth - 1))
                    pvParams.insert(u"Channels"_s, u"%1 - %2 of %3"_s.arg(result.channelStart + 1)
                                                           .arg(result.channelEnd + 1)
                                                           .arg(this->remoteDatasetDepth));
                if (!pvVerts.empty()) {
                    const auto &a = pvVerts.front();
                    const auto &b = pvVerts.back();
                    pvParams.insert(u"From"_s, u"(%1, %2)"_s.arg(a[0], 0, 'f', 1).arg(a[1], 0, 'f', 1));
                    pvParams.insert(u"To"_s, u"(%1, %2)"_s.arg(b[0], 0, 'f', 1).arg(b[1], 0, 'f', 1));
                }
                pvParams.insert(u"Measured on"_s, visivo::describeOrigin(pvOrigin));
                auto pvVisible = [this](int i) {
                    return m_slots[i].frame && m_slots[i].frame->isVisible();
                };
                int pvTarget = -1;
                for (int i = 0; i < 4; ++i)
                    if (pvVisible(i)
                        && m_slots[i].view == PaneView{ ViewId::Product, this->m_pvProductId }) {
                        pvTarget = i;   // already mounted somewhere → refresh in place
                        break;
                    }
                // A diagram already on screen is being REFRESHED (a live edit every
                // fraction of a second): update it in place. Selecting the product,
                // opening its provenance and moving the focus to its pane belong to the
                // first result only — mid-drag they would pull the pane, the dock and
                // the Inspector away from the path being edited.
                const bool refreshInPlace = pvTarget >= 0;
                // The headset's PV opened here: this row carries its record
                // (one row, not two).
                QList<ReplayStep> pvReplay;
                QString pvCaveat;
                this->adoptHeadsetPv(pvVerts, pvWidth, pvParams, pvReplay, pvCaveat);
                this->registerAnalysisProduct(u"pv"_s,
                                              pvpath::diagramLabel(m_pvEntries.value(m_pvProductId).number),
                                              pvParams,
                                              this->pvDiagramWidget, this->m_pvProductId,
                                              u"pvdiagram"_s, pvOrigin, /*selectInSession=*/!refreshInPlace,
                                              pvReplay, pvCaveat);
                // A first result goes where it can be SEEN, like a region spectrum: a
                // free pane, else the layout grows (1→2→4); never borrowed. With every
                // pane taken it used to be parked out of sight.
                if (pvTarget < 0)
                    pvTarget = acquirePaneForProduct(this->m_pvProductId, /*mayBorrow=*/false);
                if (pvTarget >= 0) {
                    // A hidden slot may still claim PV from a prior layout; drop those (else a
                    // later layout expansion could re-surface the stale claim and move PV away
                    // from where recompute placed it).
                    clearViewFromOtherSlots(pvTarget);
                    // The focus stays on the pane the path is drawn in: the next thing
                    // the user does is edit it there.
                    if (!refreshInPlace)
                        mountView(pvTarget);        // embeds the widget into the pane host
                } else {
                    // No free pane: park the widget hidden (its parent becomes the hidden
                    // holder) so setPvData's show() can't pop a floating window; the tree row
                    // waits for manual activation.
                    this->pvDiagramWidget->setParent(m_viewParkingLot);
                    if (auto *l = m_viewParkingLot->layout())
                        l->addWidget(this->pvDiagramWidget);
                    this->pvDiagramWidget->hide();
                }

                qDebug().noquote()
                        << QStringLiteral("[pv] updating widget (hosted in pane)");
                this->pvDiagramWidget->setPathControls(this->pvWidthPixels, this->m_pvSmooth);
                this->pvDiagramWidget->setRangeControls(
                        { this->m_pvRangeByValue, this->m_pvRangeFrom, this->m_pvRangeTo },
                        result.spectralAxisUnit);
                this->pvDiagramWidget->setPvData(pvPositions, spectral, result.values,
                                                 result.numSamples, result.depth,
                                                 xLabel, yLabel,
                                                 this->m_pvSmooth ? u"PV Diagram (curve)"_s
                                                                  : u"PV Diagram (polyline)"_s,
                                                 pvInfo);
                this->syncPvDisplayControls();
                this->clearPersistentStatusMessage();
                // A new PV is the selected row (registered with selectInSession): its path
                // stays on the map it was drawn on, even though the focus stays in that pane.
                this->stashCurrentPv();   // the diagram's entry keeps the cut it now shows
                refreshPaneChrome();
                // The row is selected AFTER the refresh, which follows the pane in front: the
                // focus stays on the map, but the highlight is the new PV's.
                if (!refreshInPlace)
                    this->selectPvRow(this->m_pvProductId);
            },
            this);
    this->pvController->setSpectralChoiceProvider(
            [this]() { return this->spectralChoiceForProducts(); });
    this->pvController->setSpectralRangeProvider([this]() { return this->pvSpectralRange(); });

    QObject::connect(&this->isosurfaceWatcher, &QFutureWatcher<AsyncIsosurfaceResult>::finished,
                     this, [this]() {
                         const auto result = this->isosurfaceWatcher.result();
                         if (this->m_isoRerunPending) {
                             // Asked for again while it ran (new levels): this
                             // answer is stale; compute the one asked for.
                             this->m_isoRerunPending = false;
                             this->startAsyncIsosurface(ui->lineThreshold->value());
                             return;
                         }
                         if (result.requestId != this->currentIsosurfaceRequestId) {
                             return;
                         }

                         if (!result.mesh || result.mesh->GetNumberOfPoints() == 0) {
                             if (!result.errorMessage.isEmpty()) {
                                 this->persistentStatusActive = false;
                                 this->statusMessageClearTimer.stop();
                                 this->statusBar()->showMessage(result.errorMessage);
                             }
                             this->discardIsosurface();
                             this->setCubeRenderModeLocally(false);
                             ui->actionVolume->setChecked(true);
                             ui->vtkCube->renderWindow()->Render();
                             return;
                         }
                         this->applyIsosurfaceResult(result);
                         this->clearPersistentStatusMessage();
                     });

    // ── Camera ───────────────────────────────────────────────────────────────
    // Six standard viewpoints, each with its icon and a number shortcut, and
    // below them what the camera FRAMES (the ROI refinement toggle, which used
    // to sit at the bottom of an already overloaded View menu). Nothing else
    // belongs here: this menu answers "where am I looking from".
    ui->actionCameraFront->setIcon(QIcon(u":/icons/PIC_FRONT.png"_s));
    ui->actionCameraBack->setIcon(QIcon(u":/icons/PIC_BACK.png"_s));
    ui->actionCameraTop->setIcon(QIcon(u":/icons/PIC_TOP.png"_s));
    ui->actionCameraRight->setIcon(QIcon(u":/icons/PIC_RIGHT.png"_s));
    ui->actionCameraBottom->setIcon(QIcon(u":/icons/PIC_BOTTOM.png"_s));
    ui->actionCameraLeft->setIcon(QIcon(u":/icons/PIC_LEFT.png"_s));
    // Ctrl+1..6, not bare 1..6: the window is full of spin boxes and a channel
    // slider that legitimately take digits when focused.
    ui->actionCameraFront->setShortcut(QKeySequence(u"Ctrl+1"_s));
    ui->actionCameraBack->setShortcut(QKeySequence(u"Ctrl+2"_s));
    ui->actionCameraLeft->setShortcut(QKeySequence(u"Ctrl+3"_s));
    ui->actionCameraRight->setShortcut(QKeySequence(u"Ctrl+4"_s));
    ui->actionCameraTop->setShortcut(QKeySequence(u"Ctrl+5"_s));
    ui->actionCameraBottom->setShortcut(QKeySequence(u"Ctrl+6"_s));
    for (QAction *a : { ui->actionCameraFront, ui->actionCameraBack, ui->actionCameraLeft,
                        ui->actionCameraRight, ui->actionCameraTop, ui->actionCameraBottom })
        a->setToolTip(u"Look at the cube from %1 (%2)."_s
                              .arg(a->text().remove(u'&').toLower(),
                                   a->shortcut().toString(QKeySequence::NativeText)));
    QObject::connect(ui->actionCameraFront, &QAction::triggered, this,
                     &vtkWindowCube::resetCameraFront);
    QObject::connect(ui->actionCameraBack, &QAction::triggered, this,
                     &vtkWindowCube::resetCameraBack);
    QObject::connect(ui->actionCameraTop, &QAction::triggered, this,
                     &vtkWindowCube::resetCameraTop);
    QObject::connect(ui->actionCameraRight, &QAction::triggered, this,
                     &vtkWindowCube::resetCameraRight);
    QObject::connect(ui->actionCameraBottom, &QAction::triggered, this,
                     &vtkWindowCube::resetCameraBottom);
    QObject::connect(ui->actionCameraLeft, &QAction::triggered, this,
                     &vtkWindowCube::resetCameraLeft);

    // ── Edit ─────────────────────────────────────────────────────────────────
    // It held one entry, "Edit LUT", which is a menu that exists to hold a menu
    // item. It now holds what the window can actually undo — the copilot's
    // display changes, which were reversible all along but reachable only from
    // the assistant panel — plus the colour-map editor, renamed to match the
    // "Color map" control it opens in the left dock.
    ui->actionEditLUT->setText(u"Edit Color Map…"_s);
    ui->actionEditLUT->setIcon(QIcon(u":/icons/COLORIZE.png"_s));
    ui->actionEditLUT->setToolTip(
            u"Open the colour-map editor for the 3-D volume: stops, opacity curve "
            u"and range."_s);
    QObject::connect(ui->actionEditLUT, &QAction::triggered, this,
                     &vtkWindowCube::showLUTCustomizer);

    m_actUndoCopilot = new QAction(u"Undo Copilot Display Changes"_s, this);
    m_actUndoCopilot->setShortcut(QKeySequence::Undo);
    m_actUndoCopilot->setToolTip(
            u"Put the display back as it was before the assistant's last batch of "
            u"changes (colour map, threshold, render and blend mode, channel). It "
            u"does not undo computed products."_s);
    m_actUndoCopilot->setEnabled(false);   // nothing to undo until the copilot acts
    QObject::connect(m_actUndoCopilot, &QAction::triggered, this,
                     &vtkWindowCube::undoCopilotActions);
    ui->menuEdit->insertAction(ui->actionEditLUT, m_actUndoCopilot);
    ui->menuEdit->insertSeparator(ui->actionEditLUT);

    // Setup menu View
    auto imageGroup = new QActionGroup(this);
    imageGroup->addAction(ui->actionSlice);
    imageGroup->addAction(ui->actionMomentMap);
    QObject::connect(imageGroup, &QActionGroup::triggered, this, [this](QAction *action) {
        if (action == ui->actionMomentMap) {
            // Route through the availability guard — may show the computation dialog,
            // revert to Slice on cancel/failure, or show an existing moment map.
            this->requestMomentMode();
        } else {
            this->changeImageRenderer(); // Slice — also syncs sidebar
        }
        this->updateLUTCustomizer();
    });
    auto cubeGroup = new QActionGroup(this);
    cubeGroup->addAction(ui->actionIsosurface);
    cubeGroup->addAction(ui->actionVolume);
    QObject::connect(cubeGroup, &QActionGroup::triggered, this, &vtkWindowCube::changeCubeRender);

    // Compute Moment: a tool switched on in Tools; its parameters are a block of
    // the right Inspector (issue #685, vtkWindowCube_ToolParams.cpp).
    this->setupMomentTool();

    // Line-width map, baseline subtraction and stacking: tools switched on in
    // Tools; their parameters are blocks of the right Inspector (issue #685,
    // vtkWindowCube_SpectralTools.cpp).
    this->setupLinewidthTool();
    this->setupBaselineTool();
    this->setupStackTool();

    this->updateBackendDerivedActionsAvailability();

    // ── WCS ──────────────────────────────────────────────────────────────────
    // Two exclusive choices about the same thing, the sky coordinates drawn on
    // the overlay: which FRAME they are in, and how they are FORMATTED. Both are
    // meaningless without celestial axes, so the whole menu switches off for a
    // cube that has none — and, as everywhere else, it says why rather than just
    // greying out (a disabled menu shows its tooltip; a disabled menu BAR entry
    // does not, so the reason goes in the title).
    auto groupWCS = new QActionGroup(this);
    groupWCS->addAction(ui->actionGalactic);
    groupWCS->addAction(ui->actionFK5);
    groupWCS->addAction(ui->actionEcliptic);
    const bool hasCelestial = this->remoteHasCelestialAxes();
    ui->menuWCS->setEnabled(hasCelestial);
    // The two overlays stay without a sky: a cube on linear axes (a simulation
    // box, issue #83) is labelled with its own coordinates, or with voxel
    // indices when it has none. They say so instead of promising a sky grid.
    if (!hasCelestial) {
        this->actionShowWcsAxes->setText(u"Axes on the 2-D Panes"_s);
        this->actionShowWcsAxes->setToolTip(
                u"Draw the slice and moment panes' axes with tick labels in the cube's "
                u"own coordinates (its axes are not celestial)."_s);
        this->actionShow3dWcsAxes->setText(u"Axes Box in the 3-D View"_s);
        this->actionShow3dWcsAxes->setToolTip(
                u"Show a labelled bounding box in the 3-D view, with ticks in the "
                u"cube's own coordinates (its axes are not celestial)."_s);
    }
    if (!hasCelestial) {
        ui->menuWCS->setTitle(visivo::wcsMenuTitleWithoutSkyChoice(this->remoteDatasetCtype[0],
                                                                   this->remoteDatasetCtype[1]));
        ui->menuWCS->setToolTip(visivo::wcsMenuToolTipWithoutSkyChoice(
                this->remoteDatasetCtype[0], this->remoteDatasetCtype[1]));
    }
    QObject::connect(groupWCS, &QActionGroup::triggered, this, &vtkWindowCube::changeLegendWCS);
    for (QAction *a : { ui->actionGalactic, ui->actionFK5, ui->actionEcliptic })
        a->setToolTip(u"Draw the sky overlay in %1 coordinates."_s
                              .arg(a->text().remove(u'&')));
    ui->menuWCS->addSeparator();
    auto *formatGroup = new QActionGroup(this);
    this->actionWcsSexagesimal = ui->menuWCS->addAction(u"Sexagesimal"_s);
    this->actionWcsDecimal = ui->menuWCS->addAction(u"Decimal"_s);
    this->actionWcsSexagesimal->setCheckable(true);
    this->actionWcsDecimal->setCheckable(true);
    this->actionWcsSexagesimal->setToolTip(
            u"Label the overlay as hours/degrees, minutes and seconds (12h34m56s)."_s);
    this->actionWcsDecimal->setToolTip(u"Label the overlay in decimal degrees (188.7354°)."_s);
    ui->menuWCS->setToolTipsVisible(true);
    formatGroup->addAction(this->actionWcsSexagesimal);
    formatGroup->addAction(this->actionWcsDecimal);
    this->setupSpectralAxisMenu();
    QObject::connect(formatGroup, &QActionGroup::triggered, this, [this](QAction *action) {
        this->wcsFormatExplicitlyChosen = true;
        this->useSexagesimalWcsFormat = action == this->actionWcsSexagesimal;
        this->invalidateWcsOverlayCache();
        this->requestWcsOverlayRender();
        this->refresh3dWcsAxesIfShown();
    });
    this->applyDefaultWcsFormatForSelectedFrame();

    // Setup menu Tools
    //
    // Final structure (consistent with the sidebar Tools page):
    //   EXPLORATION : Extract Spectrum, Open in VR
    //   ───────────
    //   ANALYSIS    : Estimate Noise, Compute Moment, Line-width Map,
    //                 Baseline Subtraction, Stack Spectral Cubes,
    //                 Extract PV Diagram
    //   ───────────
    //   REGIONS     : Box / Circle / Polygon / Annulus
    //   ───────────
    //   CATALOGUE   : Load / Show / Show Labels / Clear
    //
    // The .ui file pre-populates the EXPLORATION head and the four ANALYSIS
    // items from the .ui (Compute Moment, Line-width, Baseline, Stack); the
    // other actions are created in code and slotted into the right group
    // via QMenu::insertAction(beforeAction, ...).

    ui->actionExtractSpectrum->setCheckable(true);
    QObject::connect(ui->actionExtractSpectrum, &QAction::toggled, this,
                     &vtkWindowCube::setProbeModeActive);

    // EXPLORATION: Open in VR, inserted right after Extract Spectrum (i.e.
    // before the first separator the .ui placed between EXPLORATION and
    // ANALYSIS). We *don't* runtime-probe up front: most OpenXR loaders cap
    // the process at one xrInstance and the probe leaks enough state that
    // the real open() then fails with LIMIT_REACHED. Instead, click → real
    // attempt → friendly error dialog on failure.
    QAction *actOpenInVR = nullptr;
    {
        actOpenInVR = new QAction(u"Open in VR"_s, ui->menuTools);
        const bool compiled = CubeVRController::isCompiledIn();
        actOpenInVR->setEnabled(compiled);
        // Checkable so the linked QToolButton (sidebar) visually latches when
        // a VR session is active. Toggling acts as open/close.
        actOpenInVR->setCheckable(true);
        if (!compiled) {
            actOpenInVR->setToolTip(u"This build was compiled without VR support. "
                                    u"Rebuild with -DVISIVO_ENABLE_VR=ON (requires VTK "
                                    u"with the RenderingOpenXR module)."_s);
        } else {
            actOpenInVR->setToolTip(u"Open the current cube in your VR headset. "
                                    u"Requires a running OpenXR runtime (SteamVR / "
                                    u"Oculus / WMR) and a connected HMD. The desktop "
                                    u"volume, LUT and threshold stay synchronised. "
                                    u"Click again to close the VR session."_s);
        }
        QObject::connect(actOpenInVR, &QAction::triggered, this, [this, actOpenInVR]() {
            // Toggle. If we already have a live VR session, the user clicking
            // the (now-checked) button means "stop". Otherwise it's "start".
            if (m_vrController && m_vrController->isActive()) {
                m_vrController->close();
                // sessionEnded() will fire and the lambda below resets the
                // action's checked state — nothing to do here.
                return;
            }
            auto *cubeRen = ui->vtkCube->renderWindow()
                    ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()
                    : nullptr;
            if (!cubeRen || !this->volume) {
                actOpenInVR->setChecked(false);
                QMessageBox::warning(this, u"Open in VR"_s,
                                     u"The cube is not ready yet, wait for the "
                                     u"preview to load and try again."_s);
                return;
            }
            // The headset shows the window's single volume, which must be the
            // one on screen to open: the refined box goes first.
            this->clearLod(u"Refined box removed: the cube is shown in VR."_s);
            if (!m_vrController) {
                m_vrController = new CubeVRController(this);
                // Reflect session-end (whether from desktop close or from
                // inside the headset) back onto the action's checked state,
                // so the sidebar button un-latches in both cases.
                QObject::connect(m_vrController.data(), &CubeVRController::sessionEnded,
                                 actOpenInVR, [actOpenInVR]() {
                                     actOpenInVR->setChecked(false);
                                 });
            }
            if (!m_vrController->open(cubeRen, this->volume)) {
                actOpenInVR->setChecked(false);
                QMessageBox::warning(this, u"Open in VR"_s, m_vrController->lastError());
            } else {
                actOpenInVR->setChecked(true);
            }
        });
        // Insert into EXPLORATION group — i.e. right after Extract Spectrum,
        // before the first separator that the .ui placed after it.
        const auto toolsActions = ui->menuTools->actions();
        QAction *firstSep = nullptr;
        for (QAction *a : toolsActions) {
            if (a->isSeparator()) { firstSep = a; break; }
        }
        if (firstSep) {
            ui->menuTools->insertAction(firstSep, actOpenInVR);
        } else {
            ui->menuTools->addAction(actOpenInVR);
        }
        // Outside the branch: the .ui supplies a separator, so construction takes
        // the insertAction path and recording it only in the else left the member
        // null — cubeTools() then skipped it and the regroup dropped it from the
        // menu too, so "Open in VR" vanished from all three lists at once.
        this->m_actOpenInVR = actOpenInVR;
    }

    // Views: the headset path that needs no VR runtime here — the backend's
    // WebXR page opened on a Quest through adb (issue #172). Its place in the
    // menu and the Inspector comes from cubeTools(), like every other tool.
    this->m_actOpenInVrHeadset = new QAction(u"Open in VR Headset…"_s, ui->menuTools);
    this->m_actOpenInVrHeadset->setToolTip(
            u"Continue with this cube in a Meta Quest connected with adb (USB or Wi-Fi): the "
            u"headset's browser opens the backend's VR page in this window's session. No VR "
            u"runtime is needed on this computer."_s);
    QObject::connect(this->m_actOpenInVrHeadset, &QAction::triggered, this,
                     &vtkWindowCube::openInVrHeadset);
    ui->menuTools->addAction(this->m_actOpenInVrHeadset);
    this->setupShowInHeadsetAction();   // issue #188, vtkWindowCube_VrShare.cpp
    this->setupHeadsetHub();            // issue #238, vtkWindowCube_VrActivity.cpp
    this->setupLevelOfDetail();         // issue #321, vtkWindowCube_Lod.cpp

    // ANALYSIS: Estimate Noise goes at the head of the group (before Compute
    // Moment), to match the sidebar's "Estimate Noise → Moment Map" order.
    this->actionEstimateNoise = new QAction(u"Estimate Noise..."_s, ui->menuTools);
    this->setupNoiseTool();   // switched on in Tools, region in the Inspector (#685)
    ui->menuTools->insertAction(ui->actionComputeMoment, this->actionEstimateNoise);
    // §5.1b: show action tooltips on hover in the Tools menu so a disabled tool states its
    // reason ("a moment map is collapsed in velocity …"), not just a status-bar tip.
    ui->menuTools->setToolTipsVisible(true);

    // ANALYSIS: Extract PV Diagram goes at the tail of the group (after Stack
    // Spectral Cubes, which is currently the last action defined in .ui).
    this->actionExtractPvDiagram = ui->menuTools->addAction(u"Extract PV Diagram…"_s);
    this->actionExtractPvDiagram->setCheckable(true);
    QObject::connect(this->actionExtractPvDiagram, &QAction::toggled, this,
                     &vtkWindowCube::setPvModeActive);

    // ANALYSIS: angular power spectrum and skeleton of the moment map (#29).
    this->setupMomentMapTextureTools();
    // ANALYSIS: Gaussian components of a region of the slice or moment map (#493).
    this->setupImageFit();

    // ANALYSIS: several-component line fit of the spectrum in the active pane (#492).
    this->setupLineFitTool();

    // ANALYSIS: contours of the slice and of the maps in the panes (#681).
    this->setupContourTool();

    // ANALYSIS: surfaces at several levels, in the 3-D view (#526, #685).
    this->setupIsoLevelsTool();

    // ANALYSIS: Channel Maps mosaic (N × M grid of consecutive slice panels).
    this->m_actChannelMaps = ui->menuTools->addAction(u"Channel Maps…"_s);
    this->m_actChannelMaps->setToolTip(
            u"Display a mosaic of N consecutive channel slices with the same "
            u"color scale, useful for identifying coherent structures across "
            u"the spectral axis. Settings in Inspector ▸ Parameters."_s);
    this->setupChannelMapsTool();

    // ANALYSIS: persist-to-FITS exports (sub-cube crop + moment map). These
    // round-trip the heavy work through the backend exactly like the rest
    // of the ANALYSIS group, so the UI thread stays responsive while the
    // FITS is being written.
    // Smooth / regrid — the same backend operation the image viewer offers, on
    // every plane of the cube. Spatial only: smoothing along the spectral axis
    // would be a different instrument, not a filter.
    m_actFilterFits = ui->menuTools->addAction(u"Smooth / Regrid…"_s);
    m_actFilterFits->setToolTip(
            u"Gaussian-smooth and/or shrink every plane of this cube on the backend, "
            u"into a new FITS file in the Workspace."_s);
    QObject::connect(m_actFilterFits, &QAction::triggered, this, [this]() {
        const double cdeltX = std::abs(this->remoteDatasetCdelt[0]);
        const double cdeltY = std::abs(this->remoteDatasetCdelt[1]);
        const double scaleDeg = (std::isfinite(cdeltX) && cdeltX > 0
                                 && std::isfinite(cdeltY) && cdeltY > 0)
                ? 0.5 * (cdeltX + cdeltY)
                : 0.0;
        auto *dialog = new FilterFitsDialog(this->filepath, scaleDeg * 3600.0,
                                            this->remoteDatasetWidth, this->remoteDatasetHeight,
                                            this->remoteBackendUrl, this->remoteBackendToken,
                                            this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        QPointer<vtkWindowCube> self(this);
        QObject::connect(dialog, &FilterFitsDialog::filtered, this,
                         [this, self](const QString &path) {
                             if (!self)
                                 return;
                             // A cube cannot layer another cube: the result is
                             // a dataset of its own, and only the host opens one.
                             emit this->openBackendFitsRequested(
                                     path, QFileInfo(path).fileName());
                         });
        dialog->open();
    });

    m_actExportSubCube = ui->menuTools->addAction(u"Export Sub-Cube as FITS…"_s);
    m_actExportSubCube->setToolTip(
            u"Crop the current cube to a spatial+spectral ROI and persist "
            u"it as a standalone FITS file (WCS preserved)."_s);
    QObject::connect(m_actExportSubCube, &QAction::triggered,
                     this, &vtkWindowCube::exportSubCubeAsFits);

    m_actMaskRegion = ui->menuTools->addAction(u"Mask 3-D Region…"_s);
    m_actMaskRegion->setToolTip(
            u"Blank the voxels inside or outside a 3-D box (full dimensions + WCS "
            u"kept) → a new masked cube you can moment-map / profile on just the "
            u"selection. Isolate anomalous gas, or remove an artefact."_s);
    QObject::connect(m_actMaskRegion, &QAction::triggered,
                     this, &vtkWindowCube::maskCubeRegion3d);

    // SoFiA-2 source finding. It existed only in the Data Hub's Science menu,
    // where it ran against "the last dataset opened" — a cube tool reachable
    // only from the one place that does not know which cube you are looking at.
    // The host already had the request signal (the copilot's show_sources uses
    // it) and captures this window's own dataset, so the tool just needed to be
    // in the list.
    m_actSourceFind = ui->menuTools->addAction(u"Source Finding (SoFiA-2)…"_s);
    m_actSourceFind->setToolTip(
            u"Run the SoFiA-2 source finder over this cube, with parameters "
            u"suggested from the data; needs SoFiA-2 on the backend."_s);
    QObject::connect(m_actSourceFind, &QAction::triggered, this,
                     [this]() { emit this->sourceFinderRequested(); });

    m_actLteCo = ui->menuTools->addAction(u"CO Isotopologues (LTE)…"_s);
    m_actLteCo->setToolTip(
            u"Optical depth, T_ex, column densities, N(H₂) and mass from ¹³CO and C¹⁸O "
            u"(optionally ¹²CO) open in this session, per region and as maps."_s);
    m_lteGate = new LteInputGate(m_actLteCo, this);   // greyed until two inputs (#885)
    m_lteGate->apply(this->hasBackendVisibleDataset());   // setMomentActionsEnabled() follows
    this->setupLteTool();   // switched on in Tools, parameters in the Inspector (#685)

    m_actKinematicLasso = ui->menuTools->addAction(u"Kinematic Lasso (click to select)"_s);
    m_actKinematicLasso->setCheckable(true);
    m_actKinematicLasso->setToolTip(
            u"Click a source in the 3-D view to select the whole kinematically-"
            u"coherent object (geodesic, velocity-aware), no coordinates, no box. "
            u"The green isosurface is the selection."_s);
    QObject::connect(m_actKinematicLasso, &QAction::toggled,
                     this, &vtkWindowCube::setKinematicLassoActive);
    QObject::connect(&m_lassoSelectWatcher,
                     &QFutureWatcher<RemoteKinematicSelectResult>::finished,
                     this, &vtkWindowCube::onLassoSelectReady);
    QObject::connect(&this->m_lassoLevelsWatcher, &QFutureWatcher<BackendKinematicLevelsResult>::finished,
                     this, &vtkWindowCube::onLassoLevelsReady);

    m_actExportChannel2d = ui->menuTools->addAction(
            u"Export Current Channel as 2-D FITS…"_s);
    m_actExportChannel2d->setToolTip(
            u"Save the currently displayed channel as a true 2-D FITS image "
            u"(no degenerate spectral axis). Use this to extract Q/U/I/V at a "
            u"single frequency for the Stokes / spectral-index workflows."_s);
    QObject::connect(m_actExportChannel2d, &QAction::triggered,
                     this, &vtkWindowCube::exportCurrentChannelAs2dFits);

    // Stokes / polarimetry (vtkWindowCube_Polarisation.cpp): companion
    // discovery, PI/PA and RM synthesis, all computed backend-side.
    this->setupPolarisationTools();

    m_actSliceHistogram = ui->menuTools->addAction(u"Pixel Histogram"_s);
    m_actSliceHistogram->setToolTip(
            u"Open the histogram of the active 2-D pane (the channel or a map) as a tab of the "
            u"Results row, with two draggable markers that are the colour range and clip it as "
            u"they move. Useful for identifying multi-plane products such as the planes of "
            u"MFImage RM cubes."_s);
    QObject::connect(m_actSliceHistogram, &QAction::triggered,
                     this, &vtkWindowCube::showSliceHistogramPanel);

    m_actExportSelected = ui->menuTools->addAction(u"Export Selected View…"_s);
    QObject::connect(m_actExportSelected, &QAction::triggered,
                     this, &vtkWindowCube::exportSelectedView);

    m_actExportDisplayedMap = ui->menuTools->addAction(u"Export Displayed Map as FITS…"_s);
    m_actExportDisplayedMap->setToolTip(
            u"Save the 2-D map currently shown in a pane — a moment, a line-width "
            u"map, polarised intensity, a Faraday-depth map — as a standalone 2-D "
            u"FITS in Workspace Exports, with the celestial WCS and the parameters "
            u"it was computed with recorded as HISTORY."_s);
    QObject::connect(m_actExportDisplayedMap, &QAction::triggered, this,
                     [this]() { this->exportDisplayedMapAsFits(); });

    m_actExportMomentFits = ui->menuTools->addAction(u"Export Moment Map as FITS…"_s);
    m_actExportMomentFits->setToolTip(
            u"Persist the moment map currently displayed in the 2-D view "
            u"as a standalone 2-D FITS file (celestial WCS + BUNIT)."_s);
    // Disabled until a moment has actually been computed (otherwise we'd
    // have nothing to export). updateMomentExportEnabled() flips this on
    // when momentController publishes its first result.
    m_actExportMomentFits->setEnabled(false);
    // Through a lambda, not a member-pointer: triggered(bool) cannot bind to a
    // slot taking a QString, and the action's own path wants the default.
    QObject::connect(m_actExportMomentFits, &QAction::triggered, this,
                     [this]() { this->exportMomentMapAsFits(); });

    // Send current slice / moment to an open image viewer as contour overlay
    // "Send Slice to Image Viewer" read as "open this slice in an image viewer",
    // so its needing a viewer ALREADY open looked like a bug rather than the
    // point of the tool (user report). The name says what it does now.
    m_actSendSliceToImage = ui->menuTools->addAction(u"Overlay Slice on an Open Image"_s);
    m_actSendSliceToImage->setToolTip(
            u"Draw the current 2-D slice as contours over an image that is already "
            u"open in an image viewer, to compare the two. It does not open a "
            u"viewer of its own: open the image first, then come back here."_s);
    QObject::connect(m_actSendSliceToImage, &QAction::triggered, this, [this]() {
        auto *output = this->remoteSliceDisplaySource
                ? vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0))
                : nullptr;
        if (!output || output->GetNumberOfPoints() == 0) {
            statusBar()->showMessage(u"No 2-D slice data available."_s, 2000);
            return;
        }
        // The signal is relayed by MainWindow to the FIRST open image viewer; with
        // none open it went nowhere and the click did nothing at all. The tool gate
        // disables the action in that case — this covers the window between a
        // viewer closing and the next gate pass.
        bool haveViewer = false;
        for (QWidget *w : QApplication::topLevelWidgets())
            if (w && w->inherits("vtkWindowImage")) {
                haveViewer = true;
                break;
            }
        if (!haveViewer) {
            statusBar()->showMessage(
                    u"No image viewer open - open a 2-D FITS image first; the slice "
                    u"overlays there as contours."_s,
                    5000);
            this->applyMomentToolGate();
            return;
        }
        const int ch = ui->sliderSlice->value();
        const QString label = QStringLiteral("Slice CH %1 from %2")
                .arg(ch).arg(visivo::datasetDisplayName(this->filepath));
        emit contourDataReady(label, output);
    });

    // Region IO (CRTF/DS9) on the 2-D view — interop parity with the image viewer.
    m_actImportCubeRegion = ui->menuTools->addAction(u"Import Region (CRTF/DS9)…"_s);
    m_actImportCubeRegion->setToolTip(
            u"Read a ds9 or CASA CRTF region file into this window's regions: every region "
            u"and shape, in any frame, placed with the cube's WCS. Lines that cannot be shown "
            u"are listed with the reason."_s);
    QObject::connect(m_actImportCubeRegion, &QAction::triggered, this,
                     [this]() { this->importRegionsFromFile(); });
    m_actExportCubeRegion = ui->menuTools->addAction(u"Export Region (CRTF/DS9)…"_s);
    m_actExportCubeRegion->setToolTip(
            u"Save the drawn region as a CASA CRTF or DS9 (.reg) file."_s);
    QObject::connect(m_actExportCubeRegion, &QAction::triggered,
                     this, &vtkWindowCube::exportRegionsToFile);
    // Properties, Analyse, Delete, Undo and Redo of the region list.
    this->setupRegionListActions();
    // A 2-D map from another file in Session Data (issue #584).
    this->setupExternalMapActions();

    // Kinematic-model overlay (F2): contour a tilted-ring rotating-disk model
    // over the cube to highlight gas departing from regular rotation.
    m_actKinematicModel = ui->menuTools->addAction(u"Kinematic Model Overlay"_s);
    // A panel tool: on while its parameters are open in Inspector ▸ Parameters, off once it has
    // built the model (or when it is switched off).
    m_actKinematicModel->setCheckable(true);
    ToolRowText::markPanelTool(m_actKinematicModel);
    m_actKinematicModel->setToolTip(
            u"Overlay a tilted-ring rotating-disk model on the cube to highlight "
            u"gas that departs from regular rotation (anomalous / extra-planar). The model's "
            u"parameters are set in Inspector ▸ Parameters."_s);
    QObject::connect(m_actKinematicModel, &QAction::toggled,
                     this, &vtkWindowCube::setKinematicToolOn);
    QObject::connect(&this->m_kinematicWatcher,
                     &QFutureWatcher<RemoteKinematicModelResult>::finished,
                     this, &vtkWindowCube::onKinematicModelReady);

    // Movie export (F3): channel scan / camera orbit → MP4 (or PNG frames).
    m_actExportMovie = ui->menuTools->addAction(u"Export Movie…"_s);
    m_actExportMovie->setToolTip(
            u"Export an animation (a velocity channel scan, or a 3-D camera "
            u"orbit) as an MP4 video, or as a PNG frame sequence."_s);
    QObject::connect(m_actExportMovie, &QAction::triggered,
                     this, &vtkWindowCube::showExportMovieDialog);

    // Save View As… (#528): the 3-D view as an image, with the options a figure needs.
    m_actSaveView = ui->menuTools->addAction(u"Save View As…"_s);
    m_actSaveView->setToolTip(
            u"Save the 3-D view as a PNG (any size, optionally with a transparent "
            u"background), or as a PDF or SVG with the axes, colour bar and title as "
            u"vectors over the render."_s);
    QObject::connect(m_actSaveView, &QAction::triggered, this, &vtkWindowCube::saveViewAs3d);

    // Linked views (F3): sync camera / channel / colour-scale with other open
    // cube viewers that also have linking enabled.
    // "Link Views", with the rest in the tooltip. The full sentence measured
    // 258 px against the ~236 px a tool button in the Inspector's Analysis list
    // has — the only one of the thirty that did not fit — and shortening the
    // ACTION rather than overriding the button is what makes it stick:
    // QToolButton re-reads its text from the action on every change, so a
    // per-button override would be undone by the first click.
    m_actLinkViews = ui->menuTools->addAction(u"Link Views"_s);
    m_actLinkViews->setCheckable(true);
    m_actLinkViews->setToolTip(
            u"Synchronise camera, velocity channel and colour map across the open cube "
            u"viewers - for side-by-side comparison. Turning it on brings the other open "
            u"cube windows into the group; turn it off in a window to leave. Same as the "
            u"Linked button in the toolbar."_s);
    QObject::connect(m_actLinkViews, &QAction::toggled,
                     this, &vtkWindowCube::setLinkViews);
    vtkWindowCube::s_registry.add(this);
    // A new window gives existing linked windows a cross-window peer, so refresh
    // their facet-chip enabled state (this window's own chips are refreshed at the
    // end of its toolbar setup). See refreshLinkedFacetChips's `master` gate.
    for (const auto &w : vtkWindowCube::s_registry.snapshot())
        if (w && w != this)
            w->refreshLinkedFacetChips();
    // ...and an image window can now link to this cube (issue #522).
    vtkWindowImage::refreshLinkTargets();

    // REGIONS group
    ui->menuTools->addSeparator();
    this->actionBoxRegion     = ui->menuTools->addAction(u"Box Region Analysis"_s);
    this->actionCircleRegion  = ui->menuTools->addAction(u"Circle Region Analysis"_s);
    this->actionPolygonRegion = ui->menuTools->addAction(u"Polygon Region Analysis"_s);
    this->actionAnnulusRegion = ui->menuTools->addAction(u"Annulus Region Analysis"_s);
    this->actionPolylineRegion = ui->menuTools->addAction(u"Polyline Region (path of vertices)"_s);
    this->actionPolylineRegion->setToolTip(
            u"Click each vertex of a path (a jet, a filament, a ridge), double-click to finish: "
            u"kept as a line region of the list, with vertices to drag. Its values along the "
            u"path: Tools ▸ Regions ▸ Profile Along Path; the same path can cut a PV."_s);
    this->actionPolylineRegion->setCheckable(true);
    this->actionBoxRegion->setCheckable(true);
    this->actionCircleRegion->setCheckable(true);
    this->actionPolygonRegion->setCheckable(true);
    this->actionAnnulusRegion->setCheckable(true);
    // ONE group for every tool that takes the pointer (#947, #968): the region shapes, Extract
    // Spectrum (the probe), the PV path, the kinematic lasso and the 3-D spectrum pick. At most
    // one is armed at a time, or none (clicking the armed one turns it off), so the lit button,
    // the amber pane border and the tool that owns the pointer are always the same one. The old
    // setExclusive(false) let the user check Circle and Polygon together, which left the viewer
    // in an undefined region mode. Each action keeps its own toggled() handler, which tears its
    // mode down; the per-pane gates (applyMomentToolGate) still say which can arm.
    this->m_pointerGroup = visivo::makePointerGroup(this);
    for (const visivo::CubePointerTool tool : visivo::kCubePointerTools)
        visivo::addToPointerGroup(this->m_pointerGroup, this->pointerActionFor(tool));
    // The lasso's "Refine on 2-D map" takes the slice pointer too, without being an action of
    // the group: arming any other tool ends it (the lasso itself keeps it, it is its own mode).
    // Connected to changed(), which Qt emits BEFORE toggled(): the refine gives the interactor
    // style and the cursor back first, so the tool being armed finds them as it expects. On
    // toggled() it would run after the probe's, the PV's and the pick's own handlers and
    // overwrite what they just set (#968).
    for (QAction *a : m_pointerGroup->actions())
        if (a != this->m_actKinematicLasso.data())
            QObject::connect(a, &QAction::changed, this, [this, a]() {
                if (a->isChecked() && this->m_lassoEditActive)
                    this->endLassoEdit();
            });
    QObject::connect(this->actionBoxRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Box, checked); });
    QObject::connect(this->actionCircleRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Circle, checked); });
    QObject::connect(this->actionPolygonRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Polygon, checked); });
    QObject::connect(this->actionAnnulusRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Annulus, checked); });
    QObject::connect(this->actionPolylineRegion, &QAction::toggled, this,
                     [this](bool checked) { this->setRegionMode(RegionMode::Polyline, checked); });
    this->setupPathProfile();

    // Wire the sidebar Tools page buttons to their actions via CubeUiAssembler.
    if (m_uiAssembler) {
        m_uiAssembler->wireToolActions(this->actionEstimateNoise,
                                       ui->actionExtractSpectrum,
                                       this->actionExtractPvDiagram,
                                       this->actionCameraRoi,
                                       ui->actionComputeMoment,
                                       ui->actionLinewidthMap,
                                       ui->actionBaselineSubtract,
                                       ui->actionStackCubes,
                                       actOpenInVR,
                                       this->actionShowWcsAxes,
                                       this->actionBoxRegion,
                                       this->actionCircleRegion,
                                       this->actionPolygonRegion,
                                       this->actionAnnulusRegion,
                                       this->m_actChannelMaps);
    }

    this->updateBackendDerivedActionsAvailability();

    // CATALOGUE group (menu-only — overlay state toggles don't fit the
    // sidebar's "do this action" tool-button paradigm).
    ui->menuTools->addSeparator();
    this->actionLoadCatalogueOverlay  = ui->menuTools->addAction(u"Load Catalogue Overlay…"_s);
    this->actionShowCatalogueOverlay  = ui->menuTools->addAction(u"Show Catalogue Overlay"_s);
    this->actionShowCatalogueLabels   = ui->menuTools->addAction(u"Show Catalogue Labels"_s);
    this->actionClearCatalogueOverlay = ui->menuTools->addAction(u"Clear Catalogue Overlay"_s);
    this->actionShowCatalogueOverlay->setCheckable(true);
    this->actionShowCatalogueLabels->setCheckable(true);
    this->actionShowCatalogueOverlay->setEnabled(false);
    this->actionShowCatalogueLabels->setEnabled(false);
    // NOT checked here. It used to start checked-but-disabled, meaning "labels
    // on by default once a catalogue arrives" — a reasonable intent expressed in
    // a way that reads as "labels are on" while there is no catalogue at all.
    // Invisible until the sidebars began mirroring checked state; now it is a
    // highlighted toggle for something that does not exist. The default is
    // applied where it belongs, in loadCatalogueOverlay(), which already sets it.
    this->actionClearCatalogueOverlay->setEnabled(false);
    QObject::connect(this->actionLoadCatalogueOverlay, &QAction::triggered, this,
                     &vtkWindowCube::loadCatalogueOverlay);
    QObject::connect(this->actionShowCatalogueOverlay, &QAction::toggled, this,
                     &vtkWindowCube::setCatalogueOverlayVisible);
    QObject::connect(this->actionShowCatalogueLabels, &QAction::toggled, this,
                     [this](bool) { this->updateCatalogueOverlayLabels(); this->sliceWin->Render();
                                    this->momentWin->Render(); });
    QObject::connect(this->actionClearCatalogueOverlay, &QAction::triggered, this,
                     &vtkWindowCube::clearCatalogueOverlay);
    this->ensureCatalogueDock();

    // Setup Threshold UI
    ui->lineThreshold->setValue(visivo::thresholdValue(this->lowerBound));
    ui->btnCubeColor->setIcon(QIcon(u":/icons/COLORIZE.png"_s));
    QObject::connect(ui->lineThreshold, &QLineEdit::editingFinished, this,
                     &vtkWindowCube::thresholdLineChanged);
    QObject::connect(ui->sliderThreshold, &QSlider::actionTriggered, this,
                     &vtkWindowCube::thresholdSliderChanged);
    QObject::connect(ui->btnCubeColor, &QPushButton::clicked, this,
                     &vtkWindowCube::changeCubeColor);

    // Setup Slice UI
    this->refreshSpectralAxisUi();
    this->setSpectralReadout(0.0);
    QObject::connect(ui->sliderSlice, &QSlider::actionTriggered, this,
                     &vtkWindowCube::sliceSliderChanged);
    QObject::connect(ui->spinSlice, &QSpinBox::valueChanged, this,
                     &vtkWindowCube::sliceSpinChanged);
    {
        const int maxSliceValue = std::max(1, this->remoteSliceCount());
        ui->sliderSlice->setMinimum(1);
        ui->spinSlice->setMinimum(1);
        ui->sliderSlice->setMaximum(maxSliceValue);
        ui->spinSlice->setMaximum(maxSliceValue);
        ui->sliderSlice->setValue(1);
        ui->spinSlice->setValue(1);
    }

    // ── Floating channel scrubber anchored at the bottom of the 3D view ────
    // (mirrors ui->spinSlice; design ref: cubeviewer.jsx "Channel scrubber")
    {
        // Over the view and its colour bar strip together (m_renderHost), so it runs
        // the width of the pane as the 2-D one does, whichever page of the render
        // stack (local view, streamed frames) is shown; the bars keep clear of it
        // (ColourBarColumn::setBottomReserve).
        QWidget *scrubberHost = this->m_renderHost ? this->m_renderHost : ui->vtkCube;
        this->channelOverlay = new ChannelOverlay(scrubberHost);
        scrubberHost->installEventFilter(this->channelOverlay);
        // The colour-bar column over the same host never stands above the strip (#980).
        if (this->m_barColumn3d)
            this->m_barColumn3d->keepStripOnTop(this->channelOverlay, ChannelOverlay::reservedHeight());
        // The ray-traced page draws its own frames from its own controls: the
        // channel slider is for the Local and Remote pages only.
        if (this->m_renderStack && scrubberHost == this->m_renderHost) {
            connect(this->m_renderStack, &QStackedWidget::currentChanged, this->channelOverlay,
                    [this](int) {
                        if (this->channelOverlay && this->m_renderStack)
                            this->channelOverlay->setVisible(
                                    !this->m_rtView
                                    || this->m_renderStack->currentWidget() != this->m_rtView);
                    });
        }
        this->m_volumeColorbar = new VolumeColorbar(this);
        this->m_volumeColorbar->hide();   // until there is a range to show
        this->m_volumeColorbar->attachTo(this->m_barColumn3d);   // beside the view, not over it
        this->m_isoLegend = new IsoLegend(this);   // the isosurface levels' legend (#526)
        this->m_isoLegend->attachTo(this->m_barColumn3d);
        // The same scrubber on the 2-D Slice (see channelOverlay2d).
        this->channelOverlay2d = new ChannelOverlay(ui->vtkImage);
        ui->vtkImage->installEventFilter(this->channelOverlay2d);
        for (ChannelOverlay *co : this->channelOverlays()) {
            co->setRange(ui->spinSlice->minimum(), ui->spinSlice->maximum());
            co->setChannel(ui->spinSlice->value());
            this->pushSpectralReadout(co);
            co->show();
            // Overlay → sidebar spin: drives the existing slice-fetch pipeline.
            QObject::connect(co, &ChannelOverlay::channelChanged, this, [this](int v) {
                if (ui->spinSlice->value() == v) return;
                ui->spinSlice->setValue(v);
            });
        }
        // Sidebar spin → overlay (programmatic updates: range change, animation,
        // user drag of the sidebar slider). SignalBlocker inside ChannelOverlay
        // prevents the bidirectional loop.
        QObject::connect(ui->spinSlice, &QSpinBox::valueChanged, this, [this](int v) {
            for (ChannelOverlay *co : this->channelOverlays()) {
                co->setChannel(v);
                this->pushSpectralReadout(co);
            }
            // The spectrum plots' channel marker follows the slice: updateChannelCursors().
            this->updateChannelCursors(v - 1);
        });
        QObject::connect(ui->sliderSlice, &QSlider::rangeChanged, this,
                         [this](int lo, int hi) {
                             for (ChannelOverlay *co : this->channelOverlays())
                                 co->setRange(lo, hi);
                         });
    }

    // A simulation's grid (axes X, Y, Z) is sliced along any axis and shown in
    // coordinates, not channels (issue #524).
    this->m_simulationVolume = this->detectSimulationVolume();
    this->detectAmrCube();      // an AMR cube gets the mesh's blocks and Refine Box
    this->refreshAxisUnits();   // the file's own axes until the backend's units arrive
    // Backend-authoritative: statistics fields show "-" until populated.
    ui->lineCubeMin->clear();
    ui->lineCubeMax->clear();
    ui->lineCubeMean->clear();
    ui->lineCubeRms->clear();
    ui->lineImgMin->setText(u"-"_s);
    ui->lineImgMax->setText(u"-"_s);
    ui->lineImgMean->setText(u"-"_s);
    this->m_displayedSliceGrid = { 0, 0, 1 };
    this->updateSliceStatsCaption();
    ui->lineImgRms->setText(u"-"_s);
    this->setCubeOpenActionsEnabled(false);
    ui->actionIsosurface->setChecked(false);
    ui->actionVolume->setChecked(true);
    this->discardIsosurface();   // a surface of the cube it replaces
    this->setCubeRenderModeLocally(false);
    this->setRemoteCubeDisplayState(RemoteCubeDisplayState::Preview);
    this->startRemotePreviewLoad();

    // Inspector shell + first health poll: done last so every Analysis-tab tool
    // action (created above) is available and Linked is wired.
    if (this->m_workspaceChrome) {
        this->setupInspector();
        this->m_workspaceChrome->start();
    }
}

vtkWindowCube::~vtkWindowCube()
{
    // Every dataset it holds goes from the backend with the window, unless
    // another window or dialog still holds one (#683). A headset still using
    // the cube keeps them until it leaves; the rest wait a few seconds for
    // workers that are still reading (DatasetRelease.h).
    if (visivo::headsetMayUseDatasets(this->m_headsetHub, this->m_headsetShowing,
                                      !this->m_vrHeadsetDialog.isNull())) {
        QStringList ids;
        for (const auto &ref : this->m_datasetHolds.refs())
            ids << ref.datasetId;
        const VrLink::Inputs in = this->vrHeadsetInputs();
        visivo::keepDatasetsWhileHeadsetConnected(in.baseUrl, in.token, in.sessionId,
                                                  this->remoteBackendUrl, this->remoteBackendToken,
                                                  this->remoteSessionId, ids);
    }
    visivo::releaseWindowDatasets(this->m_datasetHolds, this->remoteBackendToken);
    // Its end message would reach a window already half destroyed.
    this->m_movieTeardown = true;
    if (this->m_movieExporter)
        this->m_movieExporter->disconnect(this);
    this->cancelMovieExport();
    // Its hooks reach into the region list, a member that goes before the
    // children are deleted.
    delete this->m_regionSession;
    // The refined box's blocks leave the renderer while it still exists, and
    // the camera stops asking for new ones.
    this->teardownLevelOfDetail();
    // Child widgets (PV diagram, probe/profile plots, …) are deleted later by ~QWidget, when
    // this object is already half destroyed — but their destroyed() lambdas use `this` as the
    // context and would still run (Qt drops receiver connections only in ~QObject, after the
    // children are gone), calling clearPv()/Render() on torn-down members → segfault on quit.
    // Cut every child → this connection up front.
    for (QObject *child : this->findChildren<QObject *>())
        QObject::disconnect(child, nullptr, this, nullptr);
    // #5b: drop the transitory live-spectrum entry from the SESSION-WIDE registry (panes are
    // being torn down anyway — just clear the registry so a closed window leaves nothing).
    if (!this->m_spectrumLiveId.isEmpty()) {
        ProductRegistry::instance().removeProduct(this->m_spectrumLiveId);
        this->m_spectrumLiveId.clear();
    }
    if (!this->m_regionLiveId.isEmpty()) {   // the live region spectrum's row too (#521)
        ProductRegistry::instance().removeProduct(this->m_regionLiveId);
        this->m_regionLiveId.clear();
    }
    // Pop-out: the grid's event filter on any detached-pane window goes BEFORE teardown (the
    // window is a child → Qt deletes it, but a stray close must not dock into a half-dead cube).
    if (m_paneGrid)
        for (int i = 0; i < 4; ++i)
            if (QWidget *w = m_paneGrid->slot(i).detachedWindow)
                w->removeEventFilter(m_paneGrid);
    // Stop the slice animation timer and detach any vtk observer we installed,
    // so we don't fire callbacks after the widget hierarchy starts going away.
    this->sliceAnimationTimer.stop();
    this->remove3dPickObserver();
    // Leave the linked-views group and drop the camera observer from the exact
    // render window it was added to (weak ptr → only if still alive).
    vtkWindowCube::s_registry.remove(this);
    // Closing a window removes a cross-window peer, so refresh the remaining
    // windows' facet chips (self is already out of the registry).
    for (const auto &w : vtkWindowCube::s_registry.snapshot())
        if (w)
            w->refreshLinkedFacetChips();
    // The images and cubes linked to this cube stop showing its cursor and lose a target.
    for (const auto &img : vtkWindowImage::linkedPeers())
        if (img)
            img->hideLinkedCursor();
    for (const auto &peer : vtkWindowCube::linkedPeers())
        if (peer)
            peer->hideLinkedCursor();
    vtkWindowImage::refreshLinkTargets();
    if (this->m_cubeCameraRenderWindow && this->m_cubeCameraFrameTag != 0)
        this->m_cubeCameraRenderWindow->RemoveObserver(this->m_cubeCameraFrameTag);
    this->m_cubeCameraFrameTag = 0;
    // The 3-D axes' render hook reaches into this window.
    if (this->m_wcs3dAxesRenderer && this->m_wcs3dAxesStartTag != 0)
        this->m_wcs3dAxesRenderer->RemoveObserver(this->m_wcs3dAxesStartTag);
    this->m_wcs3dAxesStartTag = 0;
    // The 2-D windows' frame observers (WCS labels, catalogue labels, camera, #362 redraw): the
    // render windows can still draw a frame while the widgets go away, after the timers and
    // trackers those observers use are gone.
    this->m_sliceOverlayRedraw.stop();
    this->m_momentOverlayRedraw.stop();
    for (const unsigned long tag : this->m_sliceFrameTags)
        this->sliceWin->RemoveObserver(tag);
    for (const unsigned long tag : this->m_momentFrameTags)
        this->momentWin->RemoveObserver(tag);
    this->m_sliceFrameTags.clear();
    this->m_momentFrameTags.clear();
    // §3.2 B3: destroy the per-slot Pane2DViews FIRST — their destructors remove the
    // render-window EndEvent observer, so it can't fire against a half-torn-down widget
    // once `delete ui` starts tearing the pane hierarchy down.
    for (auto &overlay : m_paneRegionOverlays)
        overlay.detach();
    for (auto &overlay : m_paneDraftOverlays)
        overlay.detach();
    for (auto *&pv : m_paneViews) {
        delete pv;
        pv = nullptr;
    }
    m_paneRegionHooked.fill(nullptr);
    delete ui;
}

// ── Sidebar ───────────────────────────────────────────────────────────────────

void vtkWindowCube::showFitsHeaderDialog()
{
    // Reuse the same backend endpoint the Remote File Browser already uses.
    BackendClient client(this->remoteBackendUrl, this->remoteBackendToken);
    const auto result = client.fileHeader(this->filepath);

    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::NonModal);
    dlg->setWindowTitle(u"FITS Header - %1"_s.arg(visivo::datasetDisplayName(this->filepath)));
    dlg->resize(620, 480);

    auto *vbox = new QVBoxLayout(dlg);
    vbox->setContentsMargins(0, 0, 0, 0);
    vbox->setSpacing(0);

    auto *header = new QFrame(dlg);
    header->setStyleSheet(
            QStringLiteral(
                    "QFrame {"
                    "  background-color: %1;"
                    "  border-bottom: 1px solid %2;"
                    "}"
                    "QFrame QLabel { background: transparent; }")
                    .arg(QLatin1StringView(VisivoTheme::kSurfaceContainerLow()),
                         QLatin1StringView(VisivoTheme::kOutline())));
    auto *headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(16, 12, 16, 12);
    headerLayout->setSpacing(2);
    auto *title = new QLabel(u"FITS Header"_s, header);
    title->setStyleSheet(
            QStringLiteral("color: %1; font-size: 14px; font-weight: 700;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurface())));
    headerLayout->addWidget(title);
    auto *sub = new QLabel(this->filepath, header);
    sub->setStyleSheet(
            QStringLiteral("color: %1; font-size: 11px; "
                            "font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    sub->setTextInteractionFlags(Qt::TextSelectableByMouse);
    headerLayout->addWidget(sub);
    vbox->addWidget(header);

    auto *body = new QPlainTextEdit(dlg);
    body->setReadOnly(true);
    body->setLineWrapMode(QPlainTextEdit::NoWrap);
    body->setStyleSheet(
            QStringLiteral(
                    "QPlainTextEdit {"
                    "  background-color: %1; color: %2;"
                    "  font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"
                    "  font-size: 11px;"
                    "  border: none;"
                    "  padding: 12px 14px;"
                    "}")
                    .arg(QLatin1StringView(VisivoTheme::kSurface()),
                         QLatin1StringView(VisivoTheme::kOnSurface())));
    if (result.valid && !result.cards.isEmpty()) {
        body->setPlainText(result.cards.join(u"\n"_s));
    } else if (!result.valid) {
        body->setPlainText(
                QStringLiteral("Could not load FITS header.\n\n%1")
                        .arg(result.error.isEmpty() ? u"Unknown error."_s : result.error));
    } else {
        body->setPlainText(u"(empty header)"_s);
    }
    vbox->addWidget(body, 1);

    // Editing belongs where the header already is — the legacy put it in a
    // separate window that only appeared when a file failed to open.
    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(12, 8, 12, 12);
    actions->addStretch(1);
    auto *edit = new QPushButton(u"Edit…"_s, dlg);
    edit->setEnabled(result.valid && !result.cards.isEmpty());
    edit->setToolTip(u"Correct keywords and save the result as a new FITS file "
                     u"in the Workspace. This file is not modified."_s);
    const QStringList cards = result.cards;
    QPointer<vtkWindowCube> self(this);
    QObject::connect(edit, &QPushButton::clicked, dlg, [this, self, dlg, cards]() {
        if (!self)
            return;
        auto *editor = new FitsHeaderEditorDialog(this->filepath, cards,
                                                  this->remoteBackendUrl,
                                                  this->remoteBackendToken, self);
        editor->setAttribute(Qt::WA_DeleteOnClose);
        QObject::connect(editor, &FitsHeaderEditorDialog::saved, self,
                         [this, self](const QString &path) {
                             if (!self)
                                 return;
                             emit this->openBackendFitsRequested(
                                     path, QFileInfo(path).fileName());
                         });
        editor->open();
        dlg->close();
    });
    actions->addWidget(edit);
    vbox->addLayout(actions);

    dlg->show();
}



// ── setupThresholdPage / setup2dViewPage / setupToolsPage / setupInfoStatsPage
//    have been moved to CubeUiAssembler.  setupSidebar() calls them via
//    m_uiAssembler->build*Page().
// ─────────────────────────────────────────────────────────────────────────────

void vtkWindowCube::applyVolumeLutToPipeline(const QString &name)
{
    if (name.isEmpty())
        return;

    const std::string stdName = name.toStdString();

    // Volume color transfer function only — slice/moment LUTs are managed separately.
    // Use the scalar range of the current cube data so the CTF is mapped over the
    // real data range (not the degenerate [0,0] placeholder range from setup time).
    auto *cubeImage =
            vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    double cubeRange[2] = { this->currentCubeVisibleRange[0],
                            this->currentCubeVisibleRange[1] };
    if (cubeImage && this->volumeHasLocalData()) {
        // GetScalarRange reflects the actual data values including any sanitisation.
        // Voxels read in another unit than the one shown (a Remote view after a
        // switch) keep the rescaled range above instead.
        cubeImage->GetScalarRange(cubeRange);
    }
    // Drawn only on the backend: no preview, the range it reported, so the
    // LUT editor opens on the data's Min/Max rather than the placeholder's.
    if (!(this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0])
        && this->m_remoteRangeKnown && this->m_remoteDataMax > this->m_remoteDataMin) {
        cubeRange[0] = this->m_remoteDataMin;
        cubeRange[1] = this->m_remoteDataMax;
    }
    this->m_volumeLutUserRange = false;   // no range of the view's to keep: the data's
    this->m_volumeRangeIsDefault = false;

    // Keep lutVolume member in sync — it is the authoritative LUT for the 3D
    // LUT customizer dialog and must always reflect the current volume state.
    // build() fills the colormap AND re-applies the tracked stretch so swapping
    // the volume colormap keeps a Sqrt/Square/Power selection.
    LutScale::build(this->lutVolume, stdName, this->m_volumeScaleMode, cubeRange[0], cubeRange[1],
                    this->m_volumeScaleGamma);
    ColorMaps::SetColorTransferFunction(this->lutVolume, this->volumeColorTransferFunction);
    this->volumeColorTransferFunction->SetObjectName(stdName);
    this->refreshVolumeColorbar();
    this->applyCube3dMode();
    // NOTE: does NOT call Render() — caller decides when to render.
}

void vtkWindowCube::setVolumeLut(const QString &name)
{
    if (name.isEmpty())
        return;

    this->m_activeColorMapName = name;

    // Update the combo without triggering the currentTextChanged signal (which
    // would call applyColorMapByName and render prematurely).
    if (auto *combo = m_uiAssembler ? m_uiAssembler->lutCombo() : nullptr)
        visivo::colourmap::show(combo, name);   // no signal; a non-curated map on top

    this->applyVolumeLutToPipeline(name);
    this->refresh3dPaneLutStrips();   // the header swatch(es) of the 3-D pane
    // NOTE: does NOT call Render() — caller is responsible for the next render.
}

void vtkWindowCube::applyColorMapByName(const QString &name, bool keepRange)
{
    if (name.isEmpty())
        return;

    this->m_activeColorMapName = name;

    // The sidebar's combo shows it too, whoever asked for it (the combo's own
    // pick, a linked view, a step of a timeline): set without the signal that
    // would come back here.
    if (auto *combo = m_uiAssembler ? m_uiAssembler->lutCombo() : nullptr) {
        if (combo->currentText() != name)
            visivo::colourmap::show(combo, name);
    }

    // A pick changes the colours only: the range on the view stays (#1119). With
    // none, the map goes over the data's range.
    if (keepRange && this->buildVolumeLutOverOwnRange(name))
        this->applyCube3dMode();
    else
        this->applyVolumeLutToPipeline(name);
    this->refresh3dPaneLutStrips();   // the header swatch(es) of the 3-D pane
    // A floating editor shows the pick too, or its Apply would put the old map back (#1125).
    this->rebindVolumeLutDialog();

    // Re-render the 3D cube view.
    if (ui->vtkCube->renderWindow()) {
        ui->vtkCube->renderWindow()->Render();
    }

    // Mirror to the remote renderer when SSR is active so the volume
    // colours stay in sync with the user's pick.
    this->sendRemoteVolumeLut(name);

    // Linked views: mirror the colour (map + volume stretch) to linked cubes.
    if (this->m_linkViews && !this->m_applyingLinkedUpdate)
        this->broadcastLinkedColour();
}

void vtkWindowCube::sendRemoteVolumeLut(const QString &name)
{
    // Re-push the threshold first so the rebuilt opacity TF uses the latest slider value
    // (same defensive pattern as applyVolumeBlendMode).
    this->resendThresholdToRemote();
    QVariantMap cmd;
    cmd[u"type"_s] = u"set_lut"_s;
    cmd[u"name"_s] = name;
    this->sendRemoteRenderStateCommand(cmd);
    // set_lut returns the backend to its own linear LUT: on another scale, or over a range
    // of the view's, the functions go again, after it.
    this->pushVolumeTransferFunctionsToRemote();
}

void vtkWindowCube::setVolumeInterpolation(vtkVolumeProperty *property, int blendMode)
{
    if (!property)
        return;
    if (visivo::defmask::interpolationFor(blendMode) == visivo::defmask::Interpolation::Nearest)
        property->SetInterpolationTypeToNearest();
    else
        property->SetInterpolationTypeToLinear();
}

void vtkWindowCube::applyVolumeBlendMode(int idx)
{
    const int before = this->m_volumeBlendMode;
    // Tracked for linked-views sync, and recorded even before the volume
    // exists: the mapper takes it when it is built (vtkWindowCube_Setup).
    this->m_volumeBlendMode = idx;
    if (!this->volumeMapper) {
        // No mapper yet, but a threshold may be: the mode's start still applies (#1002).
        this->switchThresholdForBlend(before, idx);
        return;
    }
    switch (idx) {
    case 1:
        this->volumeMapper->SetBlendModeToMaximumIntensity();
        break;
    case 2:
        this->volumeMapper->SetBlendModeToMinimumIntensity();
        break;
    default:
        this->volumeMapper->SetBlendModeToComposite();
        break;
    }
    // MinIP reads the voxels as they are, so a sample between a voxel and a
    // blank or excluded neighbour is not a value of its own (no bright rim along
    // the footprint edge). The refined blocks share this property.
    this->setVolumeInterpolation(this->volume->GetProperty(), idx);
    // The masked copy's excluded voxels depend on the blend mode (#755).
    this->refreshMaskedVolume();
    // MinIP starts from the whole cube, the other modes from the threshold they had (#1002).
    this->switchThresholdForBlend(before, idx);
    // And the threshold is the mask's start in every blend mode but MinIP's.
    this->reconcileMaskStart();
    // The opacity ramp is the mode's own (MinIP keeps what lies below the
    // threshold, #1002): made again, with the share and the caption that say so.
    if (this->m_initialThresholdApplied && this->volumeOpacity && !ui->lineThreshold->text().isEmpty()
        && this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0]) {
        const double threshold = ui->lineThreshold->value();
        this->rebuildVolumeOpacity(threshold);
        this->updateThresholdShare(threshold);
    }
    // Cinematic lighting acts in Composite only: the checkbox and the passes follow.
    this->refreshCinematicLighting();
    // The cast of several fields composites only: it gives way to the plain
    // volume in MIP / MinIP, and comes back in Composite (issue #525).
    if (!m_fields.empty())
        this->rebuildFieldVolumes();
    // MIP and MinIP take an extremum along the whole ray, which separate
    // volumes cannot combine: a refined box ends there (issue #321).
    this->updateRefineBoxAction();
    if (this->m_lod)
        this->m_lod->copySettingsFrom(this->volumeMapper);
    if (ui->vtkCube->renderWindow()) {
        ui->vtkCube->renderWindow()->Render();
    }
    // Mirror blend mode to the remote renderer — push threshold first
    // so MIP/MinIP renders against the user's current slider value,
    // not whatever the backend was last told (which can lag behind
    // when the user hasn't touched the threshold since session open).
    // Across MinIP the threshold moved (its start, or the one it gave back): the session
    // is told it whether or not the user chose it.
    this->resendThresholdToRemote(visivo::volramp::crossesMinIp(before, idx));
    QVariantMap cmd;
    cmd[u"type"_s] = u"set_blend_mode"_s;
    cmd[u"mode"_s] = (idx == 1 || idx == 2) ? idx : 0;
    this->sendRemoteRenderStateCommand(cmd);
    // The backend rebuilt its own (linear) ramp for the mode; on another scale
    // the functions, MinIP's mirrored one included, go again after it.
    this->pushVolumeTransferFunctionsToRemote();
    this->refreshVolumeColorbar();
}

void vtkWindowCube::updateVolumeModeVisibility(bool volumeActive)
{
    // Sidebar cards delegated to assembler.
    if (m_uiAssembler) {
        if (auto *c = m_uiAssembler->volumeModeCard())   c->setVisible(volumeActive);
        if (auto *c = m_uiAssembler->colorMapCard())     c->setVisible(volumeActive);
        if (auto *c = m_uiAssembler->surfaceColorCard()) c->setVisible(!volumeActive);
    }
    // Volume Rendering menu is owned by vtkWindowCube.
    if (this->m_menuVolumeRendering)
        this->m_menuVolumeRendering->setEnabled(volumeActive);
}

// ─────────────────────────────────────────────────────────────────────────────
// 2D View Settings
// ─────────────────────────────────────────────────────────────────────────────

void vtkWindowCube::updateInfoStatsPage()
{
    if (!m_uiAssembler)
        return;

    // ── Dataset load state ────────────────────────────────────────────────────
    CubeUiAssembler::InfoStatsData d;
    switch (this->remoteCubeDisplayState) {
    case RemoteCubeDisplayState::Preview:
        d.loadStateText        = u"Preview proxy"_s;
        d.loadStateStyleSheet  = u"QLabel { font-size: 9px; color: %1; }"_s.arg(QLatin1StringView(VisivoTheme::kWarning()));
        break;
    case RemoteCubeDisplayState::LoadingFullResolution:
        d.loadStateText        = u"Loading full resolution\u2026"_s;
        d.loadStateStyleSheet  = u"QLabel { font-size: 9px; color: %1; font-style: italic; }"_s.arg(QLatin1StringView(VisivoTheme::kWarning()));
        break;
    case RemoteCubeDisplayState::FullResolution:
        d.loadStateText        = u"Full resolution"_s;
        d.loadStateStyleSheet  = u"QLabel { font-size: 9px; color: %1; }"_s.arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()));
        break;
    }

    // ── Coordinate / WCS ─────────────────────────────────────────────────────
    d.wcsFrame    = this->currentWcsFrameLabel();
    if (m_wcsFrameValue)
        InspectorPanel::applyValueStyle(m_wcsFrameValue, d.wcsFrame);
    d.spectralAxis = this->spectralAxisTitle();
    if (this->remoteWcsStatus.compare(u"ok"_s, Qt::CaseInsensitive) == 0) {
        d.wcsBadgeText        = u"OK"_s;
        d.wcsBadgeStyleSheet  = u"QLabel { font-size: 9px; color: #5DA87A; }"_s;
    } else if (this->remoteWcsStatus.compare(u"degraded"_s, Qt::CaseInsensitive) == 0) {
        d.wcsBadgeText        = u"Degraded"_s;
        d.wcsBadgeStyleSheet  = u"QLabel { font-size: 9px; color: #E8A840; }"_s;
    } else {
        d.wcsBadgeText        = u"Repaired"_s;
        d.wcsBadgeStyleSheet  = u"QLabel { font-size: 9px; color: #9a6700; }"_s;
    }
    d.wcsBadgeTooltip = this->remoteWcsWarningMessage;

    // ── System / Status ───────────────────────────────────────────────────────
    d.renderModeText = ui->actionIsosurface->isChecked() ? u"Isosurface"_s : u"Volume Rendering"_s;
    d.imageModeText  = this->viewingSlice() ? u"Slice"_s : u"Moment Map"_s;
    switch (m_momentCardState) {
    case MomentCardState::NoMoment:
        d.momentStateText        = u"-"_s;
        d.momentStateStyleSheet  = u"QLabel { font-size: 9px; color: #AABBCC; }"_s;
        break;
    case MomentCardState::Computing:
        d.momentStateText        = u"Computing\u2026"_s;
        d.momentStateStyleSheet  = u"QLabel { font-size: 9px; color: #E8A840; font-style: italic; }"_s;
        break;
    case MomentCardState::Ready:
        d.momentStateText        = this->momentProvenanceState.summary;
        d.momentStateStyleSheet  = u"QLabel { font-size: 9px; color: #7AAABB; }"_s;
        break;
    case MomentCardState::Error:
        d.momentStateText        = u"Error"_s;
        d.momentStateStyleSheet  = u"QLabel { font-size: 9px; color: #CC6060; }"_s;
        break;
    }

    m_uiAssembler->updateInfoStats(d);
    // (a) the Inspector's 2-D block shows the ACTIVE slice's stats — refresh it whenever the
    // slice data changes (channel scrub / recompute). Cheap for a moment (cached); a fresh
    // pass for the slice, which only runs when the slice is the active source.
    updateActiveMapStats();
}

void vtkWindowCube::applySliceLutByName(const QString &name)
{
    if (name.isEmpty()) {
        return;
    }
    this->m_activeSliceLutName = name;
    const std::string stdName = name.toStdString();

    // Update only the slice LUT — does not touch the 3D volume or moment LUT.
    // build() preserves a Sqrt/Square/Power stretch across the colormap swap.
    const double *r = this->lutSlice->GetTableRange();
    LutScale::build(this->lutSlice, stdName, this->m_sliceScaleMode, r[0], r[1],
                    this->m_sliceScaleGamma);
    if (this->m_sliceInvert)
        invertTable(this->lutSlice);   // §5.4 Invert (range/stretch unchanged)
    this->lutSlice->Modified();
    // An open editor on the slice shows the new map, or its Apply would put the old
    // one back (#1125).
    this->rebindSliceLutEditors();

    // A streamed view colours its cutting plane on the backend: it takes the name too
    // (from the 2-D Display's picker, the plane's, and the editor).
    if (this->m_effectiveRenderMode == RenderMode::Remote
        && this->m_sliceBackdropProductId.isEmpty()) {   // a map's colours are not the plane's
        QVariantMap cmd;
        cmd[u"type"_s] = u"set_slice_lut"_s;
        cmd[u"name"_s] = name;
        this->sendRemoteRenderStateCommand(cmd);
    }

    if (this->active2dWin() && this->viewingSlice()) {
        this->active2dWin()->Render();
    }
    // STEP6-P4: push the slice colour to linked peer windows (no-op during a receiver apply — the
    // m_applyingLinkedUpdate guard inside broadcastLinked2DSliceLut prevents the echo).
    this->broadcastLinked2DSliceLut();
}

void vtkWindowCube::applyMomentLutByName(const QString &name)
{
    if (name.isEmpty()) {
        return;
    }
    this->m_activeMomentLutName = name;
    const std::string stdName = name.toStdString();

    // Update only the moment LUT — does not touch the slice LUT or 3D volume.
    // build() preserves a Sqrt/Square/Power stretch across the colormap swap.
    const double *r = this->lutMoment->GetTableRange();
    LutScale::build(this->lutMoment, stdName, this->m_sliceScaleMode, r[0], r[1],
                    this->m_sliceScaleGamma);
    this->lutMoment->Modified();

    if (this->active2dWin() && !this->viewingSlice()) {
        this->active2dWin()->Render();
    }
}

void vtkWindowCube::requestMomentMode()
{
    // ── Case A: a moment map is already available ─────────────────────────
    if (this->momentProvenanceState.valid) {
        // Sync actions (they may not be in sync yet if called from the sidebar).
        const QSignalBlocker b1(ui->actionSlice);
        const QSignalBlocker b2(ui->actionMomentMap);
        ui->actionSlice->setChecked(false);
        ui->actionMomentMap->setChecked(true);
        m_uiAssembler->sync2dModeSidebar(false);
        this->update2dModeVisibility(false);
        this->changeImageRenderer();
        return;
    }

    // ── Case B: system is busy (cube loading, previous moment in flight) ──
    if (this->isBusy()) {
        // Revert the combo/action to Slice — can't start computation now.
        const QSignalBlocker b1(ui->actionSlice);
        const QSignalBlocker b2(ui->actionMomentMap);
        ui->actionSlice->setChecked(true);
        ui->actionMomentMap->setChecked(false);
        m_uiAssembler->sync2dModeSidebar(true);
        this->update2dModeVisibility(true);
        return;
    }

    // ── Case C: no moment yet — show the configuration dialog ────────────
    // The window is non-modal and stays open across the run, so nothing here can
    // know whether a computation started. It does not need to: the view stays on
    // Slice either way (below) until a result arrives, and the Computing card
    // and start diagnostics hang off MomentMapController::computationStarted.
    DiagnosticsManager::instance()->publish(
            DiagnosticsLevel::Info,
            DiagnosticsCategory::Scientific,
            QStringLiteral("MomentMap"),
            QStringLiteral("No moment map available, opening configuration dialog."),
            this->remoteDatasetId,
            this->remoteSessionId,
            QStringLiteral("moment"));

    this->setMomentOrder(0);

    // Keep the UI in Slice view while computing — applyMomentMapResult() will
    // switch to Moment automatically when the result arrives.
    const QSignalBlocker b1(ui->actionSlice);
    const QSignalBlocker b2(ui->actionMomentMap);
    ui->actionSlice->setChecked(true);
    ui->actionMomentMap->setChecked(false);
    m_uiAssembler->sync2dModeSidebar(true);
    this->update2dModeVisibility(true);
}

void vtkWindowCube::setMomentCardState(MomentCardState state, const QString &detail)
{
    // Ensure MomentCardState stays in sync with the assembler enum.
    // If you add an enumerator to CubeUiAssembler::MomentCardData::State you must
    // add it here too, and vice-versa.
    static_assert(static_cast<int>(MomentCardState::NoMoment)
                  == static_cast<int>(CubeUiAssembler::MomentCardData::State::NoMoment));
    static_assert(static_cast<int>(MomentCardState::Computing)
                  == static_cast<int>(CubeUiAssembler::MomentCardData::State::Computing));
    static_assert(static_cast<int>(MomentCardState::Ready)
                  == static_cast<int>(CubeUiAssembler::MomentCardData::State::Ready));
    static_assert(static_cast<int>(MomentCardState::Error)
                  == static_cast<int>(CubeUiAssembler::MomentCardData::State::Error));

    m_momentCardState = state;
    if (!detail.isEmpty())
        m_momentCardDetail = detail;

    if (m_uiAssembler) {
        CubeUiAssembler::MomentCardData data;
        data.state              = static_cast<CubeUiAssembler::MomentCardData::State>(state);
        data.detail             = m_momentCardDetail;
        data.provenanceSummary  = this->momentProvenanceState.summary;
        data.provenanceDetails  = this->momentProvenanceState.details;
        m_uiAssembler->updateMomentCard(data);
    }
    this->updateInfoStatsPage();
}

void vtkWindowCube::update2dModeVisibility(bool sliceActive)
{
    if (!m_uiAssembler)
        return;
    if (auto *c = m_uiAssembler->sliceControlsCard())  c->setVisible(sliceActive);
    if (auto *c = m_uiAssembler->sliceLutCard())       c->setVisible(sliceActive);
    if (auto *c = m_uiAssembler->momentInfoCard())     c->setVisible(!sliceActive);
    if (auto *c = m_uiAssembler->momentLutCard())      c->setVisible(!sliceActive);
}



// ── Server-side rendering: mode wiring ──────────────────────────────────────
//
// Three render modes are exposed:
//
//   Auto    — try Remote when the backend looks SSR-capable AND the dataset
//             was opened in ``preview_only`` mode (which signals it is too
//             big for a comfortable local full-resolution load). Falls back
//             to Local silently on any failure.
//   Local   — never use the remote renderer (current behaviour, what the
//             user gets before this change rolled out).
//   Remote  — force the remote renderer; surfaces an error banner if the
//             backend can't provide it.
//
// All three live under View → Rendering. A status-bar pill shows the
// effective mode + the live FPS reported by RemoteRenderWidget. Slice
// viewers, moment maps, region tools etc. continue to use the existing
// REST endpoints in either mode.


void vtkWindowCube::applyDeferredPreviewWhenLocal()
{
    // A preview that arrived while the backend was rendering is shown once the
    // switch back to Local has run to its end (a cancelled negotiation, the
    // channel slider moved back), and only if nothing newer replaced it: a
    // full-resolution cube loaded meanwhile is better data than the proxy.
    if (!this->m_deferredPreview)
        return;
    QTimer::singleShot(0, this, [this]() {
        if (!this->m_deferredPreview || this->m_effectiveRenderMode != RenderMode::Local
            || this->m_remoteSwitchInProgress)
            return;
        const RemoteCubePreviewResult deferred = *this->m_deferredPreview;
        this->m_deferredPreview.reset();
        if (this->usingHighResCube)
            return;
        this->applyRemotePreviewResult(deferred);
    });
}

void vtkWindowCube::applyRemotePreviewResult(const RemoteCubePreviewResult &result)
{
    // The cube on screen, read again in another unit: its colour state was rescaled
    // with it and this preview derives none of it again (#1039).
    const bool newUnit = std::exchange(this->m_previewInNewUnit, false)
            && this->m_initialThresholdApplied && result.valid && result.cubeImageData;
    if (result.valid && result.cubeImageData) {
        // The preview's own samples, strided or block means (#320).
        this->m_previewStride = int(result.sampling.scale);
        this->m_previewSource = result.source;
        this->m_previewLevel = result.level;
        // An answer, or a backend without the route (404): either decides
        // what Refine Selected Box can do. A transient failure keeps what
        // was known.
        if (result.pyramid.valid || result.pyramid.httpStatus == 404)
            this->m_lodPyramid = result.pyramid;
        this->setDisplaySampling(result.sampling);
    }
    if (!result.valid || !result.cubeImageData) {
        this->m_cube3dLoadingActor->VisibilityOff();
        this->m_slice2dLoadingActor->VisibilityOff();
        ui->vtkCube->renderWindow()->Render();
        this->sliceWin->Render();
        this->persistentStatusActive = false;
        this->statusMessageClearTimer.stop();
        this->statusBar()->showMessage(result.errorMessage.isEmpty()
                                               ? u"Could not load preview."_s
                                               : result.errorMessage);
        return;
    }

    // The cube's min/max is dominated by background blanks and a
    // few bright peaks, so taking literal min as the volume
    // floor and lowerBound = min + 10% leaves most of the
    // interesting emission below the visibility threshold.
    // 3% gives a tighter noise-floor cut that still hides
    // the constant-zero background but keeps faint emission
    // (the bulk of the science signal) visible.
    const double span = result.cubeRange[1] - result.cubeRange[0];
    this->lowerBound = static_cast<float>(result.cubeRange[0] + 0.03 * span);
    this->upperBound = static_cast<float>(result.cubeRange[1]);
    this->m_boundsFromData = true;
    this->widenThresholdBoundsToRemoteRange();
    // The contour levels were built from the 0..1 placeholder
    // in the constructor; move them onto the real data now.
    this->refreshContourBoundsFromData();

    // The default line mask of a spectral-line cube (#755), on this preview's
    // grid; applyCubeOpenResult below draws the volume through it. A preview
    // without one (any other cube) leaves the plain view.
    // The first local mask of a view that began in Remote (its preview was held
    // back until the switch to Local ended) finds the Remote defaults in place.
    const bool firstLocalMask = !this->m_defaultMaskLocal;
    this->m_defaultMaskLocal = visivo::defmask::parseInfo(result.defaultMask);
    this->m_defaultMaskData = this->m_defaultMaskLocal ? result.defaultMaskData : QByteArray();
    this->m_defaultMaskDims = { result.dataExtent[1] + 1, result.dataExtent[3] + 1,
                                result.dataExtent[5] + 1 };
    this->m_defaultMaskSampling = result.sampling;
    if (!this->m_defaultMaskLocal)
        this->m_defaultMaskData.clear();

    // applyCubeOpenResult() sets currentCubeVisibleRange from the real data.
    // The initial threshold must be applied AFTER this, so that
    // applyThresholdToPipeline() sees correct range control points.
    CubeOpenStageResult stage{ true,
                               { },
                               result.cubeImageData,
                               nullptr,
                               result.cubeRange,
                               { 0., 0. },
                               result.dataExtent,
                               0.,
                               0. };
    stage.meanRmsKnown = false;   // the strided preview carries no mean/RMS of its own
    this->applyCubeOpenResult(stage);
    this->refreshDefaultMaskSwitch();

    // ── Data-driven initial threshold (first load only) ──
    // The backend's default, from the cube's noise (issue #93): about 100
    // noise voxels of the whole cube lie above it, by the rule a remote view
    // starts from. An older backend sends none: then 20 % of the range,
    // which depends on the brightest voxel rather than on the noise.
    std::optional<std::pair<double, double>> startRange;
    bool lateRange = false;   // the range a mask brings to a view that began in Remote
    if (!this->m_initialThresholdApplied) {
        float initial = this->lowerBound + 0.20f * (this->upperBound - this->lowerBound);
        if (result.hasDefaultThreshold) {
            initial = static_cast<float>(result.defaultThreshold);
            // Shown as it is: never clamped to the preview's range.
            const visivo::ThresholdBounds b =
                    visivo::including({ this->lowerBound, this->upperBound }, initial);
            this->lowerBound = b.lower;
            this->upperBound = b.upper;
        }
        // A cube with a default mask starts through it (#755): the threshold and
        // the colour range of the masked voxels, until the switch is turned off.
        std::optional<visivo::defmask::Adopt> maskStart;
        if (this->m_defaultMaskLocal && this->m_defaultMaskWanted)
            maskStart = visivo::defmask::adopt(*this->m_defaultMaskLocal, true, false, false);
        if (maskStart && maskStart->threshold) {
            initial = static_cast<float>(*maskStart->threshold);
            const visivo::ThresholdBounds b =
                    visivo::including({ this->lowerBound, this->upperBound }, initial);
            this->lowerBound = b.lower;
            this->upperBound = b.upper;
        }
        this->m_minipThreshold.reset();   // nothing of an earlier cube applies
        this->m_thresholdByBlend = false;
        this->applyThreshold(initial);   // updates UI + pipeline, no Render
        this->m_initialThresholdApplied = true;
        // A view that opens in MinIP (a restored or linked blend mode) starts from the
        // whole cube, as a switch into it does (#1002).
        if (this->m_volumeBlendMode == visivo::volramp::kMinIntensityBlend) {
            this->m_thresholdByBlend = true;
            this->applyThreshold(static_cast<float>(this->m_minipThreshold.enter(
                    initial, this->thresholdSpan().second)));
        }
        // Where spikes would stretch the colour map, it starts over the
        // emission (issue #755): the range the backend chose, never wider than
        // the data's, which stays the editor's reset and the slider's bounds.
        // Applied below, once the map is built over the data's range.
        if (result.hasDefaultRange)
            startRange = { result.defaultRangeLow, result.defaultRangeHigh };
        if (maskStart)
            startRange = maskStart->range;
        // A field added before this cube arrived waited for it (fetchFieldVolume
        // reads only once the cube is drawn, which this flag says): its voxels now.
        this->fieldsFollowMainCube();
        // After the rest of this load (the LUT is synchronised below).
        const double r0 = result.cubeRange[0], r1 = result.cubeRange[1];
        QTimer::singleShot(0, this, [this, r0, r1]() { this->chooseDefaultScale(r0, r1); });
    } else {
        // The field already holds a threshold (the user's, or a remote
        // session's): the local pipeline draws with it too, unless a mask has
        // only now come with its own and the threshold is not the user's.
        std::optional<visivo::defmask::Adopt> late;
        // A new preview carries a new mask (another region): through the mask, its
        // numbers replace the defaults of the last one, not what the user typed.
        // Not those of the same mask in another unit, already rescaled.
        if (!newUnit && this->m_defaultMaskLocal
            && (firstLocalMask
                || (this->m_defaultMaskWanted && this->m_effectiveRenderMode == RenderMode::Local)))
            late = visivo::defmask::adopt(*this->m_defaultMaskLocal, this->m_defaultMaskWanted,
                                          this->m_userSetThreshold,
                                          this->m_volumeLutUserRange && !this->m_volumeRangeIsDefault);
        // (In MinIP the threshold is the view's own, not the mask's start: #1002.)
        if (late && late->threshold && this->m_volumeBlendMode != visivo::volramp::kMinIntensityBlend) {
            const float value = static_cast<float>(*late->threshold);
            const visivo::ThresholdBounds b =
                    visivo::including({ this->lowerBound, this->upperBound }, value);
            this->lowerBound = b.lower;
            this->upperBound = b.upper;
            this->applyThreshold(value);
        } else {
            this->applyThresholdToPipeline(ui->lineThreshold->value());
        }
        if (late && late->range) {
            startRange = late->range;
            lateRange = true;
        }
        // The first mask of a view that opened Linear without one (Remote came
        // first): the masked scale default follows it. Not on a unit switch,
        // which never changes the stretch on screen.
        if (!newUnit)
            this->adoptMaskedDefaultScale();
    }

    // ── Synchronise the volume LUT to the pipeline ────────
    // setupCubeRenderer() built the color transfer function with
    // cubeRange = {0,0} (placeholder), so Inferno ends up mapped
    // over a degenerate range and VTK clamps all real data to the
    // endpoint color (yellow). Re-apply the selected LUT now that
    // the cube data and its scalar range are known.
    // setVolumeLut goes back to the data's range: a Min/Max the user typed (in
    // Remote, say) is kept across the switch, and a default is applied only
    // where none was typed. A range that was only a default does not outlive
    // the mask's own.
    const double *table = this->lutVolume->GetTableRange();
    const std::pair<double, double> shownRange{ table[0], table[1] };
    const bool rangeWasDefault = this->m_volumeRangeIsDefault;
    const auto source = visivo::defmask::previewRange(
            newUnit, this->m_volumeLutUserRange && shownRange.second > shownRange.first,
            rangeWasDefault, lateRange, startRange.has_value(), this->m_defaultVolumeRangeApplied);
    using RangeFrom = visivo::defmask::PreviewRange;
    if (source == RangeFrom::OnScreen) {
        // The map, its range and the flags stay; only the bar is drawn again.
        this->refreshVolumeColorbar();   // no Render
        this->applyCube3dMode();
    } else {
        this->setVolumeLut(this->m_activeColorMapName);   // no Render
    }
    // setVolumeLut went back to the data's range: a default a remote view
    // adopted before this preview came (Remote, then Local) is applied again.
    // A mask that came again (lateRange) replaces the range the last one gave.
    if (source == RangeFrom::Own) {
        this->applyVolumeColourRange(shownRange.first, shownRange.second);
        this->m_volumeRangeIsDefault = rangeWasDefault;   // the same range, still not typed
    } else if (source == RangeFrom::Start) {
        this->applyDefaultVolumeRange(startRange->first, startRange->second, /*reapply=*/lateRange);
    } else if (source == RangeFrom::EarlierDefault) {
        this->applyDefaultVolumeRange(this->m_defaultVolumeRange.first,
                                      this->m_defaultVolumeRange.second, /*reapply=*/true);
    }
    // A window that replaces another output's takes its volume look now that this
    // one's range is known (the timeline, #586).
    this->advanceSeriesCarry(SeriesStage::Preview);

    // Hide the 3D loading placeholder and do a single final render
    // that reflects real data, correct threshold, and correct LUT.
    this->m_cube3dLoadingActor->VisibilityOff();
    ui->vtkCube->renderWindow()->Render();

    this->setRemoteCubeDisplayState(RemoteCubeDisplayState::Preview);
    qDebug().noquote() << QStringLiteral("[remote-plane] preview valid");
    // Which preview this is (#320): block means of a pyramid level, or every
    // N-th voxel. Said once here and kept in the data-state badge.
    if (this->m_previewStride > 1)
        this->statusBar()->showMessage(CubeLodStatus::previewText(this->m_previewSource, this->m_previewLevel,
                                                                  this->m_previewStride),
                                       8000);
    // The chip names the preview too ("Preview · every 2nd voxel"): now it is known.
    this->refreshRenderHint();
    this->updateRefineBoxAction();
    // A look the headset set before the cube's bounds were known (issue
    // #268): after the default scale chosen above, whichever threshold the
    // field started from.
    QTimer::singleShot(0, this, [this]() { this->followHeadsetLook(); });
    // Pattern B: skip the automatic full-resolution
    // local fetch when EITHER:
    //   (a) backend recommended ``preview_only`` (it
    //       knows the cube is too big to fit locally), OR
    //   (b) the cube's full-res MB exceeds the user's
    //       LocalFullThresholdMb (default 256 MB).
    // Without (b) a 1 GB cube would auto-download all
    // 1 GB locally even though the auto-render-mode
    // logic was already moving us to remote streaming
    // — wasteful, confusing UX (status bar shows
    // "loading full resolution" while the screen is
    // already showing the remote stream). The user
    // can still force a local full-res fetch via View
    // → Load Full Resolution, which sets
    // userForcedFullResolution=true and bypasses both
    // guards.
    const QString fetchWorkDir =
            QDir::home().absoluteFilePath(qApp->applicationName());
    Settings fetchSettings(fetchWorkDir);
    const double fetchCubeMb =
            (static_cast<double>(this->remoteDatasetWidth)
             * static_cast<double>(this->remoteDatasetHeight)
             * static_cast<double>(this->remoteDatasetDepth)
             * 4.0) / (1024.0 * 1024.0);
    const bool tooLargeForLocal =
            fetchCubeMb > static_cast<double>(
                    fetchSettings.getLocalFullThresholdMb());
    const bool shouldAutoLoad =
            this->userForcedFullResolution
            || (this->recommendedLoadMode
                       != QLatin1String("preview_only")
                && !tooLargeForLocal);
    qDebug().noquote() << QStringLiteral(
            "[remote-plane] auto-full-fetch decision "
            "cube=%1MB threshold=%2MB tooLarge=%3 forced=%4 "
            "backend_hint=%5 -> shouldAutoLoad=%6")
            .arg(fetchCubeMb, 0, 'f', 1)
            .arg(fetchSettings.getLocalFullThresholdMb())
            .arg(tooLargeForLocal)
            .arg(this->userForcedFullResolution)
            .arg(this->recommendedLoadMode)
            .arg(shouldAutoLoad);
    if (!shouldAutoLoad) {
        this->clearPersistentStatusMessage();
        const double sizeGiB =
                double(this->datasetFileSizeBytes)
                / double(qint64(1) << 30);
        const double thresholdGiB =
                double(this->datasetFullResThresholdBytes)
                / double(qint64(1) << 30);
        this->statusBar()->showMessage(
                u"Preview-only mode: cube is %1 GB (threshold %2 GB). "
                u"Use View → Load Full Resolution or Crop Region for full-res data."_s
                        .arg(sizeGiB, 0, 'f', 2)
                        .arg(thresholdGiB, 0, 'f', 1),
                10000);
        return;
    }
    if (!this->requestHighResCube()) {
        this->setRemoteCubeDisplayState(this->usingHighResCube
                                                ? RemoteCubeDisplayState::FullResolution
                                                : RemoteCubeDisplayState::Preview);
        this->clearPersistentStatusMessage();
    }
}

void vtkWindowCube::applyRenderMode(RenderMode requested, bool fromUserAction)
{
    // Reentrancy guard. The user can rage-click the banner's "Switch
    // to Remote" button during the 3-5 s WebRTC negotiation —
    // pile-ups used to trigger duplicate session-create requests AND
    // a duplicate ``connectToSession`` on the WebRTC client, which
    // then crashed in libdatachannel on teardown of the orphans.
    // The flag is cleared when the connection reaches Live OR when
    // the user explicitly drops back to Local.
    if ((requested == RenderMode::Remote || requested == RenderMode::Auto)
        && this->m_remoteSwitchInProgress) {
        qDebug().noquote() << QStringLiteral(
                "[remote-render] applyRenderMode(%1) ignored, already switching")
                .arg(requested == RenderMode::Remote ? "Remote" : "Auto");
        return;
    }

    this->m_renderMode = requested;
    // Sync the menu's check state in case this is a programmatic switch
    // (banner close, Auto fallback) rather than a user click.
    if (this->m_actionRenderAuto)   this->m_actionRenderAuto->setChecked(requested == RenderMode::Auto);
    if (this->m_actionRenderLocal)  this->m_actionRenderLocal->setChecked(requested == RenderMode::Local);
    if (this->m_actionRenderRemote) this->m_actionRenderRemote->setChecked(requested == RenderMode::Remote);

    // Auto mode falls back to Remote when either the backend told us
    // ``preview_only`` (it knows the cube is huge) OR the full-res
    // cube size exceeds the user's LocalFullThresholdMb setting. The
    // size-based path is what lets the client decide independently
    // when the backend just says ``auto_full``.
    // Raw QSettings, not Settings: that constructor runs python3 with blocking
    // waits, and this now runs on every cube opened on a remote backend
    // (applyAutoRenderModeOnOpen). Default and clamp mirror
    // Settings::getLocalFullThresholdMb.
    const int rmThresholdMb = [] {
        QSettings raw(vtkWindowCube::settingsIniPath(), QSettings::IniFormat);
        return std::clamp(raw.value(QStringLiteral("Cube/local_full_threshold_mb"), 256).toInt(), 16,
                          16384);
    }();
    const double rmCubeFullMb = (static_cast<double>(this->remoteDatasetWidth)
                                  * static_cast<double>(this->remoteDatasetHeight)
                                  * static_cast<double>(this->remoteDatasetDepth)
                                  * 4.0) / (1024.0 * 1024.0);
    const bool rmSizeWantsRemote =
            rmCubeFullMb > static_cast<double>(rmThresholdMb);
    // A backend that cannot render server-side is not a candidate, for Auto or
    // for an explicit request: /v1/render/* refuses it, and Auto would have gone
    // looking for it on every large cube.
    const bool wantRemote = this->m_serverSideRenderingAvailable
            && ((requested == RenderMode::Remote)
                || (requested == RenderMode::Auto
                    && (this->recommendedLoadMode == QLatin1String("preview_only")
                        || rmSizeWantsRemote)
                    && !this->remoteBackendUrl.isEmpty()));

    if (wantRemote) {
        // Leaving the Local view: the session takes its camera (issue #1051). A
        // session that replaces a lost one is asked for from the Remote page and
        // keeps its own, as does a ray-traced view of the Remote one.
        if (this->m_renderStack && this->m_renderStack->currentIndex() == 0) {
            this->m_carryCameraToRemote = true;
        } else if (this->m_rtView && !this->m_rtFromRemote && this->m_renderStack
                   && this->m_renderStack->currentWidget() == this->m_rtView) {
            // The Local view's ray-traced form: turned there, so that camera.
            this->setLocalViewCamera(
                    visivo::remote::reframedCamera(this->m_rtView->camera(),
                                                   this->raytracedViewShape(), this->m_cube3dShape),
                    /*userMove=*/true);
            this->m_carryCameraToRemote = true;
        }
        // Mark switch in progress so further clicks are ignored until
        // the WebRTC stream goes Live (cleared in
        // ``onRemoteRenderConnectionStateChanged``). Also give the
        // user immediate visual feedback: hide the recommendation
        // banner and show a "Connecting…" message on the Local page
        // so they know the click registered while the 3-5 s WebRTC
        // negotiation happens.
        this->m_remoteSwitchInProgress = true;
        // The user's own switch takes over an automatic reconnection (whose
        // new session is asked for through here, not by the user).
        if (fromUserAction)
            this->cancelRemoteReconnect();
        // A new switch starts without the progress of an earlier one.
        this->m_remotePreparing = false;
        this->m_remotePreparingProgress = 0.0;
        this->m_remoteReconnectingKept = false;
        this->m_remoteQueueStatus.clear();
        // Start the elapsed-time counter that drives the progressive
        // status messages. A 1 Hz ticker re-paints the banner text
        // based on how long we've been waiting — the user sees
        // movement instead of a frozen line, which on a 22 GB cube
        // can sit there for 2-3 minutes while the backend reads the
        // FITS file off /mnt/beegfs and uploads the volume texture
        // to the V100.
        this->m_remoteSwitchElapsed.start();
        // The chip says so at once, with nothing to click: the 3-5 s of WebRTC
        // negotiation used to invite a rage-click on a Switch button, and the
        // m_remoteSwitchInProgress flag alone was correct but invisible. Load full
        // resolution goes with it: a full-volume fetch started here would have both
        // processes allocating the same cube on the same machine.
        this->showRenderHint(u"Connecting to remote rendering…"_s);
        if (!this->m_remoteSwitchProgressTimer) {
            this->m_remoteSwitchProgressTimer = new QTimer(this);
            this->m_remoteSwitchProgressTimer->setInterval(1000);
            QObject::connect(this->m_remoteSwitchProgressTimer,
                             &QTimer::timeout, this, [this]() {
                if (!this->m_remoteSwitchInProgress) {
                    this->m_remoteSwitchProgressTimer->stop();
                    return;
                }
                const qint64 secs = this->m_remoteSwitchElapsed.elapsed() / 1000;
                // Watchdog. The ticker used to narrate an unbounded wait: if the
                // negotiation never reaches Live and never reports a failure —
                // a dropped connection, a wedged backend — the banner counted
                // seconds for ever with both actions disabled. Generous,
                // because a multi-GB cube legitimately takes minutes to land in
                // the backend's GPU.
                constexpr qint64 kSwitchTimeoutS = 300;
                // In the backend's queue (issue #4) it counts from the last
                // answer to a poll, every few seconds while the place is valid:
                // only a backend that stops answering reaches it.
                if (secs >= kSwitchTimeoutS) {
                    this->abortRemoteSwitch(
                            !this->m_remoteQueueStatus.isEmpty()
                                    ? QStringLiteral("The backend stopped answering while this "
                                                     "view waited for a rendering slot (%1 s) - "
                                                     "staying local. Retry Remote later.")
                                              .arg(kSwitchTimeoutS)
                            : this->m_remotePreparing
                                    ? QStringLiteral("Preparing the cube on the backend stopped "
                                                     "advancing for %1 s - staying local. The "
                                                     "build may go on there; retry Remote later.")
                                              .arg(kSwitchTimeoutS)
                                    : QStringLiteral("Remote rendering did not start within %1 s - "
                                                     "staying local. Check the backend's GPU / EGL "
                                                     "support in Diagnostics, then retry.")
                                              .arg(kSwitchTimeoutS));
                    return;
                }
                QString msg;
                if (!this->m_remoteQueueStatus.isEmpty()) {
                    // Waiting for a slot: the place, as the backend last gave it.
                    msg = this->m_remoteQueueStatus;
                } else if (this->m_remotePreparing) {
                    // The backend is building the cube's pyramid: the watchdog
                    // counts from the last progress, so this can take as long as
                    // the build needs while it keeps advancing.
                    msg = QStringLiteral(
                            "Preparing the cube for full resolution on the backend… %1%. "
                            "The preview stays until it is ready; this is needed only the "
                            "first time.")
                                  .arg(qRound(this->m_remotePreparingProgress * 100.0));
                } else if (secs < 5) {
                    msg = QStringLiteral(
                            "Connecting to remote rendering… (%1 s)").arg(secs);
                } else if (secs < 30) {
                    msg = QStringLiteral(
                            "Negotiating WebRTC + allocating cube on backend "
                            "GPU… (%1 s)").arg(secs);
                } else if (secs < 90) {
                    msg = QStringLiteral(
                            "Loading cube into backend GPU memory, large "
                            "datasets take a minute or two… (%1 s elapsed)")
                                  .arg(secs);
                } else {
                    const qint64 mins = secs / 60;
                    const qint64 rem  = secs % 60;
                    msg = QStringLiteral(
                            "Still loading, very large cubes (20+ GB) can "
                            "take several minutes. Elapsed %1m%2s. The 3D "
                            "will appear automatically when ready.")
                                  .arg(mins).arg(rem, 2, 10, QLatin1Char('0'));
                }
                this->showRenderHint(
                        msg, this->m_remoteQueueStatus.isEmpty() ? RenderHintChip::OfferNone
                                                                 : RenderHintChip::OfferLocal);
            });
        }
        this->m_remoteSwitchProgressTimer->start();
        if (this->m_renderSessionId.isEmpty()) {
            // Will flip to page 1 in the reply handler once the session
            // is created; until then we keep showing Local so the user
            // sees the preview the existing pipeline already rendered.
            this->requestRemoteRenderSession();
        } else if (this->m_renderStack) {
            this->m_renderStack->setCurrentIndex(1);
            this->setEffectiveRenderMode(RenderMode::Remote);
            this->applyMomentToolGate();   // Isosurface Levels follows the render mode (#685)
            // The session is still warm on the backend (held by
            // RenderManager's TTL); if the WebSocket was torn down on
            // the previous Local switch, re-open it. Hands the user a
            // live image again without paying for EGL warm-up.
            if (this->m_remoteRenderWidget && !this->m_remoteRenderWidget->isLive()) {
                // The backend may have closed it meanwhile (idle, or its slot
                // given to a waiting request): a failure before Live is checked
                // and a new session made (onRemoteRenderConnectionStateChanged).
                this->m_remoteReconnectingKept = true;
                this->connectRemoteRenderWidgetWithTransport(this->m_renderSessionId);
            } else if (this->m_remoteSwitchInProgress) {
                // Already streaming: no connection is attempted, so no Live
                // signal will arrive to clear the guard — and the watchdog would
                // have aborted a perfectly good stream 300 s later.
                // Nothing to wait for, so end the switch here.
                this->m_remoteSwitchInProgress = false;
                this->m_remoteReplacement.ended();
                if (this->m_remoteSwitchProgressTimer)
                    this->m_remoteSwitchProgressTimer->stop();
                // The chip was just set to "Connecting to remote rendering…" above,
                // and no Live will come to take it away (issue #411).
                this->clearRenderHint();
                // Nor to send the camera with.
                if (std::exchange(this->m_carryCameraToRemote, false))
                    this->sendViewCameraToRemote();
                this->m_remoteViewIsUsers = true;
            }
        }
    } else {
        this->m_carryCameraToRemote = false;
        const bool fromRemote = std::exchange(this->m_remoteViewIsUsers, false);
        // Local now: no attempt to bring the remote stream back behind it.
        this->cancelRemoteReconnect();
        // A ray-traced view turned from the Remote one: the Local view takes its camera.
        const QJsonObject turned =
                this->m_rtView && this->m_rtFromRemote && this->m_renderStack
                        && this->m_renderStack->currentWidget() == this->m_rtView
                ? this->m_rtView->camera()
                : QJsonObject();
        this->showLocalRenderPage();
        this->setEffectiveRenderMode(RenderMode::Local);
        this->applyMomentToolGate();   // Isosurface Levels follows the render mode (#685)
        // The threshold is kept across the switch: the local pipeline takes
        // the field's value, which a remote session may have set (issue #82).
        if (this->m_initialThresholdApplied
            && this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0])
            this->applyThresholdToPipeline(ui->lineThreshold->value());
        // The switch above rebuilt the view without drawing it, and nothing else
        // draws the page that comes back: the last frame was from half way through,
        // the colour map's render of the plain cube at the mask's threshold, a
        // full box of noise until the mask switch rendered again (#1044).
        ui->vtkCube->renderWindow()->Render();
        this->applyDeferredPreviewWhenLocal();
        // The view carries on from where the backend's was (issue #1051).
        if (!turned.isEmpty())
            this->setLocalViewCamera(
                    visivo::remote::reframedCamera(
                            visivo::remote::resampledCamera(turned, {}, this->m_displaySampling),
                            this->raytracedViewShape(), this->m_cube3dShape),
                    /*userMove=*/true);
        else if (fromRemote)
            this->takeRemoteCameraToLocal();
        this->restoreRaytraced();   // as the user left it (issue #1064)
        // Going back to Local CANCELS a switch that was still negotiating —
        // BEFORE the disconnect below, which emits Disconnected synchronously
        // and whose handler clears this very flag, so anything gated on it
        // afterwards never ran. Says so itself rather than relying on a
        // signal: otherwise the guard stayed set and both banner buttons stayed
        // disabled, with no way to retry.
        if (this->m_remoteSwitchInProgress) {
            this->m_remoteSwitchInProgress = false;
            this->m_remoteReconnectingKept = false;
            this->m_remotePreparing = false;
            this->m_remoteReplacement.ended();   // a replacement the user gave up
            // Invalidate any create_session reply still in flight: it used to
            // reconnect and flip to Remote regardless, undoing the very
            // cancellation the user just asked for.
            ++this->m_remoteSwitchGeneration;
            // …and give up a place in the backend's queue (issue #4), or the
            // next free slot would be held for this view until it expires.
            this->cancelRemoteQueuePlace();
            if (this->m_remoteSwitchProgressTimer)
                this->m_remoteSwitchProgressTimer->stop();
            // The chip said how the switch was going ("Queued … 1 of 1",
            // "Loading cube into backend GPU memory…") and its ticker is
            // stopped.
        }
        // Local: the chip says what it says about this cube, or nothing. A "Remote
        // stopped" or a switch's progress left over from before is not true any more.
        this->m_renderHintProblem = false;
        // A stream that was live set the state to "Full resolution", which is true of
        // what the backend drew, not of what this window holds: with only the
        // preview here, the status bar and the chip must both say Preview.
        if (this->remoteCubeDisplayState == RemoteCubeDisplayState::FullResolution
            && !this->usingHighResCube)
            this->setRemoteCubeDisplayState(this->remoteHighResCubeWatcher.isRunning()
                                                    ? RemoteCubeDisplayState::LoadingFullResolution
                                                    : RemoteCubeDisplayState::Preview);
        this->refreshRenderHint();
        // For explicit Local clicks, disconnect the WebSocket so we stop
        // burning frames behind a hidden page. We KEEP the session alive
        // on the backend so a flip back to Remote is instant — the TTL
        // evicter in RenderManager (300 s idle) will reap it eventually.
        if (this->m_remoteRenderWidget && fromUserAction
            && requested == RenderMode::Local) {
            // The user's choice, not a failure: its Disconnected must not put
            // "click Switch to Remote to retry" in the banner.
            const QScopedValueRollback<bool> quiet(this->m_ignoreSyntheticDisconnect, true);
            this->m_remoteRenderWidget->disconnectFromSession();
        }
    }

    // Move the floating channel scrubber to whichever 3-D widget is now
    // visible. Without this it stays parented to ui->vtkCube (the
    // Local-mode QVTKOpenGLNativeWidget), which is hidden inside the
    // stack while we're in Remote mode — and the user loses access to
    // the cutting-plane channel slider.
    if (this->m_volumeColorbar)
        this->refreshVolumeColorbar();   // Linear: whose range the view is drawn over
    if (this->channelOverlay) {
        // The pane's host holds both pages of the render stack: the slider stays
        // on it in every mode (older paths may have left it on a page).
        QWidget *target = this->m_renderHost ? this->m_renderHost
                : (this->m_effectiveRenderMode == RenderMode::Remote)
                ? static_cast<QWidget *>(this->m_remoteRenderWidget)
                : static_cast<QWidget *>(ui->vtkCube);
        QWidget *current = this->channelOverlay->parentWidget();
        if (target && target != current) {
            if (current) {
                current->removeEventFilter(this->channelOverlay);
            }
            this->channelOverlay->setParent(target);
            target->installEventFilter(this->channelOverlay);
            this->channelOverlay->show();
            // Force a synthetic resize on the new parent so the overlay
            // re-positions to the bottom-edge of the visible widget. We
            // can't call repositionOverParent() directly — it's private
            // — but a resize event triggers exactly that codepath.
            QResizeEvent ev(target->size(), target->size());
            QApplication::sendEvent(target, &ev);
        }
    }

    this->updateRenderModeBadges();
}


void vtkWindowCube::hideEvent(QHideEvent *event)
{
    // A window taken off the screen by the program (Cmd+Q hides them all, no close event):
    // the layout as the user left it is saved now and final.
    if (!event->spontaneous() && !m_layoutFrozen) {
        this->saveLayoutSettings();
        m_layoutFrozen = true;
    }
    QMainWindow::hideEvent(event);
}

void vtkWindowCube::showEvent(QShowEvent *event)
{
    m_layoutFrozen = false;
    QMainWindow::showEvent(event);
}

void vtkWindowCube::closeEvent(QCloseEvent *event)
{
    // A movie of the run's outputs is alive: it is stopped first, and every window of it
    // closes together once nothing of it is going (one close, no window left behind).
    if (this->holdCloseForSeriesMovie()) {
        event->ignore();
        return;
    }
    // The panes as they are now (views and variables change without a layout pass): the next
    // window of the run, or the next launch, opens with them. The last save: tearing the
    // session down after this (rows dropped, panes emptied) must not replace it.
    m_layoutFrozen = false;
    this->saveLayoutSettings();
    m_layoutFrozen = true;
    // Stop any background timers / observers we own before tearing down the
    // VTK widgets, so we don't try to update destroyed objects on the way out.
    this->sliceAnimationTimer.stop();
    this->remove3dPickObserver();
    this->cancelMovieExport();   // its frames are drawn by the widgets about to go

    // Capture a thumbnail of the last view BEFORE the cube renderer is torn
    // down — the Data Hub's recents list shows it next to this dataset.
    if (!this->isBusy() && !this->m_closeWhenIdle && ui && ui->vtkCube) {
        ThumbnailCache::captureFromWidget(ui->vtkCube, this->filepath);
    }

    // Tear down the remote render session BEFORE the rest of the cleanup;
    // fire-and-forget so the close isn't blocked on a slow backend. We
    // pass through Local first so the widget disconnects cleanly even if
    // the DELETE never makes it.
    this->releaseRemoteRenderSession();

    if (this->isBusy()) {
        // Still loading or computing (a preview through a tunnel can take a
        // while): the window must not be destroyed under work that writes into
        // it, but the user asked to close it. It goes away now and the close
        // completes when the work ends. It used to stay on screen, already
        // disconnected from remote rendering, with nothing to say why.
        event->ignore();
        this->hide();
        // Nobody will see a PV diagram any more: stop it on the backend rather
        // than wait for it (the window closes as soon as it has stopped).
        if (this->m_pvLiveTimer)
            this->m_pvLiveTimer->stop();   // an edit still waiting to be sent
        if (this->pvController)
            this->pvController->cancel();
        // Nor a moment map: stopped on the backend, so the deferred close
        // does not wait twenty minutes for a map nobody will see.
        if (this->momentController)
            this->momentController->cancel();
        if (!this->m_closeWhenIdle) {   // the first deferred close connects the poll
            this->m_closeWhenIdle = true;
            // A linked view would keep driving it (new slice requests), and
            // keep it busy, while the user thinks it is gone.
            if (this->m_linkViews)
                this->setLinkViews(false);
            this->m_closeWhenIdleTimer.setInterval(250);
            QObject::connect(&this->m_closeWhenIdleTimer, &QTimer::timeout, this, [this]() {
                // Never under an open modal dialog: deleting the window would
                // delete a dialog that is still running its event loop.
                if (!this->isBusy() && !QApplication::activeModalWidget()) {
                    this->m_closeWhenIdleTimer.stop();
                    this->close();
                }
            });
        }
        this->m_closeWhenIdleTimer.start();
        return;
    }

    QMainWindow::closeEvent(event);
}










void vtkWindowCube::finalizePvInteraction()
{
    if (this->isBusyForPvInteraction()) {
        return;
    }
    if (this->m_lassoEditActive) {
        return;   // lasso 2-D edit consumes the right-click / double-click
    }

    if ((this->regionMode == RegionMode::Polygon || this->regionMode == RegionMode::Polyline)
        && this->regionDragging) {
        if (this->finalizePolygonRegion()) {
            this->active2dWin()->Render();
        }
        return;
    }

    if (!this->pvModeActive) {
        return;
    }

    const int *position = this->active2dWin()->GetInteractor()->GetEventPosition();
    if (this->pvEditing()) {
        // A finished path: double-click adds a vertex on it, right-click removes one.
        // (QVTK reports a double-click with repeat count 1.)
        if (position) {
            const bool doubleClick = this->active2dWin()->GetInteractor()->GetRepeatCount() > 0;
            this->editPvVertexAt(position[0], position[1], /*insert=*/doubleClick);
        }
        return;
    }
    if (position) {
        this->updatePvFromDisplayPosition(position[0], position[1]);
    }
    const auto samePoint = [](const std::array<double, 2> &a, const std::array<double, 2> &b) {
        return std::hypot(a[0] - b[0], a[1] - b[1]) < 0.25;
    };
    if (this->pvDragging && this->pvCursorValid
        && (this->pvPolylineVertices.empty()
            || !samePoint(this->pvPolylineVertices.back(), this->pvCurrentVoxel))) {
        this->pvPolylineVertices.push_back(this->pvCurrentVoxel);
    }

    std::vector<std::array<double, 2>> cleaned;
    cleaned.reserve(this->pvPolylineVertices.size());
    for (const auto &vertex : this->pvPolylineVertices) {
        if (cleaned.empty() || !samePoint(cleaned.back(), vertex)) {
            cleaned.push_back(vertex);
        }
    }
    this->pvPolylineVertices = std::move(cleaned);
    this->pvDragging = false;
    this->pvValid = this->pvPolylineVertices.size() >= 2;
    this->refreshPvOverlay();

    qDebug().noquote() << QStringLiteral("[pv] finalize vertices=%1 valid=%2")
                                  .arg(this->pvPolylineVertices.size())
                                  .arg(this->pvValid);

    if (!this->pvValid) {
        this->statusBar()->showMessage(u"Define at least two points for PV path."_s, 2500);
        this->active2dWin()->Render();
        return;
    }

    this->extractCurrentPvDiagram();
    this->refreshPvOverlay();   // the finished path shows its handles: it is editable now
    this->refreshToolHints();   // ... and the prompt over the pane says so
    this->statusBar()->showMessage(
            u"Path ready. Drag a vertex or the path (Shift: rotate), double-click it to add a "
            u"vertex, right-click a vertex to remove it — the diagram follows."_s, 8000);
    this->active2dWin()->Render();
    // DO NOT toggle off actionExtractPvDiagram here: the tool goes off when the diagram is up
    // (the PvController result handler, via its Gesture role), so that a failed extraction
    // leaves the path armed and editable, and the path is never dropped before the diagram
    // can take over the overlay's lifetime.
}





void vtkWindowCube::setPvModeActive(bool active)
{
    this->pvModeActive = active;
    // Edit path in a diagram arms the tool on THAT path; the tool armed any other way draws a new
    // one (#1028).
    const bool forEdit = this->m_pvArmForEdit;
    this->m_pvArmForEdit = false;
    const bool wasEditing = this->m_pvResumedEditing;
    if (!active)
        this->m_pvResumedEditing = false;
    this->syncPvEditButtons();   // the diagram's Edit path button follows
    if (!active) {
        this->pvDragging = false;
        this->m_pvEdit = PvEdit::None;
        // The PV just worked on is the selected one now: its path stays on the maps.
        if (wasEditing && !this->m_pvProductId.isEmpty() && this->pvDiagramWidget)
            this->selectPvRow(this->m_pvProductId);
        // A finished path whose diagram is still being computed is kept too: the
        // result is about to open a diagram for it, and that diagram must find
        // its path (to show and to resume editing).
        this->statusBar()->clearMessage();   // the "click to add points…" hint is over
        const bool pathAwaitingDiagram = this->pvValid && this->pvPolylineVertices.size() >= 2
                && this->pvController && this->pvController->isBusy();
        if (pathAwaitingDiagram) {
            this->setInteractorStyleImage();
            this->refreshPvOverlay();
            this->refreshToolHints();
            if (auto *w2d = this->active2dWidget()) w2d->setCursor(this->probeModeActive ? Qt::CrossCursor : Qt::ArrowCursor);
            if (this->active2dWin())
                this->active2dWin()->Render();
            return;
        }
        // Only clear the overlay if no PV Diagram window is currently open.
        // When a window IS open it continues to show the path; clearPv() is
        // called from the pvDiagramWidget::destroyed handler when the user
        // closes that window.
        if (!this->pvDiagramWidget) {
            this->clearPv();
            // A new path was abandoned: the PV whose row is still highlighted is current again.
            if (this->pvWidgetFor(m_sessionSelectedProduct))
                this->makePvCurrent(m_sessionSelectedProduct);
        }
        this->setInteractorStyleImage();
        this->refreshPvOverlay();   // not in progress any more: the path follows the selection
        this->refreshToolHints();
        if (auto *w2d = this->active2dWidget()) w2d->setCursor(this->probeModeActive ? Qt::CrossCursor : Qt::ArrowCursor);
        if (this->active2dWin()) {
            this->active2dWin()->Render();
        }
        return;
    }

    // No width prompt: the width is a control of the diagram itself, editable at
    // any time, and the last one used is kept.
    this->ensureSliceForTools();   // a moment pane becomes the slice to draw on
    // The tool that was armed before is off already: the pointer group turned it off first (#968).
    this->pvDragging = false;
    const bool pvComputing = this->pvController && this->pvController->isBusy();
    // Edit path (in a diagram) resumes editing THAT path, as does a path whose first diagram is
    // still on the way. The tool armed any other way starts a NEW path: the previous cut keeps
    // its diagram and its path, and disappears from the maps (#1028).
    const bool havePath = this->pvPolylineVertices.size() >= 2;
    const bool resume = havePath
            && (forEdit ? (this->pvDiagramWidget || pvComputing)
                        : (!this->pvDiagramWidget && pvComputing));
    if (resume) {
        this->pvValid = true;
        this->m_pvResumedEditing = true;
        this->statusBar()->showMessage(
                u"Editing the PV path: drag a vertex or the path (Shift: rotate). "
                u"New path… in the diagram starts over."_s, 6000);
    } else {
        if (this->pvDiagramWidget)
            this->detachCurrentPv();
        this->m_pvResumedEditing = false;
        this->pvValid = false;
        this->clearPv();
        this->statusBar()->showMessage(pvpath::drawingHint(0));
    }
    this->syncPvEditButtons();
    this->setInteractorStyleRegion();
    this->refreshPvOverlay();
    this->refreshToolHints();
    if (auto *w2d = this->active2dWidget()) w2d->setCursor(Qt::CrossCursor);
    if (auto *win = this->active2dWin())
        win->Render();
}


bool vtkWindowCube::updatePvFromDisplayPosition(int displayX, int displayY)
{
    std::array<double, 2> pixel{};
    if (!this->pvPixelFromDisplay(displayX, displayY, pixel))
        return false;
    this->pvCurrentVoxel = pixel;
    this->pvCursorValid = true;
    this->refreshPvOverlay();
    return true;
}




// ── Beam ellipse indicator ───────────────────────────────────────────────────

void vtkWindowCube::setIntensityUnit(const QString &unit, const QString &note)
{
    // A simulation volume in physical units shows the unit its factor is in
    // (issue #524); the header's own is kept for code units.
    const bool unitChanged = unit != m_codeBunit;
    // The unit the spectra on screen are in, for the rescale that follows a Show as change.
    m_spectrumUnitFrom = visivo::spectrumrow::writtenUnitOfAxisTitle(this->intensityAxisLabel());
    m_codeBunit = unit;
    m_brightnessUnit = visivo::units::columnUnitLabel(
            m_physicalUnits, visivo::units::valueColumn(), m_simulationVolume && m_showPhysical,
            unit);
    // A radio cube shown in another brightness unit (issue #582) says so.
    if (!m_simulationVolume && !this->brightnessChoice().isEmpty())
        m_brightnessUnit = this->brightnessChoice();
    // Read on screen (every label below is built from this): "JY/BEAM" reads Jy/beam.
    // m_codeBunit stays the header's own spelling, the one the backend matches.
    m_brightnessUnit = visivo::units::prettyUnit(m_brightnessUnit);
    m_intensityUnitNote = note;
    this->refreshSliceBarTitle();   // the bar's title carries the unit
    if (this->m_volumeColorbar)
        this->m_volumeColorbar->setTitle(this->volumeBarTitle());
    if (unitChanged && !m_simulationVolume)
        this->brightnessControl()->setFileUnit(m_codeBunit);
    this->refreshUnitAndBeamRows();
    this->refreshProbeSpectrumUnit();
    this->refreshValueUnits();
}

void vtkWindowCube::setIntensityUnitSource(const QString &source)
{
    // A field of a VBT file has no header to keep a unit for.
    m_intensityUnitSource = visivo::isFieldReference(this->filepath) ? QString() : source;
    this->refreshUnitAndBeamRows();
    this->refreshProbeSpectrumUnit();
}

void vtkWindowCube::refreshProbeSpectrumUnit()
{
    // The last probed curve and the live spectrum carry the unit the cube had when
    // they were read; a unit typed since must reach them too, or Keep (+)
    // without probing again saves a curve under the old unit. Spectra already
    // pinned are records and keep their label.
    const QString label = this->intensityAxisLabel();
    if (m_lastProbeYLabel.isEmpty() || m_lastProbeYLabel == label)
        return;
    m_lastProbeYLabel = label;
    if (m_spectrumLiveId.isEmpty() || !m_products1d.contains(m_spectrumLiveId))
        return;
    Spectrum1D &s = m_products1d[m_spectrumLiveId];
    s.yLabel = label;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product && m_slots[i].view.productId == m_spectrumLiveId
            && m_paneSpectra[i])
            m_paneSpectra[i]->setSpectrumAxisLabels(s.xLabel, s.yLabel);
    // The row groups by unit: the live curve may now belong to another plot.
    this->refreshSpectrumRowCurve(m_spectrumLiveId);
}

void vtkWindowCube::setBeamSource(const QString &source)
{
    // A field of a VBT file has no header to keep a beam for; the backend
    // reports "none" for it but refuses a typed one.
    m_beamSource = visivo::isFieldReference(this->filepath) ? QString() : source;
    this->refreshUnitAndBeamRows();
}

QString vtkWindowCube::intensityAxisLabel() const
{
    return visivo::beam::intensityAxisLabel(m_brightnessUnit, m_intensityUnitNote,
                                            m_intensityUnitSource);
}

void vtkWindowCube::refreshUnitAndBeamRows()
{
    if (m_unitValueLabel) {
        const QString shown = visivo::beam::unitDisplay(m_brightnessUnit, m_intensityUnitNote,
                                                        m_intensityUnitSource);
        InspectorPanel::applyValueStyle(m_unitValueLabel, shown);
        // The whole value in the tooltip: a narrow Inspector elides it.
        m_unitValueLabel->setToolTip(m_intensityUnitNote.isEmpty()
                                             ? shown
                                             : shown + u"\n"_s + m_intensityUnitNote);
    }
    if (m_unitControl)
        m_unitControl->setUnit(m_codeBunit, m_intensityUnitNote, m_intensityUnitSource);
    if (m_beamControl)
        m_beamControl->setBeam(m_beamMajorDeg, m_beamMinorDeg, m_beamPaDeg, m_beamSource);
}

void vtkWindowCube::setBeamInfo(double majorDeg, double minorDeg, double paDeg)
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

    // Convert beam size from degrees to pixels using CDELT1 (deg/pixel).
    // BMAJ/BMIN are the FULL width at half max; the ellipse is drawn at that
    // diameter (not semi-axis).
    const double cdelt = std::abs(this->remoteDatasetCdelt[0]);
    if (cdelt <= 0.0) return;
    const double majPx = majorDeg / cdelt;
    const double minPx = minorDeg / cdelt;

    // Build an ellipse from parametric points. 64 sides is smooth enough
    // at any zoom level.
    const int nSides = 64;
    const double paRad = paDeg * M_PI / 180.0;

    vtkNew<vtkPoints> points;
    points->SetNumberOfPoints(nSides);
    vtkNew<vtkCellArray> poly;
    poly->InsertNextCell(nSides);
    for (int i = 0; i < nSides; ++i) {
        const double theta = 2.0 * M_PI * i / nSides;
        // Ellipse in local frame (semi-axes = half FWHM)
        const double lx = (minPx / 2.0) * std::cos(theta);
        const double ly = (majPx / 2.0) * std::sin(theta);
        // Rotate by PA (north through east = CCW in image coords)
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

    if (!m_beamActor) {
        m_beamActor = vtkSmartPointer<vtkActor>::New();
    }
    m_beamActor->SetMapper(mapper);
    m_beamActor->GetProperty()->SetColor(1.0, 1.0, 1.0);
    m_beamActor->GetProperty()->SetOpacity(0.6);
    m_beamActor->GetProperty()->SetRepresentationToSurface();
    m_beamActor->GetProperty()->EdgeVisibilityOn();
    m_beamActor->GetProperty()->SetEdgeColor(1.0, 1.0, 1.0);

    // Position: bottom-left corner of the slice image, offset by the beam
    // radius so the ellipse sits just inside the data area.
    const double offsetX = majPx / 2.0 + 5.0;
    const double offsetY = majPx / 2.0 + 5.0;
    m_beamActor->SetPosition(offsetX, offsetY, 0.0);
    m_beamActor->VisibilityOn();

    // Add to the 2D slice renderer if not already added.
    auto *ren = this->active2dWin()
                        ? this->active2dWin()->GetRenderers()->GetFirstRenderer()
                        : nullptr;
    if (ren && !ren->HasViewProp(m_beamActor)) {
        ren->AddActor(m_beamActor);
    }
    if (this->active2dWin()) {
        this->active2dWin()->Render();
    }
}

// ─────────────────────────────────────────────────────────────────────────────


std::array<double, 4> vtkWindowCube::pvSkyMatrixOrHeader() const
{
    // The backend's pixel -> sky matrix after the first result, else the header's
    // CDELTs (normals and offsets live on the sky; pixels need not be square).
    std::array<double, 4> M = this->m_pvSkyMatrix;
    const double det = M[0] * M[3] - M[1] * M[2];
    if (!(std::abs(det) > 0.0) || !std::isfinite(det)) {
        double ax = std::abs(this->remoteDatasetCdelt[0]);
        double ay = std::abs(this->remoteDatasetCdelt[1]);
        if (!(ax > 0.0) || !(ay > 0.0) || !std::isfinite(ax) || !std::isfinite(ay))
            ax = ay = 1.0;
        M = { ax, 0.0, 0.0, ay };
    }
    return M;
}

void vtkWindowCube::refreshPvOverlay()
{
    // Drawn in world coordinates where cube pixel (x, y) sits at (x, y).
    // On screen while it is drawn or edited (or its first diagram computes), and then only while
    // its PV is selected in Session Data or shown by the active pane (#1028); a PV that is
    // neither leaves the maps clean unless it asked for "Show path on all maps".
    this->m_pvViewSignature = this->pvViewSignature();   // what is drawn from here on
    // Where it was drawn or last edited: the slice's own surface while the tool is on.
    if (this->pvModeActive)
        this->m_pvPathSurface = this->sliceSurfaceKey();
    // The slice wears the path in full where it was drawn; on another surface only a thin line,
    // and only when asked for.
    using visivo::slicetool::PathLook;
    const bool inProgress = this->pvPathInProgress();
    const bool diagramOpen = this->pvDiagramOpen();
    const bool selected = !m_pvProductId.isEmpty() && m_sessionSelectedProduct == m_pvProductId;
    const bool paneActive = !m_pvProductId.isEmpty() && this->activePanePvId() == m_pvProductId;
    const bool onAllMaps = this->pvPathOnAllMaps(m_pvProductId);
    const PathLook sliceLook = visivo::slicetool::pvPathLook(
            inProgress, diagramOpen, selected, paneActive,
            !this->m_pvPathSurface || *this->m_pvPathSurface == this->sliceSurfaceKey(), onAllMaps);
    // The legacy moment window is never where it was drawn.
    const PathLook momentLook = visivo::slicetool::pvPathLook(inProgress, diagramOpen, selected,
                                                              paneActive, false, onAllMaps);
    std::vector<std::array<double, 2>> control = this->pvPolylineVertices;
    // The hovering cursor extends the path only while it is being drawn.
    if (this->pvModeActive && this->pvDragging && this->pvCursorValid
        && (control.empty() || control.back() != this->pvCurrentVoxel)) {
        control.push_back(this->pvCurrentVoxel);
    }
    const auto path = this->m_pvSmooth ? pvpath::smoothed(control, pvpath::kSmoothSamplesPerSegment) : control;
    const bool editing = this->pvEditing();

    const auto updateLine = [&](PathLook look, vtkImageData *imageData, vtkPoints *points,
                                vtkCellArray *cells,
                                vtkPolyData *polyData, vtkActor *actor, vtkPoints *upperPoints,
                                vtkCellArray *upperCells, vtkPolyData *upperData,
                                vtkActor *upperActor, vtkPoints *lowerPoints,
                                vtkCellArray *lowerCells, vtkPolyData *lowerData,
                                vtkActor *lowerActor) {
        if (!imageData || look == PathLook::Hidden || path.size() < 2) {
            actor->VisibilityOff();
            upperActor->VisibilityOff();
            lowerActor->VisibilityOff();
            return;
        }
        points->Reset();
        cells->Reset();
        cells->InsertNextCell(static_cast<vtkIdType>(path.size()));
        for (vtkIdType i = 0; i < static_cast<vtkIdType>(path.size()); ++i) {
            points->InsertNextPoint(path[std::size_t(i)][0], path[std::size_t(i)][1], 0.0);
            cells->InsertCellPoint(i);
        }
        points->Modified();
        polyData->Modified();
        actor->VisibilityOn();

        if (this->pvWidthPixels <= 1 || look != PathLook::Full) {
            upperActor->VisibilityOff();
            lowerActor->VisibilityOff();
            return;
        }
        // The two edges of the band the cut averages over, in the backend's
        // convention (pvpath::bandEdges): normals and spacing on the sky.
        const pvpath::Band band = pvpath::bandEdges(path, this->pvWidthPixels,
                                                    this->pvSkyMatrixOrHeader());
        if (band.upper.size() != path.size()) {
            upperActor->VisibilityOff();
            lowerActor->VisibilityOff();
            return;
        }
        upperPoints->Reset();
        upperCells->Reset();
        lowerPoints->Reset();
        lowerCells->Reset();
        upperCells->InsertNextCell(static_cast<vtkIdType>(path.size()));
        lowerCells->InsertNextCell(static_cast<vtkIdType>(path.size()));
        for (std::size_t i = 0; i < path.size(); ++i) {
            upperPoints->InsertNextPoint(band.upper[i][0], band.upper[i][1], 0.0);
            lowerPoints->InsertNextPoint(band.lower[i][0], band.lower[i][1], 0.0);
            upperCells->InsertCellPoint(static_cast<vtkIdType>(i));
            lowerCells->InsertCellPoint(static_cast<vtkIdType>(i));
        }
        upperPoints->Modified();
        lowerPoints->Modified();
        upperData->Modified();
        lowerData->Modified();
        upperActor->VisibilityOn();
        lowerActor->VisibilityOn();
    };

    updateLine(sliceLook,
               vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0)),
               this->slicePvPoints, this->slicePvCells, this->slicePvData, this->slicePvActor,
               this->slicePvUpperPoints, this->slicePvUpperCells, this->slicePvUpperData,
               this->slicePvUpperActor, this->slicePvLowerPoints, this->slicePvLowerCells,
               this->slicePvLowerData, this->slicePvLowerActor);
    updateLine(momentLook,
               vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0)),
               this->momentPvPoints, this->momentPvCells, this->momentPvData, this->momentPvActor,
               this->momentPvUpperPoints, this->momentPvUpperCells, this->momentPvUpperData,
               this->momentPvUpperActor, this->momentPvLowerPoints, this->momentPvLowerCells,
               this->momentPvLowerData, this->momentPvLowerActor);

    // Handles on the control vertices while the path can be edited.
    this->slicePvHandlePoints->Reset();
    this->slicePvHandleCells->Reset();
    if (editing) {
        for (const auto &v : this->pvPolylineVertices) {
            const vtkIdType id = this->slicePvHandlePoints->InsertNextPoint(v[0], v[1], 0.0);
            this->slicePvHandleCells->InsertNextCell(1, &id);
        }
    }
    this->slicePvHandlePoints->Modified();
    this->slicePvHandleData->Modified();
    this->slicePvHandleActor->SetVisibility(editing && sliceLook == PathLook::Full);
    // The vertices numbered, while the path is on view (editing or not): the
    // numbers are how the path is followed against the diagram's offset axis.
    this->refreshPvVertexLabels(this->pvPolylineVertices,
                                sliceLook == PathLook::Full && !this->pvPolylineVertices.empty());

    // The same path on the map panes of this field (channels, moments): the cut
    // is seen against every view of the data, as in kpvslice.
    // The COMMITTED path (no hover segment): the panes follow edits, not every
    // mouse move, which would re-render each of them for nothing.
    this->refreshPaneOverlayPaths();

    // The Delete key is bound to an action the gate enables, and a disabled
    // action drops the key: the gate has to follow the path as it is drawn and
    // deleted. Set before the call, so a refresh the gate itself causes stops here.
    const bool deletable = this->pvPathDeletable();
    if (deletable != this->m_pvDeletableShown) {
        this->m_pvDeletableShown = deletable;
        this->applyMomentToolGate();
    }
}

void vtkWindowCube::clearPv()
{
    this->pvValid = false;
    this->pvCursorValid = false;
    this->pvPolylineVertices.clear();
    this->slicePvActor->VisibilityOff();
    this->slicePvUpperActor->VisibilityOff();
    this->slicePvLowerActor->VisibilityOff();
    this->slicePvHandleActor->VisibilityOff();
    this->refreshPvVertexLabels({}, false);
    this->m_pvPathSurface.reset();
    this->refreshPaneOverlayPaths();
    this->m_pvEdit = PvEdit::None;
    this->momentPvActor->VisibilityOff();
    this->momentPvUpperActor->VisibilityOff();
    this->momentPvLowerActor->VisibilityOff();
}



// ─────────────────────────────────────────────────────────────────────────────
// FITS exports (sub-cube crop + moment map)
// ─────────────────────────────────────────────────────────────────────────────
//
// Both flows are non-blocking: the synchronous BackendClient call runs in a
// QtConcurrent::run task, with a QFutureWatcher posting back to the UI
// thread. A QPointer<vtkWindowCube> guards the result handler so the user
// can close the cube window while the FITS is being written without the
// callback dereferencing a dead this.

namespace {
/// The parameter window shared by the two tools that act on a 3-D box:
/// Export Sub-Cube as FITS and Mask 3-D Region.
///
/// It behaves like every other tool dialog and for the same reasons: the window
/// STAYS OPEN across the run, its action button starts the work instead of
/// closing it, and the caller puts a window-modal progress sheet on THIS window
/// so the work is reported where it was asked for. It also carries the tool's
/// one extra parameter (the export basename, the mask mode), because the two
/// tools used to ask for it in a SECOND modal prompt after this one closed, and
/// a tool that interrogates you twice before starting is not a settings window.
///
/// The two tools also used to share this dialog verbatim, so Mask 3-D Region
/// opened a window titled "Export Sub-Cube as FITS" that described exporting.
/// Title, hint and action verb are per-tool now.
///
/// No Q_OBJECT: everything is wired with lambdas, so the class can live here
/// next to its only two users instead of in a header of its own.
class CubeBoxToolDialog : public QDialog
{
public:
    CubeBoxToolDialog(QWidget *parent, const QString &title, const QString &hint,
                      const QString &actionText,
                      int fullWidth, int fullHeight, int fullDepth,
                      int defaultX0, int defaultX1, int defaultY0, int defaultY1,
                      int defaultZ0, int defaultZ1,
                      const QString &extraLabel, QWidget *extraWidget, bool zIsChannels = true)
        : QDialog(parent), m_zBase(zIsChannels ? 1 : 0)
    {
        using namespace Qt::StringLiterals;
        setWindowTitle(title);
        setAttribute(Qt::WA_DeleteOnClose);
        setStyleSheet(ToolDialogStyle::inputCss());

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(16, 14, 16, 14);
        root->setSpacing(10);
        root->addWidget(ToolDialogStyle::makeBreadcrumb(this, title));

        auto *hintLabel = new QLabel(hint, this);
        hintLabel->setStyleSheet(ToolDialogStyle::helperCss());
        hintLabel->setWordWrap(true);
        root->addWidget(hintLabel);

        auto *form = new QFormLayout();
        form->setHorizontalSpacing(12);
        form->setVerticalSpacing(6);

        auto makeSpin = [this](int lo, int hi, int val) {
            auto *sb = new QSpinBox(this);
            sb->setRange(lo, hi);
            sb->setValue(std::clamp(val, lo, hi));
            sb->setAlignment(Qt::AlignRight);
            return sb;
        };
        const int xMax = std::max(0, fullWidth  - 1);
        const int yMax = std::max(0, fullHeight - 1);
        const int zMax = std::max(0, fullDepth  - 1);
        m_spX0 = makeSpin(0, xMax, defaultX0);
        m_spX1 = makeSpin(0, xMax, defaultX1);
        m_spY0 = makeSpin(0, yMax, defaultY0);
        m_spY1 = makeSpin(0, yMax, defaultY1);
        // Channels from 1, as on the channel bar; bounds() stays 0-based. A
        // third axis that is not a spectrum (a simulation volume) counts
        // from 0, like X and Y.
        m_spZ0 = makeSpin(m_zBase, zMax + m_zBase, defaultZ0 + m_zBase);
        m_spZ1 = makeSpin(m_zBase, zMax + m_zBase, defaultZ1 + m_zBase);
        auto makeRow = [this](QSpinBox *lo, QSpinBox *hi) {
            auto *w = new QWidget(this);
            auto *h = new QHBoxLayout(w);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(8);
            h->addWidget(lo, 1);
            h->addWidget(new QLabel(u"→"_s, w));
            h->addWidget(hi, 1);
            return w;
        };
        form->addRow(u"X (columns)"_s,  makeRow(m_spX0, m_spX1));
        form->addRow(u"Y (rows)"_s,     makeRow(m_spY0, m_spY1));
        form->addRow(zIsChannels ? u"Z (channels)"_s : u"Z"_s, makeRow(m_spZ0, m_spZ1));
        if (extraWidget) {
            extraWidget->setParent(this);
            form->addRow(extraLabel, extraWidget);
        }
        root->addLayout(form);

        // The run strip takes the action button's place while the run shows.
        auto *btnRow = new QHBoxLayout();
        btnRow->addStretch();
        auto *closeBtn = VisivoTheme::makeSecondaryButton(u"Close"_s, this);
        m_actionBtn = VisivoTheme::makePrimaryButton(actionText, this);
        m_actionBtn->setDefault(true);
        btnRow->addWidget(closeBtn);
        btnRow->addWidget(m_actionBtn);
        m_strip = new ToolRunStrip(this);
        m_strip->replaceWhileShown(m_actionBtn);
        root->addWidget(m_strip);
        root->addLayout(btnRow);
        QObject::connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    }

    /// Inclusive 0-indexed bounds, normalised so the user may type them in any
    /// order: {x0, x1, y0, y1, z0, z1}. (The channel boxes show z + 1.)
    std::array<int, 6> bounds() const
    {
        return { std::min(m_spX0->value(), m_spX1->value()),
                 std::max(m_spX0->value(), m_spX1->value()),
                 std::min(m_spY0->value(), m_spY1->value()),
                 std::max(m_spY0->value(), m_spY1->value()),
                 std::min(m_spZ0->value(), m_spZ1->value()) - m_zBase,
                 std::max(m_spZ0->value(), m_spZ1->value()) - m_zBase };
    }

    /// Runs @p onRun with this dialog as the owner of the run.
    void onAction(const std::function<void()> &handler)
    {
        QObject::connect(m_actionBtn, &QPushButton::clicked, this, handler);
    }

    /// Call @p handler whenever any of the six bounds changes, and once now.
    ///
    /// Typing six numbers and hoping is not a way to choose a sub-cube: the
    /// caller uses this to draw the box being described, live, inside the
    /// volume (user request). Every keystroke, not on editingFinished — the
    /// point is to see the box move while deciding.
    void onBoundsChanged(const std::function<void(const std::array<int, 6> &)> &handler)
    {
        for (QSpinBox *sb : { m_spX0, m_spX1, m_spY0, m_spY1, m_spZ0, m_spZ1 }) {
            QObject::connect(sb, &QSpinBox::valueChanged, this,
                             [this, handler]() { handler(bounds()); });
        }
        handler(bounds());
    }

    /// Grey the action button for the length of a run (its strip says what is going on).
    void setBusy(bool busy) { if (m_actionBtn) m_actionBtn->setEnabled(!busy); }
    /// Show the window's @p run here, in the action button's place while it runs.
    void attachRun(ToolRun *run) { m_strip->attach(run); }

private:
    QSpinBox *m_spX0{ nullptr };
    QSpinBox *m_spX1{ nullptr };
    QSpinBox *m_spY0{ nullptr };
    QSpinBox *m_spY1{ nullptr };
    QSpinBox *m_spZ0{ nullptr };
    QSpinBox *m_spZ1{ nullptr };
    QPushButton *m_actionBtn{ nullptr };
    ToolRunStrip *m_strip{ nullptr };
    int m_zBase{ 1 };   ///< what the Z boxes show for plane 0: channel 1, or 0
};
void previewBoxWhileEditing(vtkWindowCube *window, CubeBoxToolDialog *dialog)
{
    using namespace Qt::StringLiterals;
    if (!window || !dialog)
        return;
    // The same amber overlay Estimate Noise uses to show its sampling region: a
    // rectangle on the 2-D slice and a translucent box inside the volume. It was
    // already there, tied to one tool; the two tools that crop or mask a 3-D box
    // are exactly the ones that need it, because their parameters are six
    // numbers with no other picture of what they select (user request).
    QPointer<vtkWindowCube> self(window);
    QPointer<CubeBoxToolDialog> owner(dialog);
    dialog->onBoundsChanged([self, owner](const std::array<int, 6> &b) {
        if (!self)
            return;
        self->claimRegionPreview(owner);   // the box on screen is this window's
        self->setNoiseRegionPreview(b[0], b[1], b[2], b[3], b[4], b[5]);
    });
    // Cleared when the window goes, not when the run ends: the box describes
    // what the window is set to, and the window outlives the run now.
    QObject::connect(dialog, &QObject::destroyed, window, [self, dialog]() {
        if (self)
            self->clearRegionPreviewIfOwner(dialog);
    });
}
} // namespace

std::array<int, 4> vtkWindowCube::currentRegionBounds2D() const
{
    const int maxX = std::max(0, this->remoteDatasetWidth - 1);
    const int maxY = std::max(0, this->remoteDatasetHeight - 1);
    if (const auto box = this->selectedRegionPixelBox())
        return *box;
    return { 0, maxX, 0, maxY };
}

void vtkWindowCube::exportSubCubeAsFits()
{
    // Pre-fill bounds from the selected region's bounding box, or the full
    // extent with none selected.
    int defX0 = 0, defX1 = std::max(0, this->remoteDatasetWidth  - 1);
    int defY0 = 0, defY1 = std::max(0, this->remoteDatasetHeight - 1);
    int defZ0 = 0, defZ1 = std::max(0, this->remoteDatasetDepth  - 1);
    if (const auto box = this->selectedRegionPixelBox()) {
        defX0 = (*box)[0];
        defX1 = (*box)[1];
        defY0 = (*box)[2];
        defY1 = (*box)[3];
    }

    // One window with every parameter in it, kept open across the run. The
    // basename used to be a SECOND modal prompt after the bounds dialog closed.
    const QFileInfo srcInfo(visivo::datasetExportStem(this->filepath));
    auto *nameEdit = new QLineEdit();
    nameEdit->setPlaceholderText(u"leave empty to let the backend name it"_s);
    nameEdit->setText(u"%1_subcube_x%2-%3_y%4-%5_z%6-%7.fits"_s
                              .arg(srcInfo.completeBaseName())
                              .arg(defX0).arg(defX1).arg(defY0).arg(defY1)
                              .arg(defZ0 + 1).arg(defZ1 + 1));   // channels as shown in the Z boxes
    // One window per tool, re-raised rather than duplicated: a second window
    // could start a second run while the first was still going, and disabling
    // one window's button does nothing for the other.
    if (m_subCubeDialog) {
        m_subCubeDialog->show();
        m_subCubeDialog->raise();
        m_subCubeDialog->activateWindow();
        return;
    }
    auto *dlg = new CubeBoxToolDialog(
            this, u"Export Sub-Cube as FITS"_s,
            u"Crop the current cube to a spatial + spectral ROI and save it as a "
            u"standalone FITS in the Workspace Exports. WCS is preserved (CRPIX "
            u"shifted) so the coordinates of every pixel match the source. An "
            u"existing name gets a _1, _2 suffix."_s,
            u"Export"_s,
            this->remoteDatasetWidth, this->remoteDatasetHeight, this->remoteDatasetDepth,
            defX0, defX1, defY0, defY1, defZ0, defZ1,
            u"Save as"_s, nameEdit, !CubeToolGate::isSpatialAxisType(this->remoteDatasetCtype[2]));
    m_subCubeDialog = dlg;
    previewBoxWhileEditing(this, dlg);

    QPointer<vtkWindowCube> self(this);
    dlg->onAction([this, self, dlg, nameEdit]() {
        // The flag lives on the WINDOW, not in the dialog, so closing and
        // reopening the dialog mid-run cannot start a second export.
        if (!self || m_subCubeBusy) return;
        m_subCubeBusy = true;
        const auto b = dlg->bounds();
        const QString basename  = nameEdit->text();
        const QString url       = this->remoteBackendUrl;
        const QString token     = this->remoteBackendToken;
        const QString sessionId = this->remoteSessionId;
        const QString datasetId = this->remoteDatasetId;
        const QString displayUnit = this->brightnessDisplayUnit();   // written as shown (#582)

        this->statusBar()->showMessage(u"Exporting sub-cube to workspace…"_s, 0);
        dlg->setBusy(true);
        QPointer<CubeBoxToolDialog> dlgPtr(dlg);
        // One synchronous request: Cancel stops waiting and frees the tool; the cube the
        // backend still writes is released when its answer arrives.
        ToolRun *run = this->toolRun(m_subCubeRun);
        dlg->attachRun(run);
        ToolRun::Options runOptions;
        runOptions.onCancel = [self, dlgPtr]() {
            if (dlgPtr) dlgPtr->setBusy(false);
            if (self) {
                self->m_subCubeBusy = false;
                self->statusBar()->clearMessage();
            }
        };
        const quint64 runId = run->begin(u"Exporting the sub-cube"_s, runOptions);
        QPointer<ToolRun> runGuard(run);

        auto *watcher = new QFutureWatcher<BackendSaveSubregionResult>(qApp);
        QObject::connect(watcher, &QFutureWatcher<BackendSaveSubregionResult>::finished, watcher,
                         [self, watcher, runGuard, runId, dlgPtr, url, token, sessionId]() mutable {
                             const auto r = watcher->result();
                             watcher->deleteLater();
                             // The user stopped waiting (Cancel): the cube the backend wrote
                             // has no owner.
                             if (self && runGuard && !runGuard->owns(runId)) {
                                 if (r.valid)
                                     visivo::closeDatasetInBackground(url, token, sessionId,
                                                                      r.newDatasetId);
                                 return;
                             }
                             if (dlgPtr) dlgPtr->setBusy(false);
                             if (self) self->m_subCubeBusy = false;
                             if (!self) {
                             // The window closed while the export ran: the dataset the
                             // backend registered for it has no owner (#683).
                             visivo::closeDatasetInBackground(url, token, sessionId,
                                                              r.newDatasetId);
                             return;
                         }
                             self->statusBar()->clearMessage();
                             runGuard->finish(runId, r.valid ? ToolRun::End::Done
                                                             : ToolRun::End::Failed);
                             if (!r.valid) {
                                 QMessageBox::warning(dlgPtr ? static_cast<QWidget *>(dlgPtr)
                                                             : static_cast<QWidget *>(self),
                                         u"Export Sub-Cube"_s,
                                         u"Sub-cube export failed:\n\n%1"_s.arg(r.error));
                                 return;
                             }
                             emit self->workspaceExportsChanged();
                             // A row of Session Data, which owns the dataset and opens the file.
                             const QString rowId = self->recordResultCube(
                                     u"subcube"_s, u"Sub-cube: %1"_s.arg(r.workspaceFilename),
                                     r.outputPath, r.newDatasetId,
                                     { { u"Shape"_s, u"%1 × %2 × %3 (W×H×D)"_s.arg(r.width)
                                                             .arg(r.height).arg(r.depth) } });
                             self->announceResultCube(
                                     u"Sub-cube saved in Workspace Exports as %1 (%2 × %3 × %4)."_s
                                             .arg(r.workspaceFilename).arg(r.width).arg(r.height)
                                             .arg(r.depth),
                                     rowId);
                         });
        watcher->setFuture(QtConcurrent::run(
                [url, token, sessionId, datasetId, b, basename, displayUnit]() {
                    BackendClient c(url, token);
                    c.setSessionId(sessionId);
                    return c.saveCubeSubregion(datasetId, b[0], b[1], b[2], b[3], b[4], b[5],
                                               basename, displayUnit);
                }));
    });
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void vtkWindowCube::showRefineBoxDialog()
{
    // The box to refine (issue #321): a drawn region's bounding box on the
    // sky, else the middle half of the cube; along the third axis the middle
    // half too. The amber box shows it in the volume while it is edited.
    qDebug().noquote() << u"[lod] Refine Selected Box dialog"_s;
    if (m_refineBoxDialog) {
        m_refineBoxDialog->show();
        m_refineBoxDialog->raise();
        m_refineBoxDialog->activateWindow();
        return;
    }
    const auto middleHalf = [](int n) {
        return std::array<int, 2>{ std::max(0, n / 4), std::max(0, (3 * n) / 4 - 1) };
    };
    const auto mx = middleHalf(this->remoteDatasetWidth);
    const auto my = middleHalf(this->remoteDatasetHeight);
    const auto mz = middleHalf(this->remoteDatasetDepth);
    int defX0 = mx[0], defX1 = mx[1], defY0 = my[0], defY1 = my[1];
    if (const auto box = this->selectedRegionPixelBox()) {
        defX0 = (*box)[0];
        defX1 = (*box)[1];
        defY0 = (*box)[2];
        defY1 = (*box)[3];
    }
    auto *dlg = new CubeBoxToolDialog(
            this, u"Refine Selected Box"_s,
            u"Show this box of the cube at a finer level over the 3-D preview. It is read from "
            u"the backend at the finest level the detail budget allows (Settings \u25b8 General "
            u"\u25b8 Large Cubes); a box larger than the budget is refined around its centre. "
            u"Loading full resolution, a region, MIP or MinIP, the isosurface or the backend's "
            u"rendering go back to the plain preview."_s,
            u"Refine"_s,
            this->remoteDatasetWidth, this->remoteDatasetHeight, this->remoteDatasetDepth,
            defX0, defX1, defY0, defY1, mz[0], mz[1],
            QString(), nullptr, !CubeToolGate::isSpatialAxisType(this->remoteDatasetCtype[2]));
    m_refineBoxDialog = dlg;
    previewBoxWhileEditing(this, dlg);
    QPointer<vtkWindowCube> self(this);
    dlg->onAction([self, dlg]() {
        if (self)
            self->refineBox(dlg->bounds());
    });
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void vtkWindowCube::refineAmrBox()
{
    // The box to refine (issue #550): a drawn region's bounding box on the sky,
    // else the middle half; along the third axis the middle half. The amber box
    // shows it in the volume while it is edited, as for the other box tools.
    if (!m_amr)
        return;
    if (m_refineAmrDialog) {
        m_refineAmrDialog->show();
        m_refineAmrDialog->raise();
        m_refineAmrDialog->activateWindow();
        return;
    }
    const auto middleHalf = [](int n) {
        return std::array<int, 2>{ std::max(0, n / 4), std::max(0, (3 * n) / 4 - 1) };
    };
    const auto mx = middleHalf(this->remoteDatasetWidth);
    const auto my = middleHalf(this->remoteDatasetHeight);
    const auto mz = middleHalf(this->remoteDatasetDepth);
    int defX0 = mx[0], defX1 = mx[1], defY0 = my[0], defY1 = my[1];
    // The drawn region is in the slice's own pixels: x and y only for a z slice.
    if (const auto box = this->selectedRegionPixelBox(); box && this->sliceAlongZ()) {
        defX0 = (*box)[0];
        defX1 = (*box)[1];
        defY0 = (*box)[2];
        defY1 = (*box)[3];
    }
    auto *dlg = new CubeBoxToolDialog(
            this, u"Refine a Box of the AMR Mesh"_s,
            u"Resample this box from the AMR output at the finest level the mesh holds inside it "
            u"(the plan, with the level and the memory, is shown before anything runs). The "
            u"result opens in a new window; this one stays as it is, so the two can be compared."_s,
            u"Refine"_s,
            this->remoteDatasetWidth, this->remoteDatasetHeight, this->remoteDatasetDepth,
            defX0, defX1, defY0, defY1, mz[0], mz[1],
            QString(), nullptr, /*zIsChannels=*/false);
    m_refineAmrDialog = dlg;
    dlg->attachRun(this->toolRun(m_refineAmrRun));
    previewBoxWhileEditing(this, dlg);
    QPointer<vtkWindowCube> self(this);
    QPointer<CubeBoxToolDialog> dlgPtr(dlg);
    dlg->onAction([self, dlgPtr]() {
        if (!self || !dlgPtr)
            return;
        self->runAmrRefine(dlgPtr->bounds(), dlgPtr.data(), [dlgPtr](bool busy) {
            if (dlgPtr)
                dlgPtr->setBusy(busy);
        });
    });
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void vtkWindowCube::maskCubeRegion3d()
{
    // Default box from a drawn region (AABB) or the full extent — same seeding as
    // the sub-cube export.
    int defX0 = 0, defX1 = std::max(0, this->remoteDatasetWidth  - 1);
    int defY0 = 0, defY1 = std::max(0, this->remoteDatasetHeight - 1);
    int defZ0 = 0, defZ1 = std::max(0, this->remoteDatasetDepth  - 1);
    if (const auto box = this->selectedRegionPixelBox()) {
        defX0 = (*box)[0];
        defX1 = (*box)[1];
        defY0 = (*box)[2];
        defY1 = (*box)[3];
    }

    // One window, with the mask mode in it. This tool used to borrow the
    // Export Sub-Cube dialog verbatim — so it opened a window titled "Export
    // Sub-Cube as FITS" that described exporting — and then asked for the mode
    // in a second modal prompt once that had closed.
    auto *modeCombo = new QComboBox();
    modeCombo->addItem(u"Isolate box (blank everything OUTSIDE)"_s, u"blank_outside"_s);
    modeCombo->addItem(u"Remove box (blank everything INSIDE)"_s,   u"blank_inside"_s);
    if (m_maskRegionDialog) {
        m_maskRegionDialog->show();
        m_maskRegionDialog->raise();
        m_maskRegionDialog->activateWindow();
        return;
    }
    auto *dlg = new CubeBoxToolDialog(
            this, u"Mask 3-D Region"_s,
            u"Blank the voxels inside or outside a 3-D box, keeping the cube's full "
            u"dimensions and WCS. The masked cube is saved to the Workspace Exports "
            u"and registered in this session, so you can moment-map or profile just "
            u"the selection."_s,
            u"Mask"_s,
            this->remoteDatasetWidth, this->remoteDatasetHeight, this->remoteDatasetDepth,
            defX0, defX1, defY0, defY1, defZ0, defZ1,
            u"Mode"_s, modeCombo, !CubeToolGate::isSpatialAxisType(this->remoteDatasetCtype[2]));
    m_maskRegionDialog = dlg;
    previewBoxWhileEditing(this, dlg);

    QPointer<vtkWindowCube> self(this);
    dlg->onAction([this, self, dlg, modeCombo]() {
        // As above: no concurrent masks, whatever happens to the window. The
        // shared 3-D preview and the status line belong to one run at a time.
        if (!self || m_maskRegionBusy) return;
        m_maskRegionBusy = true;
        if (m_actMaskRegion) m_actMaskRegion->setEnabled(false);
        const auto b = dlg->bounds();
        const QString mode = modeCombo->currentData().toString();

        // The box is already on screen from the live preview below; it stays up
        // through the compute and is cleared when the window closes.

        const QString url       = this->remoteBackendUrl;
        const QString token     = this->remoteBackendToken;
        const QString sessionId = this->remoteSessionId;
        const QString datasetId = this->remoteDatasetId;
        this->statusBar()->showMessage(u"Masking cube region…"_s, 0);
        dlg->setBusy(true);
        QPointer<CubeBoxToolDialog> dlgPtr(dlg);
        // One synchronous request: Cancel stops waiting and frees the tool; the cube the
        // backend still writes is released when its answer arrives.
        ToolRun *run = this->toolRun(m_maskRegionRun);
        dlg->attachRun(run);
        ToolRun::Options runOptions;
        runOptions.onCancel = [self, dlgPtr]() {
            if (dlgPtr) dlgPtr->setBusy(false);
            if (self) {
                self->m_maskRegionBusy = false;
                if (self->m_actMaskRegion)
                    self->m_actMaskRegion->setEnabled(true);
                self->statusBar()->clearMessage();
                self->clearNoiseRegionPreview();
            }
        };
        const quint64 runId = run->begin(u"Masking the region"_s, runOptions);
        QPointer<ToolRun> runGuard(run);

        auto *watcher = new QFutureWatcher<BackendSaveSubregionResult>(qApp);
        QObject::connect(watcher, &QFutureWatcher<BackendSaveSubregionResult>::finished, watcher,
                         [self, watcher, runGuard, runId, dlgPtr, url, token, sessionId, mode]() mutable {
                             const auto r = watcher->result();
                             watcher->deleteLater();
                             if (self && runGuard && !runGuard->owns(runId)) {
                                 if (r.valid)
                                     visivo::closeDatasetInBackground(url, token, sessionId,
                                                                      r.newDatasetId);
                                 return;   // the user stopped waiting (Cancel)
                             }
                             if (dlgPtr) dlgPtr->setBusy(false);
                             if (self) {
                                 self->m_maskRegionBusy = false;
                                 if (self->m_actMaskRegion)
                                     self->m_actMaskRegion->setEnabled(true);
                             }
                             if (!self) {
                             // The window closed while the export ran: the dataset the
                             // backend registered for it has no owner (#683).
                             visivo::closeDatasetInBackground(url, token, sessionId,
                                                              r.newDatasetId);
                             return;
                         }
                             self->statusBar()->clearMessage();
                             self->clearNoiseRegionPreview();
                             runGuard->finish(runId, r.valid ? ToolRun::End::Done
                                                             : ToolRun::End::Failed);
                             QWidget *owner = dlgPtr ? static_cast<QWidget *>(dlgPtr)
                                                     : static_cast<QWidget *>(self);
                             if (!r.valid) {
                                 QMessageBox::warning(owner, u"Mask 3-D Region"_s,
                                         u"Masking failed:\n\n%1"_s.arg(r.error));
                                 return;
                             }
                             emit self->workspaceExportsChanged();
                             const QString rowId = self->recordResultCube(
                                     u"cubemask"_s, u"Masked cube: %1"_s.arg(r.workspaceFilename),
                                     r.outputPath, r.newDatasetId,
                                     { { u"Mode"_s, mode },
                                       { u"Shape"_s, u"%1 × %2 × %3 (W×H×D)"_s.arg(r.width)
                                                             .arg(r.height).arg(r.depth) } });
                             self->announceResultCube(
                                     u"Masked cube saved in Workspace Exports as %1 (%2 × %3 × %4)."_s
                                             .arg(r.workspaceFilename).arg(r.width).arg(r.height)
                                             .arg(r.depth),
                                     rowId);
                         });
        watcher->setFuture(QtConcurrent::run(
                [url, token, sessionId, datasetId, b, mode]() {
                    BackendClient c(url, token);
                    c.setSessionId(sessionId);
                    return c.maskCubeRegion(datasetId, b[0], b[1], b[2], b[3], b[4], b[5], mode);
                }));
    });
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void vtkWindowCube::exportCurrentChannelAs2dFits()
{
    if (this->remoteDatasetDepth <= 0) {
        QMessageBox::warning(this, u"Export Channel"_s,
                u"This dataset has no spectral axis to extract a channel from."_s);
        return;
    }

    // The plane shown: along the slice's own axis on a simulation volume
    // (issue #524), with the values in the units on screen.
    const visivo::simvol::SliceAxis axis = this->m_sliceAxis;
    const int planes = visivo::simvol::planeCount(axis, this->remoteDatasetWidth,
                                                  this->remoteDatasetHeight,
                                                  this->remoteDatasetDepth);
    const int channel = std::clamp(ui->sliderSlice->value() - 1, 0, std::max(0, planes - 1));
    const QString axisName = visivo::simvol::axisLetter(axis).toLower();
    const bool physical = this->m_simulationVolume && this->m_showPhysical;

    const QFileInfo srcInfo(visivo::datasetExportStem(this->filepath));
    const QString defaultName =
            axis == visivo::simvol::SliceAxis::Z
            ? u"%1_ch%2.fits"_s.arg(srcInfo.completeBaseName())
                              .arg(channel + 1, 4, 10, QChar(u'0'))   // as on the channel bar
            : u"%1_%2%3.fits"_s.arg(srcInfo.completeBaseName(), axisName)
                              .arg(channel + 1, 4, 10, QChar(u'0'));

    bool ok = false;
    const QString basename = QInputDialog::getText(
            this, u"Export Current Channel as 2-D FITS"_s,
            u"Save in Workspace Exports as (.fits is appended if missing;\n"
            u"existing names get a _1, _2 suffix):"_s,
            QLineEdit::Normal, defaultName, &ok);
    if (!ok) return;

    const QString url       = this->remoteBackendUrl;
    const QString token     = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId;
    const QString datasetId = this->remoteDatasetId;
    const QString displayUnit = this->brightnessDisplayUnit();   // written as shown (#582)

    this->statusBar()->showMessage(
            QStringLiteral("Exporting channel %1 to workspace…").arg(channel + 1), 0);

    auto *watcher = new QFutureWatcher<BackendSaveChannel2dResult>(qApp);
    QPointer<vtkWindowCube> self(this);
    QObject::connect(watcher, &QFutureWatcher<BackendSaveChannel2dResult>::finished, watcher,
                     [self, watcher, url, token, sessionId]() {
                         const auto r = watcher->result();
                         watcher->deleteLater();
                         if (!self) {
                             // The window closed while the export ran: the dataset the
                             // backend registered for it has no owner (#683).
                             visivo::closeDatasetInBackground(url, token, sessionId,
                                                              r.newDatasetId);
                             return;
                         }
                         self->statusBar()->clearMessage();
                         if (!r.valid) {
                             QMessageBox::warning(self, u"Export Channel"_s,
                                     u"Channel export failed:\n\n%1"_s.arg(r.error));
                             return;
                         }
                         emit self->workspaceExportsChanged();
                         self->holdBackendDataset(r.newDatasetId);   // freed with this window
                         const QString msg =
                                 u"Channel saved to the Workspace Exports as 2-D FITS.\n\n"
                                 u"Filename: %1\n"
                                 u"Path: %2\n"
                                 u"Shape: %3 × %4 (W × H)\n"
                                 u"Channel: %5\n\n"
                                 u"Browse / download / delete from the\n"
                                 u"Workspace Exports panel in the Data Hub.\n"
                                 u"Open the file in the image viewer to use it in the\n"
                                 u"Stokes / spectral-index / Faraday-RM workflows."_s
                                 .arg(r.workspaceFilename, r.outputPath)
                                 .arg(r.width).arg(r.height).arg(r.channel + 1);   // backend: 0-based
                         QMessageBox::information(self, u"Export Channel"_s, msg);
                     });
    watcher->setFuture(QtConcurrent::run(
            [url, token, sessionId, datasetId, channel, basename, axisName, physical,
             displayUnit]() {
                BackendClient c(url, token);
                c.setSessionId(sessionId);
                return c.saveCubeChannelAs2dFits(datasetId, channel, basename, axisName, physical,
                                                 displayUnit);
            }));
}

// ── Pixel histogram of the current 2-D slice ───────────────────────────────
//
// A tab of the Results row (the image window's PixelHistogramWidget): a bar chart of the slice
// values with two markers, the slice's colour range, that clip it while they are dragged. Used to
// identify multi-plane products such as the planes of an MFImage RM cube where each "channel" is
// a different derived map. It is read again when the channel on screen changes.
void vtkWindowCube::showSliceHistogramPanel()
{
    if (m_histogramWindow && m_resultRow && m_resultRow->contains(m_histogramWindow)) {
        m_resultRow->raisePlot(m_histogramWindow);
        return;
    }

    const HistogramSource source = this->histogramSource();
    if (!source.image || source.image->GetNumberOfPoints() == 0) {
        this->statusBar()->showMessage(
                u"Pixel Histogram: no 2-D slice data is available yet."_s, 5000);
        return;
    }
    int stride = 1;
    std::vector<double> values = PixelHistogramWidget::sampleOf(source.image, &stride);
    if (values.empty()) {
        this->statusBar()->showMessage(u"Pixel Histogram: this image has no finite pixels."_s, 5000);
        return;
    }
    const double vmin = values.front();
    const double vmax = values.back();
    if (vmax <= vmin) {
        this->statusBar()->showMessage(
                u"Pixel Histogram: every pixel in this image has the same value."_s, 5000);
        return;
    }

    // The colour range as it is, or the data's when there is none yet.
    const bool ranged = source.range[1] > source.range[0];
    const double clipLow = ranged ? source.range[0] : vmin;
    const double clipHigh = ranged ? source.range[1] : vmax;
    const std::size_t count = values.size();
    auto *panel = new PixelHistogramWidget(std::move(values), source.unit, clipLow, clipHigh);
    panel->setInfoText(this->histogramInfo(source, vmin, vmax, count, stride));
    m_histogramRead = this->histogramReadOf(source);
    QPointer<vtkWindowCube> self(this);
    QObject::connect(panel, &PixelHistogramWidget::rangeEdited, panel,
                     [self](double lo, double hi, bool finished) {
        if (!self || !(hi > lo))
            return;
        // A channel or a map that arrived while the marker was held is read once it is let go,
        // also when what the marker edited has gone by then.
        const auto readPending = qScopeGuard([self, finished]() {
            if (!finished || !self->m_histogramResamplePending)
                return;
            self->m_histogramResamplePending = false;
            QTimer::singleShot(0, self, [self]() {
                if (self)
                    self->syncSliceHistogram(/*resample=*/true);
            });
        });
        // The markers edit what the sample was read from: a map pane's colours, or the slice's.
        const int slot = self->m_histogramRead.pane;
        if (slot >= 0) {
            Pane2DView *pv = self->m_paneViews[slot];
            const QString &productId = self->m_histogramRead.productId;
            if (!pv || self->m_slots[slot].view.productId != productId
                || self->m_paneProductId[slot] != productId)
                return;
            // While dragged it is a window/level drag on the pane; let go, it is a typed range.
            if (finished)
                self->setPaneDisplayRange(slot, lo, hi);
            else
                pv->setRange(lo, hi);
            if (self->m_histogramWindow)
                self->m_histogramWindow->setApplied(pv->rangeMin(), pv->rangeMax());
        } else {
            if (!self->lutSlice)
                return;
            LutScale::setRange(self->lutSlice, self->m_sliceScaleMode, lo, hi);
            self->lutSlice->Build();
            // The map may floor a low end the markers hold (a logarithmic stretch): the dotted
            // line says where it really starts.
            if (self->m_histogramWindow) {
                const double *now = self->lutSlice->GetTableRange();
                self->m_histogramWindow->setApplied(now[0], now[1]);
            }
            if (!finished) {
                if (self->sliceWin)
                    self->sliceWin->Render();
                return;
            }
            // Let go: the same as typing the range in the Clip fields (the fields show it at
            // once, it survives the next channel).
            self->applySliceDisplayRange(lo, hi);
        }
    });
    m_histogramWindow = panel;
    panel->setApplied(clipLow, clipHigh);
    this->addResultPlot(panel, u"Pixel histogram"_s, u"histogram"_s);
}

vtkWindowCube::HistogramSource vtkWindowCube::histogramSource() const
{
    std::array<visivo::panes::MapPane, 4> panes{};
    for (int i = 0; i < 4; ++i)
        panes[i] = this->mapPaneKind(i);
    const int slot = visivo::panes::imagePaneToRead(panes, m_activePane, m_lastImagePane);

    HistogramSource source;
    // A product pane has its own image and colours; the 2D Slice reads the slice pipeline.
    if (slot >= 0 && m_slots[slot].view.kind == ViewId::Product && m_paneViews[slot]
        && m_paneProductId[slot] == m_slots[slot].view.productId) {
        const Pane2DView *pv = m_paneViews[slot];
        source.pane = slot;
        source.productId = m_slots[slot].view.productId;
        source.image = pv->imageData();
        source.scale = pv->scale();
        source.range = { pv->rangeMin(), pv->rangeMax() };
        if (source.productId == channelMirrorId()) {   // the channels beside the map (#1001)
            source.unit = this->m_brightnessUnit;
            source.gridStride = std::max(1, this->m_displayedSliceGrid[2]);
        } else {
            source.mapName = this->viewTitle(m_slots[slot].view);
            source.unit = visivo::valuetext::mapBarTitle(
                    this->m_products2d.value(source.productId).unit);
        }
        return source;
    }
    source.productId = this->m_sliceBackdropProductId;
    source.image = vtkImageData::SafeDownCast(
            this->remoteSliceDisplaySource
                    ? this->remoteSliceDisplaySource->GetOutputDataObject(0) : nullptr);
    if (!source.productId.isEmpty())
        source.mapName = this->m_products2d.value(source.productId).label;
    else
        source.gridStride = std::max(1, this->m_displayedSliceGrid[2]);
    source.unit = this->sliceValueUnit();
    source.scale = this->m_sliceScaleMode;
    if (this->lutSlice)
        source.range = { this->lutSlice->GetTableRange()[0], this->lutSlice->GetTableRange()[1] };
    return source;
}

vtkWindowCube::HistogramRead vtkWindowCube::histogramReadOf(const HistogramSource &source) const
{
    HistogramRead read{ source.pane, source.productId, source.unit };
    if (source.pane >= 0 && source.productId != channelMirrorId() && source.image) {
        read.image = source.image;
        read.pixels = source.image->GetMTime();
    }
    return read;
}

void vtkWindowCube::fillSliceHistogram(PixelHistogramWidget *panel)
{
    if (!panel)
        return;
    const HistogramSource source = this->histogramSource();
    m_histogramRead = this->histogramReadOf(source);
    int stride = 1;
    std::vector<double> values = PixelHistogramWidget::sampleOf(source.image, &stride);
    if (values.size() < 2 || !(values.back() > values.front())) {
        // A constant or all-NaN image has no histogram: the panel must not keep the previous
        // one, whose markers would then edit this image's range.
        panel->setSample({}, source.unit, 0.0, 0.0);
        panel->setInfoText(u"This image has no histogram: no finite pixels, or all the same value."_s);
        return;
    }
    const bool ranged = source.range[1] > source.range[0];
    const double low = ranged ? source.range[0] : values.front();
    const double high = ranged ? source.range[1] : values.back();
    const double vmin = values.front(), vmax = values.back();
    const std::size_t count = values.size();
    panel->setSample(std::move(values), source.unit, low, high);
    panel->setApplied(low, high);
    panel->setInfoText(this->histogramInfo(source, vmin, vmax, count, stride));
}

QString vtkWindowCube::histogramInfo(const HistogramSource &source, double vmin, double vmax,
                                     std::size_t count, int stride) const
{
    return visivo::histogram::sliceInfo(
            source.mapName,
            this->m_displayedSliceIndex >= 0 ? this->m_displayedSliceIndex + 1
                                             : ui->sliderSlice->value(),
            this->remoteDatasetDepth, vmin, vmax, count, source.gridStride * stride);
}

void vtkWindowCube::syncSliceHistogram(bool resample)
{
    if (!m_histogramWindow)
        return;
    const HistogramSource source = this->histogramSource();
    // @p resample: a new channel arrived, which matters only where channels are read.
    const bool channels = source.pane < 0 || source.productId == channelMirrorId();
    if (!(this->histogramReadOf(source) == m_histogramRead) || (resample && channels)) {
        // Not under a marker the user is dragging: it would jump to the new range.
        if (m_histogramWindow->dragging()) {
            m_histogramResamplePending = true;
            return;
        }
        this->fillSliceHistogram(m_histogramWindow);
        return;
    }
    if (!(source.range[1] > source.range[0]))
        return;
    // A logarithmic stretch floors a low end at or below zero: the map then differs from the
    // markers the user set, and the markers stay where they were put. Only a range changed
    // elsewhere (the colour-map editor, the Clip fields) moves them.
    const auto expected = LutScale::rangeFor(source.scale, m_histogramWindow->low(),
                                             m_histogramWindow->high());
    if (!LutScale::sameRange(source.range.data(), expected))
        m_histogramWindow->setMarkers(source.range[0], source.range[1]);
    m_histogramWindow->setApplied(source.range[0], source.range[1]);
}

QString vtkWindowCube::displayedImageProductId() const
{
    // The focused pane first, so with two maps side by side the export follows
    // the one the user is looking at rather than pane order.
    for (const bool focusedOnly : { true, false }) {
        for (int i = 0; i < 4; ++i) {
            const PaneView &pv = m_slots[i].view;
            if (pv.kind != ViewId::Product || !m_products2d.contains(pv.productId))
                continue;
            if (!m_slots[i].frame || !m_slots[i].frame->isVisible())
                continue;
            if (focusedOnly && i != m_activePane)
                continue;
            return pv.productId;
        }
    }
    return {};
}

void vtkWindowCube::updateExportSelectedAction()
{
    if (!m_actExportSelected)
        return;
    PaneView pv = (m_activePane >= 0 && m_activePane < 4) ? m_slots[m_activePane].view
                                                          : PaneView{};
    // The spectrum row, when it is the selected pane, exports its plot's spectrum (#843).
    if (QString rowProduct; m_rowSelected && this->rowInspectorTarget(&rowProduct, true))
        pv = PaneView{ ViewId::Product, rowProduct };
    QString label, why;
    switch (pv.kind) {
    case ViewId::View3D:
        label = u"Export Sub-Cube as FITS…"_s;
        why = u"Crop the cube to a spatial and spectral box and save it as a standalone "
              u"FITS in Workspace Exports. The bounds start from the drawn region, if any."_s;
        break;
    case ViewId::Slice2D:
        label = u"Export Current Channel as 2-D FITS…"_s;
        why = u"Save the channel on screen as a true 2-D FITS image — the spectral axis "
              u"is dropped, not kept as a degenerate dimension."_s;
        break;
    case ViewId::Spectrum:
        label = u"Export Spectrum as CSV…"_s;
        why = u"Save the spectrum in this pane as CSV."_s;
        break;
    case ViewId::Product: {
        const QString name = m_products2d.contains(pv.productId)
                ? m_products2d.value(pv.productId).label
                : (m_products1d.contains(pv.productId) ? m_products1d.value(pv.productId).label
                                                       : QString());
        if (m_products1d.contains(pv.productId)) {
            label = u"Export %1 as CSV…"_s.arg(name);
            why = u"Save this spectrum as CSV."_s;
        } else if (m_products2d.contains(pv.productId)) {
            label = u"Export %1 as FITS…"_s.arg(name);
            why = u"Save this map as a 2-D FITS in Workspace Exports, with the celestial "
                  u"WCS, its own BUNIT and the parameters it was computed with recorded "
                  u"as HISTORY."_s;
        }
        break;
    }
    case ViewId::None:
    default:
        break;
    }

    // A name, not a verdict: the label says what will be written, so the one
    // entry is as explicit as the four it replaced.
    const bool ready = !label.isEmpty();
    m_actExportSelected->setText(ready ? label : u"Export Selected View…"_s);
    m_actExportSelected->setEnabled(ready);
    m_actExportSelected->setToolTip(
            ready ? why
                  : u"Select a pane first: this exports what the focused pane is showing — "
                    u"the cube, the current channel, a map, or a spectrum."_s);
}

void vtkWindowCube::exportSelectedView()
{
    if (QString rowProduct; m_rowSelected) {
        if (ProfileWidget *plot = this->rowInspectorTarget(&rowProduct, true)) {
            plot->saveSpectrumCsvNow();
            return;
        }
    }
    const PaneView pv = (m_activePane >= 0 && m_activePane < 4) ? m_slots[m_activePane].view
                                                                : PaneView{};
    switch (pv.kind) {
    case ViewId::View3D:
        exportSubCubeAsFits();
        return;
    case ViewId::Slice2D:
        exportCurrentChannelAs2dFits();
        return;
    case ViewId::Spectrum:
        if (auto *w = m_paneSpectra[m_activePane])
            w->saveSpectrumCsvNow();
        return;
    case ViewId::Product:
        if (m_products1d.contains(pv.productId)) {
            if (auto *w = m_paneSpectra[m_activePane])
                w->saveSpectrumCsvNow();
            return;
        }
        // A moment keeps its own exporter: that one sends a RECIPE and lets the
        // service recompute at full precision, which beats uploading the pixels
        // that happen to be on screen.
        if (pv.productId.startsWith(u"moment"_s))
            exportMomentMapAsFits(pv.productId);
        else
            exportDisplayedMapAsFits(pv.productId);
        return;
    case ViewId::None:
    default:
        QMessageBox::information(this, u"Export"_s,
                u"Select the pane holding what you want to save first."_s);
        return;
    }
}

void vtkWindowCube::exportDisplayedMapAsFits(const QString &requestedProductId)
{
    const QString productId = requestedProductId.isEmpty() ? displayedImageProductId()
                                                           : requestedProductId;
    if (productId.isEmpty()) {
        QMessageBox::warning(this, u"Export Map"_s,
                u"No 2-D map is on screen. Compute one — a moment, a line-width map, "
                u"a polarimetry map — and show it in a pane first."_s);
        return;
    }
    // A moment has a recipe, and exporting the recipe is better than exporting
    // the pixels: the service recomputes at full precision and records the
    // channels and mask it used. Only what cannot be recomputed goes up as
    // pixels.
    if (productId.startsWith(u"moment"_s)) {
        // Named explicitly: the moment exporter picks the first VISIBLE moment
        // in pane order, which with Moment 0 in an earlier pane and Moment 1
        // focused would export the one the user is not looking at.
        exportMomentMapAsFits(productId);
        return;
    }

    const auto it = m_products2d.constFind(productId);
    if (it == m_products2d.constEnd() || !it->imageData)
        return;
    // Everything needed is COPIED out now, before the dialog below spins a
    // nested event loop. A computation finishing during that loop calls
    // addImageProduct(), which inserts into m_products2d and invalidates this
    // iterator — and would otherwise pair pixels already read with another
    // product's label and unit.
    vtkImageData *img = it->imageData;
    const QString label = it->label;
    const QString unit = it->unit;
    const QPoint origin = it->regionOrigin;
    const QVariantMap params = ProductRegistry::instance().product(productId).params;
    int ext[6];
    img->GetExtent(ext);
    const int w = ext[1] - ext[0] + 1;
    const int h = ext[3] - ext[2] + 1;
    if (w <= 0 || h <= 0)
        return;

    // Copied out as float32 whatever the product stores, because that is what
    // the wire format and the FITS both are.
    QByteArray pixels(static_cast<qsizetype>(w) * h * static_cast<qsizetype>(sizeof(float)),
                      Qt::Uninitialized);
    auto *out = reinterpret_cast<float *>(pixels.data());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            out[static_cast<qsizetype>(y) * w + x] =
                    img->GetScalarComponentAsFloat(ext[0] + x, ext[2] + y, 0, 0);
        }
    }

    QString base = label.simplified().toLower();
    base.replace(QRegularExpression(u"[^a-z0-9]+"_s), u"_"_s);
    while (base.endsWith(u'_'))
        base.chop(1);
    if (base.isEmpty())
        base = u"map"_s;
    const QFileInfo srcInfo(visivo::datasetExportStem(this->filepath));
    bool ok = false;
    const QString basename = QInputDialog::getText(
            this, u"Export Map as FITS"_s,
            u"Save in Workspace Exports as (.fits is appended if missing;\n"
            u"existing names get a _1, _2 suffix):"_s,
            QLineEdit::Normal, u"%1_%2.fits"_s.arg(srcInfo.completeBaseName(), base), &ok);
    if (!ok)
        return;

    // Provenance as HISTORY cards. These are the same rows the Inspector shows
    // for the product, so what the file records and what the window says are
    // one thing — a map whose parameters live only in a screenshot is not a
    // result anyone can check.
    // Provenance from the registry — the same rows the Inspector shows, so the
    // file records exactly what the window says.
    QStringList history;
    history << u"%1 computed by VisIVO from %2"_s.arg(label, srcInfo.fileName());
    for (auto p = params.constBegin(); p != params.constEnd(); ++p)
        history << u"%1: %2"_s.arg(p.key(), p.value().toString());

    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId, datasetId = this->remoteDatasetId;

    this->statusBar()->showMessage(u"Exporting %1 to Workspace Exports…"_s.arg(label), 0);
    auto *watcher = new QFutureWatcher<BackendSaveChannel2dResult>(qApp);
    QPointer<vtkWindowCube> self(this);
    QObject::connect(watcher, &QFutureWatcher<BackendSaveChannel2dResult>::finished, watcher,
                     [self, watcher, label, url, token, sessionId]() {
                         const auto r = watcher->result();
                         watcher->deleteLater();
                         if (!self) {
                             // The window closed while the export ran: the dataset the
                             // backend registered for it has no owner (#683).
                             visivo::closeDatasetInBackground(url, token, sessionId,
                                                              r.newDatasetId);
                             return;
                         }
                         self->statusBar()->clearMessage();
                         if (!r.valid) {
                             QMessageBox::warning(self, u"Export Map"_s,
                                     r.error.isEmpty() ? u"The export failed."_s : r.error);
                             return;
                         }
                         self->holdBackendDataset(r.newDatasetId);   // freed with this window
                         QMessageBox::information(self, u"Export Map"_s,
                                 u"%1 saved to the Workspace Exports as 2-D FITS.\n\n"
                                 u"Filename: %2\n"
                                 u"Path: %3\n"
                                 u"Shape: %4 × %5 (W × H)\n\n"
                                 u"Browse / download / delete from the\n"
                                 u"Workspace Exports panel in the Data Hub, or open it\n"
                                 u"in the image viewer."_s
                                         .arg(label, r.workspaceFilename, r.outputPath)
                                         .arg(r.width).arg(r.height));
                     });
    watcher->setFuture(QtConcurrent::run(
            [url, token, sessionId, datasetId, pixels, w, h, basename, unit, history, origin]() {
                BackendClient c(url, token);
                c.setSessionId(sessionId);
                return c.saveMap2dToWorkspace(datasetId, pixels, w, h, basename, unit,
                                              history, origin);
            }));
}

void vtkWindowCube::exportMomentMapAsFits(const QString &requestedProductId)
{
    if (!this->momentController) return;
    if (this->m_momentFitsExportRun && this->m_momentFitsExportRun->running()) {
        // One already runs; its strip in the status bar does not block this window.
        this->statusBar()->showMessage(
                u"A moment FITS export is already running; wait for it or cancel it."_s, 6000);
        return;
    }
    // §3.2: export the recipe of the moment currently DISPLAYED — with several moments
    // cached they differ. Prefer a VISIBLE Product pane's moment; else the most recently
    // computed one; else the controller's last accepted config (single-moment case).
    struct { int order, channelStart, channelEnd; bool maskEnabled;
             double thresholdValue; bool thresholdAuto; } cfg{};
    QString exportId = requestedProductId;
    for (int i = 0; exportId.isEmpty() && i < 4; ++i) {
        const PaneView &pv = m_slots[i].view;
        // Only a MOMENT product carries the export recipe (order/channels/mask). m_products2d
        // now also holds other image products (line-width, …) with default order/channels —
        // skip those or the export reads a bogus recipe.
        if (pv.kind == ViewId::Product && pv.productId.startsWith(u"moment"_s)
            && m_slots[i].frame && m_slots[i].frame->isVisible()
            && m_products2d.contains(pv.productId)) {
            exportId = pv.productId;
            break;
        }
    }
    if (exportId.isEmpty())
        exportId = m_lastComputedMomentProductId;
    auto pit = m_products2d.constFind(exportId);
    if (pit != m_products2d.constEnd()) {
        cfg = { pit->order, pit->channelStart, pit->channelEnd,
                pit->maskEnabled, pit->thresholdValue, pit->thresholdAuto };
    } else {
        const auto c = this->momentController->lastAcceptedConfig();
        cfg = { c.order, c.channelStart, c.channelEnd,
                c.maskEnabled, c.thresholdValue, c.thresholdAuto };
    }
    // The action is only enabled once a moment has been computed, so a
    // zero-extent config here would be a bug. Defensive guard anyway (a valid
    // single-channel moment has channelEnd == channelStart, so reject only an
    // inverted range).
    if (cfg.channelEnd < cfg.channelStart) {
        QMessageBox::warning(this, u"Export Moment as FITS"_s,
                u"No moment has been computed yet - open Tools → Compute "
                u"Moment first, then retry the export."_s);
        return;
    }

    // Ask for the basename to save under in the Workspace Exports. Empty
    // input → backend synthesises a name from source + order.
    const QFileInfo srcInfo(visivo::datasetExportStem(this->filepath));
    const QString defaultName =
            u"%1_m%2.fits"_s.arg(srcInfo.completeBaseName()).arg(cfg.order);
    bool ok = false;
    const QString basename = QInputDialog::getText(
            this, u"Export Moment as FITS"_s,
            u"Save in Workspace Exports as (.fits will be appended if missing;\n"
            u"existing names get a _1, _2 suffix):"_s,
            QLineEdit::Normal, defaultName, &ok);
    if (!ok) return;

    const QString url       = this->remoteBackendUrl;
    const QString token     = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId;
    const QString datasetId = this->remoteDatasetId;
    const int order             = cfg.order;
    const int chStart           = cfg.channelStart;
    const int chEnd             = cfg.channelEnd;
    const bool maskEnabled      = cfg.maskEnabled;
    const double thresholdValue = cfg.thresholdValue;
    const bool thresholdAuto    = cfg.thresholdAuto;

    this->statusBar()->showMessage(
            u"Exporting moment-%1 map to workspace…"_s.arg(order), 0);

    // The export recomputes the moment, so on an SKA-scale cube it runs for
    // as long as the moment itself (tens of minutes): a backend task with a
    // run strip and Cancel, which cancels the task on the backend.
    auto control = std::make_shared<visivo::BackendTaskControl>();
    ToolRun::Options runOptions;
    runOptions.control = control;
    const quint64 runId = this->windowRun(m_momentFitsExportRun)->begin(
            u"Exporting the moment-%1 map as FITS"_s.arg(order), runOptions);
    QPointer<ToolRun> runGuard(m_momentFitsExportRun);
    auto *watcher = new QFutureWatcher<BackendSaveMomentFitsResult>(this);
    // The window going away is an abort too: nobody will read the result, and
    // the backend task must not hold a compute slot for nothing.
    const QMetaObject::Connection abortOnClose =
            QObject::connect(this, &QObject::destroyed, [control]() { control->requestAbort(); });
    QPointer<vtkWindowCube> self(this);
    QObject::connect(watcher, &QFutureWatcher<BackendSaveMomentFitsResult>::finished, this,
                     [self, watcher, order, runGuard, runId, abortOnClose]() mutable {
                         const auto r = watcher->result();
                         watcher->deleteLater();
                         QObject::disconnect(abortOnClose);
                         if (!self) return;
                         self->statusBar()->clearMessage();
                         if (runGuard)
                             runGuard->finish(runId,
                                              r.cancelled ? ToolRun::End::Cancelled
                                              : r.valid   ? ToolRun::End::Done
                                                          : ToolRun::End::Failed,
                                              r.cancelled ? u"Cancelled: no file was written."_s
                                                          : r.error);
                         if (r.cancelled) {
                             self->statusBar()->showMessage(
                                     u"Moment FITS export cancelled. %1"_s.arg(r.error), 8000);
                             return;
                         }
                         if (!r.valid) {
                             QMessageBox::warning(self,
                                     u"Export Moment as FITS"_s,
                                     u"Moment FITS export failed:\n\n%1"_s.arg(r.error));
                             return;
                         }
                         emit self->workspaceExportsChanged();
                         QString msg =
                                 u"Moment-%1 map saved to the Workspace Exports.\n\n"
                                 u"Filename: %2\n"
                                 u"Path: %3\n"
                                 u"Shape: %4 × %5 (W × H)"_s
                                 .arg(order).arg(r.workspaceFilename, r.outputPath)
                                 .arg(r.width).arg(r.height);
                         if (!r.bunit.isEmpty()) {
                             msg += u"\nBUNIT: %1"_s.arg(r.bunit);
                         }
                         msg += u"\n\nBrowse / download / delete from the\n"
                                u"Workspace Exports panel in the Data Hub."_s;
                         QMessageBox::information(self,
                                 u"Export Moment as FITS"_s, msg);
                     });
    // The file carries the axis the window shows (issue #496).
    const BackendSpectralChoice spectral = this->spectralChoiceForProducts();
    watcher->setFuture(QtConcurrent::run(
            [url, token, sessionId, datasetId, order, chStart, chEnd,
             maskEnabled, thresholdValue, thresholdAuto, basename, control, spectral]() {
                BackendClient c(url, token);
                c.setSessionId(sessionId);
                return c.exportMomentFitsFollowingTask(datasetId, order, chStart, chEnd,
                                                       maskEnabled, thresholdValue, basename,
                                                       thresholdAuto, control.get(), spectral);
            }));
}



QString vtkWindowCube::formatSpatialPointSummary(const std::array<int, 2> &voxel) const
{
    QString axis0 = this->remoteFormatAxisCoordinate(this->slicePlaneAxes()[0], voxel[0]);
    QString axis1 = this->remoteFormatAxisCoordinate(this->slicePlaneAxes()[1], voxel[1]);
    if (this->remoteHasCelestialAxes() && this->slicePlaneAxes() == std::array<int, 2>{ 0, 1 }) {
        // Through the file's projection (issue #741), as the axes read; a pixel
        // off it has no sky position, and none is written.
        double frameX = std::numeric_limits<double>::quiet_NaN();
        double frameY = frameX;
        this->remoteFrameSkyAt(voxel[0], voxel[1], frameX, frameY);
        axis0 = this->formatRemoteOverlayCoordinate(0, frameX);
        axis1 = this->formatRemoteOverlayCoordinate(1, frameY);
    }
    return u"(%1, %2)  %3=%4  %5=%6"_s.arg(voxel[0])
            .arg(voxel[1])
            .arg(this->selectedFrameAxisTitle(this->slicePlaneAxes()[0]))
            .arg(axis0)
            .arg(this->selectedFrameAxisTitle(this->slicePlaneAxes()[1]))
            .arg(axis1);
}

QString vtkWindowCube::formatSpatialPointSummary(const std::array<double, 2> &pixel) const
{
    QString axis0 = this->remoteFormatAxisCoordinate(this->slicePlaneAxes()[0], pixel[0]);
    QString axis1 = this->remoteFormatAxisCoordinate(this->slicePlaneAxes()[1], pixel[1]);
    if (this->remoteHasCelestialAxes() && this->slicePlaneAxes() == std::array<int, 2>{ 0, 1 }) {
        double frameX = std::numeric_limits<double>::quiet_NaN();
        double frameY = frameX;
        this->remoteFrameSkyAt(pixel[0], pixel[1], frameX, frameY);
        axis0 = this->formatRemoteOverlayCoordinate(0, frameX);
        axis1 = this->formatRemoteOverlayCoordinate(1, frameY);
    }
    return u"(%1, %2)  %3=%4  %5=%6"_s.arg(pixel[0], 0, 'f', 1)
            .arg(pixel[1], 0, 'f', 1)
            .arg(this->selectedFrameAxisTitle(this->slicePlaneAxes()[0]))
            .arg(axis0)
            .arg(this->selectedFrameAxisTitle(this->slicePlaneAxes()[1]))
            .arg(axis1);
}

std::vector<std::array<double, 2>> vtkWindowCube::pvEffectivePath() const
{
    return this->m_pvSmooth ? pvpath::smoothed(this->pvPolylineVertices,
                                               pvpath::kSmoothSamplesPerSegment)
                            : this->pvPolylineVertices;
}

std::vector<std::array<double, 2>> vtkWindowCube::pvControlForRequest() const
{
    // The cut runs along the dense curve, but only the vertices the user
    // placed are numbered on the diagram: the controller keeps them with it.
    return this->m_pvSmooth ? this->pvPolylineVertices : std::vector<std::array<double, 2>>{};
}

bool vtkWindowCube::pvPixelFromDisplay(int displayX, int displayY,
                                       std::array<double, 2> &pixel) const
{
    auto *renderer = this->active2dWin() ? this->active2dWin()->GetRenderers()->GetFirstRenderer()
                                         : nullptr;
    auto *imageData = this->viewingSlice()
            ? vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0))
            : vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
    if (!renderer || !imageData)
        return false;
    this->coordinate->SetValue(displayX, displayY);
    const double *world = this->coordinate->GetComputedWorldValue(renderer);
    if (!world)
        return false;
    int extent[6];
    double origin[3];
    double spacing[3];
    imageData->GetExtent(extent);
    imageData->GetOrigin(origin);
    imageData->GetSpacing(spacing);
    if (spacing[0] == 0.0 || spacing[1] == 0.0)
        return false;
    const double x = extent[0] + (world[0] - origin[0]) / spacing[0];
    const double y = extent[2] + (world[1] - origin[1]) / spacing[1];
    // Half a pixel of slack: the edge pixels are clickable all the way to their border.
    if (imageData == this->remoteSliceDisplaySource->GetOutputDataObject(0)) {
        // The slice's samples keep the plane's frame (issue #381): a world point is a plane
        // pixel, and the plane may reach a little past the last sample of a strided channel.
        const double px = world[0], py = world[1];
        const double w = std::max(this->m_displayedSliceGrid[0], extent[1] - extent[0] + 1);
        const double h = std::max(this->m_displayedSliceGrid[1], extent[3] - extent[2] + 1);
        if (px < -0.5 || px > w - 0.5 || py < -0.5 || py > h - 0.5)
            return false;
        pixel = { px, py };
        return true;
    }
    if (x < extent[0] - 0.5 || x > extent[1] + 0.5 || y < extent[2] - 0.5 || y > extent[3] + 0.5)
        return false;
    pixel = { x, y };
    return true;
}

bool vtkWindowCube::pvDisplayFromPixel(const std::array<double, 2> &pixel,
                                       std::array<double, 2> &display) const
{
    auto *renderer = this->active2dWin() ? this->active2dWin()->GetRenderers()->GetFirstRenderer()
                                         : nullptr;
    if (!renderer)
        return false;
    // The overlay draws pixel (x, y) at world (x, y) (see refreshPvOverlay).
    renderer->SetWorldPoint(pixel[0], pixel[1], 0.0, 1.0);
    renderer->WorldToDisplay();
    const double *d = renderer->GetDisplayPoint();
    display = { d[0], d[1] };
    return true;
}

std::vector<std::array<double, 2>> vtkWindowCube::pvDisplayPath(
        const std::vector<std::array<double, 2>> &pixels) const
{
    std::vector<std::array<double, 2>> out;
    out.reserve(pixels.size());
    for (const auto &p : pixels) {
        std::array<double, 2> d{};
        if (!this->pvDisplayFromPixel(p, d))
            return {};
        out.push_back(d);
    }
    return out;
}

bool vtkWindowCube::pvEditing() const
{
    return this->pvModeActive && this->pvValid && !this->pvDragging
            && this->pvPolylineVertices.size() >= 2;
}

namespace {
// Screen-pixel reach of a handle / of the path for the editing gestures.
constexpr double kPvHandleTolerance = 9.0;
constexpr double kPvPathTolerance = 7.0;
}  // namespace

bool vtkWindowCube::beginPvEdit(int displayX, int displayY)
{
    const auto display = this->pvDisplayPath(this->pvPolylineVertices);
    if (display.size() != this->pvPolylineVertices.size())
        return false;
    const std::array<double, 2> at{ double(displayX), double(displayY) };
    std::array<double, 2> pixel{};
    if (!this->pvPixelFromDisplay(displayX, displayY, pixel)) {
        // Off the image: the hit test still works on the path, but the anchor
        // needs a pixel — extrapolate through the renderer instead.
        auto *renderer = this->active2dWin()->GetRenderers()->GetFirstRenderer();
        renderer->SetDisplayPoint(displayX, displayY, 0.0);
        renderer->DisplayToWorld();
        const double *w = renderer->GetWorldPoint();
        pixel = { w[0] / (w[3] != 0.0 ? w[3] : 1.0), w[1] / (w[3] != 0.0 ? w[3] : 1.0) };
    }
    const int vertex = pvpath::hitVertex(display, at, kPvHandleTolerance);
    auto *iren = this->active2dWin()->GetInteractor();
    if (vertex >= 0) {
        this->m_pvEdit = PvEdit::MoveVertex;
        this->m_pvEditVertex = vertex;
    } else if (pvpath::hitSegment(pvDisplayPath(this->pvEffectivePath()), at, kPvPathTolerance).segment >= 0) {
        this->m_pvEdit = iren && iren->GetShiftKey() ? PvEdit::Rotate : PvEdit::Translate;
    } else {
        return false;
    }
    this->m_pvEditAnchor = pixel;
    this->m_pvEditStart = this->pvPolylineVertices;
    // The reference angle is taken on the first move clear of the centre (see
    // updatePvEdit): pressed on the middle of a straight path — the natural grab
    // point, and its centroid — atan2 of a near-zero vector is arbitrary.
    this->m_pvEditStartAngle = std::numeric_limits<double>::quiet_NaN();
    return true;
}

void vtkWindowCube::updatePvEdit(int displayX, int displayY)
{
    if (this->m_pvEdit == PvEdit::None)
        return;
    auto *renderer = this->active2dWin()->GetRenderers()->GetFirstRenderer();
    renderer->SetDisplayPoint(displayX, displayY, 0.0);
    renderer->DisplayToWorld();
    const double *w = renderer->GetWorldPoint();
    const double h = w[3] != 0.0 ? w[3] : 1.0;
    const std::array<double, 2> pixel{ w[0] / h, w[1] / h };
    switch (this->m_pvEdit) {
    case PvEdit::MoveVertex:
        if (this->m_pvEditVertex >= 0
            && this->m_pvEditVertex < static_cast<int>(this->pvPolylineVertices.size()))
            this->pvPolylineVertices[std::size_t(this->m_pvEditVertex)] = pixel;
        break;
    case PvEdit::Translate:
        this->pvPolylineVertices = pvpath::translated(this->m_pvEditStart,
                                                      pixel[0] - this->m_pvEditAnchor[0],
                                                      pixel[1] - this->m_pvEditAnchor[1]);
        break;
    case PvEdit::Rotate: {
        const auto center = pvpath::centroid(this->m_pvEditStart);
        if (std::hypot(pixel[0] - center[0], pixel[1] - center[1]) < 2.0)
            return;   // too close to the centre to define an angle
        if (std::isnan(this->m_pvEditStartAngle)) {
            this->m_pvEditStartAngle = pvpath::angleAround(center, pixel);
            return;   // reference set; rotation starts with the next move
        }
        this->pvPolylineVertices = pvpath::rotated(
                this->m_pvEditStart, center,
                pvpath::angleAround(center, pixel) - this->m_pvEditStartAngle);
        break;
    }
    case PvEdit::None:
        break;
    }
    this->refreshPvOverlay();
    this->active2dWin()->Render();
    this->schedulePvLiveUpdate(150);   // the diagram follows the drag
}

void vtkWindowCube::endPvEdit()
{
    const bool changed = this->m_pvEdit != PvEdit::None
            && this->pvPolylineVertices != this->m_pvEditStart;
    this->m_pvEdit = PvEdit::None;
    this->m_pvEditVertex = -1;
    this->m_pvEditStart.clear();
    if (changed)
        this->schedulePvLiveUpdate(0);
}

void vtkWindowCube::editPvVertexAt(int displayX, int displayY, bool insert)
{
    // A double-click begins with a press that may have started a drag: drop it
    // first, or the next mouse move would restore the path it captured.
    this->m_pvEdit = PvEdit::None;
    this->m_pvEditStart.clear();
    const std::array<double, 2> at{ double(displayX), double(displayY) };
    std::vector<std::array<double, 2>> next = this->pvPolylineVertices;
    if (insert) {
        // Hit-test what is DRAWN (the smooth curve when on) and map the span back
        // to its control interval: the curve has 8 samples per control segment.
        const auto display = this->pvDisplayPath(this->pvEffectivePath());
        const auto hit = pvpath::hitSegment(display, at, kPvPathTolerance);
        std::array<double, 2> pixel{};
        if (hit.segment < 0 || !this->pvPixelFromDisplay(displayX, displayY, pixel))
            return;
        const bool curved = this->m_pvSmooth && this->pvPolylineVertices.size() >= 3;
        const int controlSegment = curved ? hit.segment / 8 : hit.segment;
        next = pvpath::withVertexInserted(next, controlSegment, pixel);
    } else {
        const int vertex = pvpath::hitVertex(this->pvDisplayPath(this->pvPolylineVertices), at,
                                             kPvHandleTolerance);
        if (vertex < 0)
            return;
        if (next.size() <= 2) {
            this->statusBar()->showMessage(u"A PV path needs at least two vertices."_s, 2500);
            return;
        }
        next = pvpath::withVertexRemoved(next, vertex);
    }
    this->pvPolylineVertices = std::move(next);
    this->refreshPvOverlay();
    this->active2dWin()->Render();
    this->schedulePvLiveUpdate(0);
}

void vtkWindowCube::schedulePvLiveUpdate(int delayMs)
{
    if (!this->m_pvLiveTimer) {
        this->m_pvLiveTimer = new QTimer(this);
        this->m_pvLiveTimer->setSingleShot(true);
        QObject::connect(this->m_pvLiveTimer, &QTimer::timeout, this, [this]() {
            if (this->m_closeWhenIdle || !this->pvValid || this->pvPolylineVertices.size() < 2
                || !this->pvController || this->remoteDatasetId.isEmpty())
                return;   // a closing window starts nothing
            this->startPvExtraction(this->pvEffectivePath(), this->pvWidthPixels,
                                    /*interactive=*/true, this->pvControlForRequest());
        });
    }
    this->m_pvLiveTimer->start(std::max(0, delayMs));
}

bool vtkWindowCube::pvPathDeletable() const
{
    return this->pvModeActive && !this->pvPolylineVertices.empty()
            && this->m_pvEdit == PvEdit::None;
}

void vtkWindowCube::deletePvPath()
{
    if (!this->pvPathDeletable())
        return;
    this->pvPolylineVertices.clear();
    this->pvValid = false;
    this->pvDragging = false;
    this->pvCursorValid = false;
    this->refreshPvOverlay();
    this->statusBar()->showMessage(u"PV path deleted. Draw another, or leave PV mode."_s, 5000);
    if (auto *win = this->active2dWin())
        win->Render();
}

void vtkWindowCube::startNewPvPath()
{
    // The previous cut keeps its diagram (and its row); this one becomes a PV of its own.
    this->m_pvEdit = PvEdit::None;
    this->m_pvArmForEdit = false;
    if (this->pvDiagramWidget)
        this->detachCurrentPv();
    this->pvPolylineVertices.clear();
    this->pvValid = false;
    this->pvDragging = false;
    this->pvCursorValid = false;
    this->refreshPvOverlay();
    if (this->actionExtractPvDiagram && !this->actionExtractPvDiagram->isChecked())
        this->actionExtractPvDiagram->setChecked(true);   // → setPvModeActive(true)
    else
        this->refreshToolHints();   // the tool was on (editing): now it draws
    this->statusBar()->showMessage(
            pvpath::drawingHint(0));
    if (auto *win = this->active2dWin())
        win->Render();
}

BackendSpectralRange vtkWindowCube::pvSpectralRange() const
{
    BackendSpectralRange range;
    const bool from = std::isfinite(this->m_pvRangeFrom);
    const bool to = std::isfinite(this->m_pvRangeTo);
    if (this->m_pvRangeByValue) {
        if (from)
            range.valueMin = this->m_pvRangeFrom;
        if (to)
            range.valueMax = this->m_pvRangeTo;
    } else {
        // Typed as channels counted from 1, as everywhere in the window.
        if (from)
            range.channelStart = std::max(0, int(std::lround(this->m_pvRangeFrom)) - 1);
        if (to)
            range.channelEnd = std::max(0, int(std::lround(this->m_pvRangeTo)) - 1);
    }
    return range;
}

void vtkWindowCube::refreshPvVertexLabels(const std::vector<std::array<double, 2>> &vertices,
                                          bool shown)
{
    auto *renderer = this->sliceWin ? this->sliceWin->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!renderer)
        return;
    const std::size_t want = shown ? vertices.size() : 0;
    while (this->m_pvVertexLabels.size() > want) {
        renderer->RemoveViewProp(this->m_pvVertexLabels.back());
        this->m_pvVertexLabels.pop_back();
    }
    while (this->m_pvVertexLabels.size() < want) {
        auto actor = vtkSmartPointer<vtkBillboardTextActor3D>::New();
        actor->GetTextProperty()->SetFontSize(15);
        actor->GetTextProperty()->SetBold(true);
        actor->GetTextProperty()->SetColor(1.0, 0.85, 0.3);
        actor->GetTextProperty()->SetShadow(true);
        // A few pixels off the handle, so the number does not cover it.
        actor->SetDisplayOffset(9, 9);
        renderer->AddViewProp(actor);
        this->m_pvVertexLabels.push_back(actor);
    }
    for (std::size_t i = 0; i < want; ++i) {
        const QByteArray name = pvpath::vertexName(i).toUtf8();
        this->m_pvVertexLabels[i]->SetInput(name.constData());
        this->m_pvVertexLabels[i]->SetPosition(vertices[i][0], vertices[i][1], 0.0);
    }
}

void vtkWindowCube::exportPvPathAsRegions()
{
    const auto &path = this->m_pvShownVertices;
    if (path.size() < 2) {
        QMessageBox::warning(this, u"Path as region"_s, u"There is no PV path yet."_s);
        return;
    }
    // The polygon of the band the cut averages over, when it has a width.
    const auto band = pvpath::bandPolygon(path, this->m_pvShownWidth, this->pvSkyMatrixOrHeader());
    bool withBand = false;
    if (!band.empty()) {
        QMessageBox ask(QMessageBox::Question, u"Path as region"_s,
                        u"Write the path as a polyline region. The cut is %1 wide: also write "
                        u"the polygon of that width?"_s.arg(this->m_pvShownWidth > 0
                                ? pvpath::widthText(this->m_pvShownWidth, this->m_pvStepArcsec)
                                : QString{}),
                        QMessageBox::NoButton, this);
        auto *both = ask.addButton(u"Path and width polygon"_s, QMessageBox::AcceptRole);
        auto *only = ask.addButton(u"Path only"_s, QMessageBox::AcceptRole);
        ask.addButton(QMessageBox::Cancel);
        ask.exec();
        if (ask.clickedButton() != both && ask.clickedButton() != only)
            return;
        withBand = ask.clickedButton() == both;
    }
    // Regions of the window's list (pixels, 0-based like the path): the file
    // dialog of Tools > Regions > Export then writes them in ds9 or CRTF, in
    // pixels or the sky frame. ds9 takes the path as a segment; CRTF as one
    // polyline.
    std::vector<visivo::regions::Region> regions;
    visivo::regions::Region line;
    line.shape = visivo::regions::Shape::Line;
    line.name = u"PV path"_s;
    line.color = u"#ffb833"_s;
    for (const auto &v : path)
        line.points.push_back({ v[0], v[1] });
    regions.push_back(line);
    if (withBand) {
        visivo::regions::Region poly;
        poly.shape = visivo::regions::Shape::Polygon;
        poly.name = u"PV path width"_s;
        poly.color = u"#ffb833"_s;
        for (const auto &v : band)
            poly.points.push_back({ v[0], v[1] });
        regions.push_back(poly);
    }
    const std::vector<int> ids = this->m_regions.addAll(regions);
    this->onRegionListChanged();
    visivo::regions::exportRegionList(
            this, this->m_regions,
            { this->remoteBackendUrl, this->remoteBackendToken, this->remoteSessionId,
              this->remoteDatasetId, this->filepath },
            ids);
}

void vtkWindowCube::usePathFromSelectedRegion()
{
    const auto *region = this->m_regions.find(this->m_regions.selectedId());
    if (!region || region->shape != visivo::regions::Shape::Line || region->points.size() < 2) {
        this->statusBar()->showMessage(
                u"Select a line or polyline region in the region list first (a ds9 segment, a "
                u"CRTF line)."_s, 5000);
        return;
    }
    std::vector<std::array<double, 2>> path;
    for (const auto &p : region->points)
        path.push_back({ p[0], p[1] });
    // PV mode first (it starts a new path; from a diagram's own button the tool is armed to
    // edit that diagram's path instead), then the path.
    if (this->actionExtractPvDiagram && !this->actionExtractPvDiagram->isChecked())
        this->actionExtractPvDiagram->setChecked(true);
    this->pvPolylineVertices = std::move(path);
    this->pvValid = true;
    this->refreshPvOverlay();
    if (auto *win = this->active2dWin())
        win->Render();
    this->extractCurrentPvDiagram();
}

void vtkWindowCube::exportPvAsFits()
{
    if (this->m_pvShownVertices.size() < 2 || this->remoteDatasetId.isEmpty()) {
        QMessageBox::warning(this, u"Save PV as FITS"_s,
                             u"There is no PV diagram to save yet."_s);
        return;
    }
    const QFileInfo srcInfo(visivo::datasetExportStem(this->filepath));
    bool ok = false;
    const QString basename = QInputDialog::getText(
            this, u"Save PV as FITS"_s,
            u"Save in Workspace Exports as (.fits will be appended if missing;\n"
            u"existing names get a _1, _2 suffix):"_s,
            QLineEdit::Normal, u"%1_pv.fits"_s.arg(srcInfo.completeBaseName()), &ok);
    if (!ok)
        return;
    const QString url = this->remoteBackendUrl;
    const QString token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId;
    const QString datasetId = this->remoteDatasetId;
    const auto vertices = this->m_pvShownVertices;
    const int width = this->m_pvShownWidth;
    this->statusBar()->showMessage(u"Saving the PV diagram as FITS…"_s, 0);
    auto *watcher = new QFutureWatcher<BackendSavePvFitsResult>(this);
    QPointer<vtkWindowCube> self(this);
    QObject::connect(watcher, &QFutureWatcher<BackendSavePvFitsResult>::finished, this,
                     [self, watcher]() {
                         const auto r = watcher->result();
                         watcher->deleteLater();
                         if (!self)
                             return;
                         self->statusBar()->clearMessage();
                         if (!r.valid) {
                             QMessageBox::warning(self, u"Save PV as FITS"_s,
                                                  u"PV FITS export failed:\n\n%1"_s.arg(r.error));
                             return;
                         }
                         emit self->workspaceExportsChanged();
                         QString msg = u"PV diagram saved to the Workspace Exports.\n\n"
                                       u"Filename: %1\nPath: %2\n"
                                       u"Shape: %3 offsets × %4 channels"_s
                                               .arg(r.workspaceFilename, r.outputPath)
                                               .arg(r.width).arg(r.height);
                         if (!r.bunit.isEmpty())
                             msg += u"\nBUNIT: %1"_s.arg(r.bunit);
                         msg += u"\n\nAxis 1 = offset along the path (arcsec), axis 2 = the "
                                u"cube's spectral axis."_s;
                         QMessageBox::information(self, u"Save PV as FITS"_s, msg);
                     });
    const BackendSpectralChoice spectral = this->spectralChoiceForProducts();
    const BackendSpectralRange range = this->pvSpectralRange();
    watcher->setFuture(QtConcurrent::run([url, token, sessionId, datasetId, vertices, width,
                                          basename, spectral, range]() {
        BackendClient client(url, token);
        client.setSessionId(sessionId);
        return client.savePvFits(datasetId, vertices, width, basename.trimmed(), spectral, range);
    }));
}

void vtkWindowCube::extractCurrentPvDiagram()
{
    // Polyline must have been finalised before the action fires.
    if (!this->pvValid || this->pvPolylineVertices.size() < 2) {
        qDebug().noquote() << QStringLiteral("[pv] extraction skipped: line not valid");
        this->statusBar()->showMessage(u"Define at least two points for PV path."_s, 2000);
        return;
    }

    if (this->remoteDatasetId.isEmpty()) {
        const QString message =
                u"PV computation requires a backend-visible dataset. "
                u"Stage or open it on the backend first."_s;
        qWarning().noquote() << QStringLiteral("[pv] missing backend dataset_id");
        DiagnosticsManager::instance()->publish(DiagnosticsLevel::Warning,
                                                DiagnosticsCategory::Remote,
                                                QStringLiteral("PvController"), message,
                                                this->remoteDatasetId, this->remoteSessionId,
                                                QStringLiteral("pv"));
        QMessageBox::warning(this, u"PV Diagram"_s, message);
        this->statusBar()->showMessage(message, 4000);
        return;
    }

    qDebug().noquote()
            << QStringLiteral("[remote-pv] dispatching async pv vertices=%1 width=%2")
                       .arg(this->pvPolylineVertices.size())
                       .arg(this->pvWidthPixels);
    this->showPersistentStatusMessage(u"Computing PV diagram..."_s);
    this->startPvExtraction(this->pvEffectivePath(), this->pvWidthPixels,
                            /*interactive=*/false, this->pvControlForRequest());
}



bool vtkWindowCube::viewingIsosurface() const
{
    if (!this->currentIsosurfaceActor) {
        return false;
    }

    return ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()->HasViewProp(
            this->currentIsosurfaceActor);
}

bool vtkWindowCube::viewingSlice() const
{
    // §3.1: prefer the ACTIVE pane's 2-D view — at 4 panes slice and moment are both
    // on screen, so the global Slice/Moment action alone can't say which one probe /
    // resize / overlays should target. Fall back to the action when the active pane
    // is not a 2-D view (≤2 panes, or the active pane is 3D/Spectrum).
    // The slice view mounted anywhere visible settles it: tools bind to that view,
    // not to the focused pane (the shared moment window below is never shown).
    if (slice2dVisible())
        return true;
    if (m_activePane >= 0 && m_activePane < 4) {
        const ViewId k = m_slots[m_activePane].view.kind;
        if (k == ViewId::Slice2D)
            return true;
        // §3.2 B3: a Product pane is a display-only Pane2DView with no interactive
        // pipeline. Route probe/region/PV and any programmatic active2dWin() render to
        // the LIVE slice pipeline, NOT the now-dead shared moment window (which is never
        // shown) — tools act on the 2-D Slice, where they belong for a collapsed map.
        if (k == ViewId::Product)
            return true;
    }
    return ui->actionSlice->isChecked();
}

vtkRenderWindow *vtkWindowCube::active2dWin() const
{
    return this->viewingSlice() ? static_cast<vtkRenderWindow *>(this->sliceWin.GetPointer())
                                : static_cast<vtkRenderWindow *>(this->momentWin.GetPointer());
}

QVTKOpenGLNativeWidget *vtkWindowCube::active2dWidget() const
{
    return this->viewingSlice() ? ui->vtkImage : m_vtkMoment.data();
}

void vtkWindowCube::applyThresholdToPipeline(double threshold)
{
    this->raytraceThresholdChanged();   // the ray-traced light's floor
    // Mirror the new threshold to the remote renderer first so the
    // network call is on its way while the local VTK pipeline updates.
    {
        QVariantMap cmd;
        cmd[u"type"_s]  = u"set_threshold"_s;
        cmd[u"value"_s] = threshold;
        this->sendRemoteRenderStateCommand(cmd);
    }

    // Isosurface isovalue
    this->isosurfaceFilter->SetValue(0, threshold);

    // Volume opacity transfer function, in every blend mode (see rebuildVolumeOpacity).
    this->rebuildVolumeOpacity(threshold);

    // A remote view on a non-linear scale draws with these functions.
    this->pushVolumeTransferFunctionsToRemote();

    // In isosurface mode, schedule an async remote recompute: of the surface at
    // the threshold, not of surfaces at levels (issue #526), which it does not move.
    if (!this->cubeOpenWatcher.isRunning() && ui->actionIsosurface->isChecked()
        && !this->isoLevelsActive()) {
        this->scheduleIsosurfaceRecompute();
    }
    this->updateThresholdShare(threshold);
    this->refreshVolumeColorbar();
    this->applyCube3dMode();
    // NOTE: does NOT call Render() — caller decides when to render.
}

void vtkWindowCube::rebuildVolumeOpacity(double threshold)
{
    // Volume opacity transfer function, in every blend mode: Composite
    // accumulates it along the ray, and MIP / MinIP apply it to the value they
    // project, so a ray whose maximum (minimum) is on the wrong side of the
    // threshold is transparent there too (measured on vtkGPUVolumeRayCastMapper).
    //
    // Composite and MIP: fully transparent below threshold, steep ramp just
    // above it, rapid saturation towards high values. Produces high contrast
    // without requiring the user to tune additional parameters.
    //
    //  opacity
    //  1.0 |                                  ___________
    //  0.9 |                          _______/
    //  0.6 |                  _______/
    //  0.25|          _______/
    //  0.0 |_________/
    //       lower   t-ε   t   t+5%  t+20%   upper
    //
    // MinIP is the mirror image (visivo::volramp): its ray carries the smallest
    // value, so the threshold keeps what lies below it (#1002).
    const double lower  = this->currentCubeVisibleRange[0];
    const double upper  = this->currentCubeVisibleRange[1];
    // fillVolumeOpacity(): if the range is degenerate or the threshold out
    // of it, a safe flat ramp so the volume is still visible -- except above
    // the range: nothing in the data reaches the threshold, so nothing is
    // drawn (a noise threshold can lie above a sampled preview's maximum, #93).
    this->volumeOpacity->RemoveAllPoints();
    // Masked / NaN sentinel: always invisible.
    this->volumeOpacity->AddPoint(this->currentCubeInvisibleSentinel, 0.0);
    this->fillVolumeOpacity(this->volumeOpacity, threshold, lower, upper);
    this->m_rampThroughMask = this->volumeThroughMask();
    // The masked copy's excluded voxels sit above the data in MinIP: they
    // keep the ramp's top up to there and have no opacity of their own.
    if (this->m_maskedAbove) {
        this->volumeOpacity->AddPoint(this->m_maskedAbove->plateau,
                                      this->volumeOpacity->GetValue(upper));
        this->volumeOpacity->AddPoint(this->m_maskedAbove->value, 0.0);
    }
}

void vtkWindowCube::switchThresholdForBlend(int before, int now)
{
    constexpr int minIp = visivo::volramp::kMinIntensityBlend;
    if ((before == minIp) == (now == minIp))
        return;
    // Not on the cube's range: a view drawn only on the backend has no local one, and its
    // threshold must move all the same.
    if (!this->m_initialThresholdApplied || !this->volumeOpacity || ui->lineThreshold->text().isEmpty())
        return;
    const auto top = this->thresholdSpan().second;
    std::optional<double> value;
    if (now == minIp)
        value = this->m_minipThreshold.enter(ui->lineThreshold->value(), top);
    else
        value = this->m_minipThreshold.leave();
    // applyThreshold takes it to the line, the slider, the pipeline and the backend.
    if (value) {
        this->m_thresholdByBlend = true;
        this->applyThreshold(static_cast<float>(*value));
    }
}

void vtkWindowCube::refreshVolumeColorbar()
{
    // The colour state of the volume changed: an open panel on it shows the new one,
    // and so does the 3-D pane's header swatch.
    this->bindLutPanel(/*force=*/true, LutPanelTarget::Volume);
    this->refresh3dPaneLutStrips();
    this->updateVolumeBar();
}

void vtkWindowCube::updateVolumeBar()
{
    if (this->m_refreshingVolumeBar)
        return;   // asking the slice bar to catch up rebuilds it, which comes back here
    const QScopedValueRollback<bool> running(this->m_refreshingVolumeBar, true);
    if (!this->m_volumeColorbar)
        return;
    // The ray-traced picture has its own colours and range: its bar, in the same strip.
    if (this->m_rtView && this->m_renderStack->currentWidget() == this->m_rtView) {
        const auto look = visivo::raytraceBarLook(this->m_rtView->overlay());
        if (look && this->m_rtView->overlay().colourbar && this->m_colourBarsShown) {
            this->m_volumeColorbar->setLook(*look);
            this->m_volumeColorbar->show();
        } else {
            this->m_volumeColorbar->hide();
        }
        this->refreshFieldBars3d();
        return;
    }
    // THE decision (colourbar::bar3dContent): the volume's colours while the volume is drawn;
    // a surface is one colour and a hidden rendering has none, so then the cutting plane's
    // bar, if the plane is on, because the plane is coloured by the map in every
    // representation (#840). No other path shows or hides this bar.
    const auto range = this->volumeDataRange();
    visivo::colourbar::Bar3dState state;
    state.barsShown = this->m_colourBarsShown;
    state.viewDrawn = !this->m_remoteQueueUiShown;   // a session still waiting draws nothing
    state.rendering3dShown = this->m_show3dRendering;
    state.isosurfaceDrawn = this->m_isosurfaceDrawn;
    state.volumeRangeKnown = range.has_value();
    state.cuttingPlaneShown = this->actionShowCuttingPlane && this->actionShowCuttingPlane->isChecked();
    // The plane of a streamed view is coloured on the backend, over its own cube-wide range
    // that this client does not hold: the local slice's table would label it wrongly.
    state.sliceRangeKnown = this->m_sliceBar && this->m_planeColours.table()
            && this->m_effectiveRenderMode != RenderMode::Remote
            && this->m_planeColours.table()->GetRange()[1]
                    > this->m_planeColours.table()->GetRange()[0];
    const auto content = visivo::colourbar::bar3dContent(state);
    if (content == visivo::colourbar::Bar3dContent::None) {
        this->m_volumeColorbar->hide();
        this->refreshFieldBars3d();
        return;
    }
    if (content == visivo::colourbar::Bar3dContent::CuttingPlane) {
        // The slice's own bar, as it is (its map, scale and range; the room it keeps for
        // its labels too, so this bar does not change width from channel to channel),
        // saying what it colours and with no threshold: the plane has none.
        // While the slice wears a map its bar is the map's: the plane's is made from its own
        // table, the channels'.
        const bool wearingMap = !this->m_sliceBackdropProductId.isEmpty();
        this->m_sliceBar->ensureCurrent();
        VolumeColorbar::Look look = this->m_sliceBar->bar()->look();
        // What the strip decided for this bar, not the slice's.
        look.noteWrapped = this->m_volumeColorbar->look().noteWrapped;
        look.background = this->m_volumeColorbar->look().background;
        look.title = this->volumeBarTitle();
        look.note = u"cutting plane"_s;
        look.threshold.reset();
        look.thresholdCaption.clear();
        if (const auto hull = this->volumeDataRange(); wearingMap && hull)
            look.labelReserve = visivo::colourbar::labelReserve(
                    hull->first, hull->second,
                    [fm = QFontMetrics(VolumeColorbar::barFont())](const QString &t) {
                        return fm.horizontalAdvance(t);
                    });
        this->m_volumeColorbar->setLook(look);
        if (wearingMap)
            LutColourBar::showTable(*this->m_volumeColorbar, this->m_planeColours.table(),
                                    this->m_sliceScaleBeforeBackdrop,
                                    this->m_sliceGammaBeforeBackdrop);
        this->m_volumeColorbar->show();
        this->refreshFieldBars3d();
        return;
    }
    this->m_volumeColorbar->setNote(QString());   // the volume's bar says nothing under its title
    // The colours over the Min..Max the volume is drawn with (volumeColourRange),
    // rebuilt as applyVolumeLutToPipeline and the LUT editor build them.
    const auto [lo, hi] = this->volumeColourRange();
    vtkNew<vtkLookupTable> lut;
    vtkNew<vtkColorTransferFunction> ctf;
    // Room for the widest label of the whole data range, so the bar's width (and the view
    // beside it) does not change when the range does (#841).
    this->m_volumeColorbar->setLabelReserve(visivo::colourbar::labelReserve(
            range->first, range->second,
            [fm = QFontMetrics(VolumeColorbar::barFont())](const QString &t) {
                return fm.horizontalAdvance(t);
            }));
    LutScale::build(lut, this->m_activeColorMapName.isEmpty()
                                 ? ColorMaps::DefaultColorMap
                                 : this->m_activeColorMapName.toStdString(),
                    this->m_volumeScaleMode, lo, hi, this->m_volumeScaleGamma);
    ColorMaps::SetColorTransferFunction(lut, ctf);
    this->m_volumeColorbar->setFromScale(
            [this, lo, hi](double u) { return this->volumeScaleValue(u, lo, hi); },
            [&ctf](double value, double *rgb) { ctf->GetColor(value, rgb); });
    // The quantity: the cube's unit, or a VBT field's name.
    this->m_volumeColorbar->setTitle(this->volumeBarTitle());
    // Below the threshold the opacity is zero, in every blend mode (MIP and
    // MinIP apply it to the value they project). The threshold and Min..Max are
    // apart: the opacity spans the data, so voxels between a threshold and Min
    // are drawn in Min's colour, those above Max in Max's.
    {
        const double threshold = ui->lineThreshold->value();
        const visivo::defmask::Info *mask = this->activeDefaultMask();
        const bool atMaskStart = mask && visivo::defmask::atMaskStart(threshold, *mask,
                                                                     this->m_defaultMaskWanted);
        this->m_volumeColorbar->setThreshold(
                this->volumeScalePosition(threshold, lo, hi),
                visivo::colourbar::thresholdCaption(
                        threshold, lo, hi, atMaskStart,
                        this->m_volumeBlendMode == visivo::volramp::kMinIntensityBlend));
    }
    this->m_volumeColorbar->show();
    this->refreshFieldBars3d();   // one bar per field, beside this one (issue #525)
}

void vtkWindowCube::updateThresholdShare(double threshold)
{
    if (!this->m_thresholdShareLabel)
        return;
    // From the cube this viewer holds (a preview, or the full grid): a view
    // drawn only on the backend has none here, and says nothing.
    auto *image = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    // MinIP keeps what lies below the threshold: its share counts those (#1002).
    const bool below = this->m_volumeBlendMode == visivo::volramp::kMinIntensityBlend;
    std::optional<double> share;
    std::optional<bool> someAbove;   // set where the masked view knows it
    const bool floats = image && image->GetScalarType() == VTK_FLOAT && image->GetNumberOfPoints() > 1;
    if (floats && this->m_defaultMaskWanted && this->activeDefaultMask()) {
        // Drawn through the default mask (Local, or Remote, whose session draws
        // through its own): the voxels drawn above the threshold, not the noise
        // the mask leaves out. From the mask on the preview grid; a view with no
        // preview mask here says nothing rather than the unmasked share.
        bool any = false;
        share = this->maskedThresholdShare(image, threshold, &any, below);
        someAbove = any;
    } else if (floats) {
        share = visivo::shareAbove(static_cast<const float *>(image->GetScalarPointer()),
                                   static_cast<std::size_t>(image->GetNumberOfPoints()),
                                   threshold, this->currentCubeInvisibleSentinel, std::size_t(1) << 21,
                                   below);
    }
    this->m_thresholdShareLabel->setVisible(share.has_value());
    if (share) {
        // None of the sampled voxels above, but the data goes higher: a few.
        double range[2] = { 0.0, 0.0 };
        image->GetScalarRange(range);
        this->m_thresholdShareLabel->setText(visivo::shareAboveText(
                *share, someAbove.value_or(below ? range[0] < threshold : range[1] > threshold),
                below));
    }
}

std::optional<double> vtkWindowCube::maskedThresholdShare(vtkImageData *image, double threshold,
                                                          bool *someAbove, bool below) const
{
    const auto &maskDims = this->m_defaultMaskDims;
    const std::size_t maskVoxels = static_cast<std::size_t>(std::max(0, maskDims[0]))
            * static_cast<std::size_t>(std::max(0, maskDims[1]))
            * static_cast<std::size_t>(std::max(0, maskDims[2]));
    if (!image || maskVoxels == 0 || static_cast<std::size_t>(this->m_defaultMaskData.size()) != maskVoxels
        || image->GetNumberOfScalarComponents() != 1)
        return std::nullopt;
    int extent[6];
    image->GetExtent(extent);
    const double *origin = image->GetOrigin();
    const double *spacing = image->GetSpacing();
    // The mask's index maps assume one unit a voxel (refreshMaskedVolume).
    if (std::abs(spacing[0] - 1.) > 1e-9 || std::abs(spacing[1] - 1.) > 1e-9
        || std::abs(spacing[2] - 1.) > 1e-9)
        return std::nullopt;
    const std::array<int, 3> dims{ extent[1] - extent[0] + 1, extent[3] - extent[2] + 1,
                                   extent[5] - extent[4] + 1 };
    // The same maps the masked copy is made with (refreshMaskedVolume).
    const CubeLodGeometry::Sampling &display = this->m_displaySampling;
    const CubeLodGeometry::Sampling &grid = this->m_defaultMaskSampling;
    const auto xs = visivo::defmask::axisIndex(dims[0], origin[0] + extent[0], display, grid, maskDims[0]);
    const auto ys = visivo::defmask::axisIndex(dims[1], origin[1] + extent[2], display, grid, maskDims[1]);
    const auto zs = visivo::defmask::axisIndex(dims[2], origin[2] + extent[4], display, grid, maskDims[2]);
    return visivo::defmask::shareAboveMasked(
            static_cast<const float *>(image->GetScalarPointer()), dims,
            reinterpret_cast<const std::uint8_t *>(this->m_defaultMaskData.constData()), maskDims, xs, ys,
            zs, threshold, this->currentCubeInvisibleSentinel, std::size_t(1) << 21, someAbove,
            below);
}

void vtkWindowCube::applyThreshold(float value)
{
    // Clamp to the current display range.
    const auto [spanLo, spanHi] = this->thresholdSpan();
    const float clamped = std::clamp(value, spanLo, spanHi);

    // Update UI widgets without triggering user-interaction signals.
    {
        const QSignalBlocker blockLine(ui->lineThreshold);
        ui->lineThreshold->setValue(visivo::thresholdValue(clamped));

        const int p = static_cast<int>(
                std::lround(100.0 * this->volumeScalePosition(clamped, spanLo, spanHi)));
        const QSignalBlocker blockSlider(ui->sliderThreshold);
        ui->sliderThreshold->setValue(p);
    }

    // Apply to the VTK pipeline. currentCubeVisibleRange must be valid at this point.
    // (Call only after applyCubeOpenResult() has set the range from real data.)
    this->applyThresholdToPipeline(static_cast<double>(clamped));
    // NOTE: does NOT call Render() — caller is responsible for the next render.
}

void vtkWindowCube::updateCube()
{
    // Read the current threshold from the UI and apply it to the pipeline + render.
    const double threshold = ui->lineThreshold->value();
    this->applyThresholdToPipeline(threshold);
    ui->vtkCube->renderWindow()->Render();
}

std::array<int, 6> vtkWindowCube::computeVisibleROI()
{
    const auto fullRoi = std::array<int, 6> { 0,
                                              std::max(0, this->remoteDatasetWidth - 1),
                                              0,
                                              std::max(0, this->remoteDatasetHeight - 1),
                                              0,
                                              std::max(0, this->remoteDatasetDepth - 1) };
    this->currentRemoteRoiThicknessExpanded = false;
    if (!this->useCameraRoiRefinement) {
        this->currentRemoteRefinementModeLabel = u"Full"_s;
        return fullRoi;
    }

    auto *renderer = ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()
            : nullptr;
    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!renderer || !cubeImage) {
        this->currentRemoteRefinementModeLabel = u"Full"_s;
        return fullRoi;
    }

    double displayedBounds[6];
    cubeImage->GetBounds(displayedBounds);
    if (!validBounds(displayedBounds)) {
        this->currentRemoteRefinementModeLabel = u"Full"_s;
        return fullRoi;
    }

    double viewportBounds[6];
    if (!computeViewportIntersectionBounds(renderer, ui->vtkCube->renderWindow(), displayedBounds,
                                           viewportBounds)) {
        this->currentRemoteRefinementModeLabel = u"Full"_s;
        return fullRoi;
    }

    double clippedBounds[6];
    for (int axis = 0; axis < 3; ++axis) {
        const int i0 = axis * 2;
        const int i1 = i0 + 1;
        clippedBounds[i0] = std::max(displayedBounds[i0], viewportBounds[i0]);
        clippedBounds[i1] = std::min(displayedBounds[i1], viewportBounds[i1]);
        if (!std::isfinite(clippedBounds[i0]) || !std::isfinite(clippedBounds[i1])
            || clippedBounds[i0] > clippedBounds[i1]) {
            this->currentRemoteRefinementModeLabel = u"Full"_s;
            return fullRoi;
        }
    }

    // The visible world range to cube voxels, through the displayed cube's
    // sampling (the identity for the full cube or a region).
    const auto convertAxis = [&](double worldMin, double worldMax, int fullSize) -> std::array<int, 2> {
        const int maxIndex = std::max(0, fullSize - 1);
        if (maxIndex <= 0 || !std::isfinite(worldMin) || !std::isfinite(worldMax)) {
            return { 0, maxIndex };
        }
        const int start = std::clamp(static_cast<int>(std::floor(this->displayToCube(worldMin))), 0, maxIndex);
        const int end = std::clamp(static_cast<int>(std::ceil(this->displayToCube(worldMax))), 0, maxIndex);
        return { std::min(start, end), std::max(start, end) };
    };

    auto x = convertAxis(clippedBounds[0], clippedBounds[1], this->remoteDatasetWidth);
    auto y = convertAxis(clippedBounds[2], clippedBounds[3], this->remoteDatasetHeight);
    auto z = convertAxis(clippedBounds[4], clippedBounds[5], this->remoteDatasetDepth);

    const auto padAxis = [](std::array<int, 2> roi, int fullSize) -> std::array<int, 2> {
        const int maxIndex = std::max(0, fullSize - 1);
        const int extent = std::max(1, roi[1] - roi[0] + 1);
        const int padding = std::max(1, static_cast<int>(std::ceil(extent * 0.1)));
        roi[0] = std::max(0, roi[0] - padding);
        roi[1] = std::min(maxIndex, roi[1] + padding);
        return roi;
    };

    x = padAxis(x, this->remoteDatasetWidth);
    y = padAxis(y, this->remoteDatasetHeight);
    z = padAxis(z, this->remoteDatasetDepth);

    qDebug().noquote()
            << QStringLiteral("[remote-roi] viewport roi before thickness safeguard x=%1..%2 y=%3..%4 z=%5..%6")
                       .arg(x[0])
                       .arg(x[1])
                       .arg(y[0])
                       .arg(y[1])
                       .arg(z[0])
                       .arg(z[1]);

    const auto enforceMinThickness = [this](std::array<int, 2> roi, int fullSize,
                                            int minExtent) -> std::array<int, 2> {
        const int maxIndex = std::max(0, fullSize - 1);
        minExtent = std::max(1, std::min(minExtent, fullSize));
        const int currentExtent = roi[1] - roi[0] + 1;
        if (currentExtent >= minExtent) {
            return roi;
        }

        const int deficit = minExtent - currentExtent;
        const int expandBefore = deficit / 2;
        const int expandAfter = deficit - expandBefore;
        roi[0] = std::max(0, roi[0] - expandBefore);
        roi[1] = std::min(maxIndex, roi[1] + expandAfter);
        const int remainingDeficit = minExtent - (roi[1] - roi[0] + 1);
        if (remainingDeficit > 0) {
            if (roi[0] == 0) {
                roi[1] = std::min(maxIndex, roi[1] + remainingDeficit);
            } else if (roi[1] == maxIndex) {
                roi[0] = std::max(0, roi[0] - remainingDeficit);
            }
        }
        return roi;
    };

    const int minViewportExtentX =
            std::max(8, std::min(this->remoteDatasetWidth, std::max(12, this->remoteDatasetWidth / 24)));
    const int minViewportExtentY =
            std::max(8, std::min(this->remoteDatasetHeight, std::max(12, this->remoteDatasetHeight / 24)));
    const int minViewportExtentZ =
            std::max(6, std::min(this->remoteDatasetDepth, std::max(10, this->remoteDatasetDepth / 24)));
    const auto originalX = x;
    const auto originalY = y;
    const auto originalZ = z;
    x = enforceMinThickness(x, this->remoteDatasetWidth, minViewportExtentX);
    y = enforceMinThickness(y, this->remoteDatasetHeight, minViewportExtentY);
    z = enforceMinThickness(z, this->remoteDatasetDepth, minViewportExtentZ);
    this->currentRemoteRoiThicknessExpanded =
            (x != originalX) || (y != originalY) || (z != originalZ);

    qDebug().noquote()
            << QStringLiteral("[remote-roi] viewport roi final x=%1..%2 y=%3..%4 z=%5..%6 thicknessExpanded=%7")
                       .arg(x[0])
                       .arg(x[1])
                       .arg(y[0])
                       .arg(y[1])
                       .arg(z[0])
                       .arg(z[1])
                       .arg(this->currentRemoteRoiThicknessExpanded);

    if (x[0] > x[1] || y[0] > y[1] || z[0] > z[1]) {
        this->currentRemoteRefinementModeLabel = u"Full"_s;
        return fullRoi;
    }

    qDebug().noquote()
            << QStringLiteral("[remote-roi] viewport roi x=%1..%2 y=%3..%4 z=%5..%6")
                       .arg(x[0])
                       .arg(x[1])
                       .arg(y[0])
                       .arg(y[1])
                       .arg(z[0])
                       .arg(z[1]);
    const std::array<int, 6> viewportRoi = { x[0], x[1], y[0], y[1], z[0], z[1] };
    this->currentRemoteRefinementModeLabel = this->currentRemoteRoiThicknessExpanded
            ? u"Viewport ROI + Min Thickness"_s
            : u"Viewport ROI"_s;
    if (cubeImage->GetScalarType() != VTK_FLOAT || cubeImage->GetNumberOfScalarComponents() != 1) {
        qDebug().noquote() << QStringLiteral("[remote-roi] content roi fallback to viewport");
        return viewportRoi;
    }

    const double visibleMin = this->currentCubeVisibleRange[0];
    const double visibleMax = this->currentCubeVisibleRange[1];
    const double visibleRange = visibleMax - visibleMin;
    const double contentThreshold =
            visibleRange > 0.0 ? (visibleMin + 0.05 * visibleRange) : visibleMin;
    qDebug().noquote()
            << QStringLiteral("[remote-roi] content threshold visibleMin=%1 visibleMax=%2 threshold=%3")
                       .arg(visibleMin, 0, 'g', 8)
                       .arg(visibleMax, 0, 'g', 8)
                       .arg(contentThreshold, 0, 'g', 8);

    int extent[6];
    cubeImage->GetExtent(extent);
    double imageOrigin[3];
    cubeImage->GetOrigin(imageOrigin);
    // The scan runs over the displayed cube's own samples: the viewport ROI
    // (cube voxels) goes to sample indices, and what the scan finds comes back
    // to cube voxels. A preview's sample i stands for cube voxel
    // displayToCube(i); a region's index is its world minus its origin.
    const auto clampAxisToExtent = [&](std::array<int, 2> roi, int axis) -> std::array<int, 2> {
        const int minExtent = extent[axis * 2];
        const int maxExtent = extent[axis * 2 + 1];
        const double o = imageOrigin[axis];
        roi[0] = std::clamp(static_cast<int>(std::floor(this->cubeToDisplay(roi[0]) - o)), minExtent, maxExtent);
        roi[1] = std::clamp(static_cast<int>(std::ceil(this->cubeToDisplay(roi[1]) - o)), minExtent, maxExtent);
        return roi;
    };
    // Half a sample's span either side of a preview sample: the cube voxels it
    // stands for (none for the cube's own voxels).
    const int sampleHalfSpan = static_cast<int>(this->m_displaySampling.scale / 2.0);
    const auto sampleToCube = [&](int index, int axis, int side, int fullSize) {
        const double cube = this->displayToCube(index + imageOrigin[axis]);
        return std::clamp(static_cast<int>(std::lround(cube)) + side * sampleHalfSpan, 0,
                          std::max(0, fullSize - 1));
    };

    auto contentX = clampAxisToExtent({ viewportRoi[0], viewportRoi[1] }, 0);
    auto contentY = clampAxisToExtent({ viewportRoi[2], viewportRoi[3] }, 1);
    auto contentZ = clampAxisToExtent({ viewportRoi[4], viewportRoi[5] }, 2);

    auto *values = static_cast<const float *>(cubeImage->GetScalarPointer());
    const int dimX = extent[1] - extent[0] + 1;
    const int dimY = extent[3] - extent[2] + 1;
    const int dimZ = extent[5] - extent[4] + 1;
    const auto linearIndex = [&](int xIdx, int yIdx, int zIdx) -> qsizetype {
        const qsizetype localX = xIdx - extent[0];
        const qsizetype localY = yIdx - extent[2];
        const qsizetype localZ = zIdx - extent[4];
        return localZ * static_cast<qsizetype>(dimX) * dimY + localY * dimX + localX;
    };

    int minContentX = contentX[1];
    int maxContentX = contentX[0];
    int minContentY = contentY[1];
    int maxContentY = contentY[0];
    int minContentZ = contentZ[1];
    int maxContentZ = contentZ[0];
    int meaningfulVoxelCount = 0;
    bool foundMeaningful = false;
    for (int zIdx = contentZ[0]; zIdx <= contentZ[1]; ++zIdx) {
        for (int yIdx = contentY[0]; yIdx <= contentY[1]; ++yIdx) {
            for (int xIdx = contentX[0]; xIdx <= contentX[1]; ++xIdx) {
                const float value = values[linearIndex(xIdx, yIdx, zIdx)];
                if (!std::isfinite(value)
                    || std::fabs(value - this->currentCubeInvisibleSentinel) <= 1e-6
                    || value < contentThreshold) {
                    continue;
                }

                foundMeaningful = true;
                ++meaningfulVoxelCount;
                minContentX = std::min(minContentX, xIdx);
                maxContentX = std::max(maxContentX, xIdx);
                minContentY = std::min(minContentY, yIdx);
                maxContentY = std::max(maxContentY, yIdx);
                minContentZ = std::min(minContentZ, zIdx);
                maxContentZ = std::max(maxContentZ, zIdx);
            }
        }
    }

    if (!foundMeaningful || minContentX > maxContentX || minContentY > maxContentY
        || minContentZ > maxContentZ) {
        qDebug().noquote() << QStringLiteral("[remote-roi] content roi fallback to viewport");
        return viewportRoi;
    }

    auto padContentAxis = [](int minValue, int maxValue, int fullSize, int minBound,
                             int maxBound) -> std::array<int, 2> {
        const int maxIndex = std::max(0, fullSize - 1);
        const int extentValue = std::max(1, maxValue - minValue + 1);
        const int padding = std::max(1, static_cast<int>(std::ceil(extentValue * 0.1)));
        return { std::max(minBound, std::max(0, minValue - padding)),
                 std::min(maxBound, std::min(maxIndex, maxValue + padding)) };
    };

    // Back to cube voxels: the first and last cube voxels the found samples stand for.
    minContentX = sampleToCube(minContentX, 0, -1, this->remoteDatasetWidth);
    maxContentX = sampleToCube(maxContentX, 0, +1, this->remoteDatasetWidth);
    minContentY = sampleToCube(minContentY, 1, -1, this->remoteDatasetHeight);
    maxContentY = sampleToCube(maxContentY, 1, +1, this->remoteDatasetHeight);
    minContentZ = sampleToCube(minContentZ, 2, -1, this->remoteDatasetDepth);
    maxContentZ = sampleToCube(maxContentZ, 2, +1, this->remoteDatasetDepth);
    contentX = padContentAxis(minContentX, maxContentX, this->remoteDatasetWidth, viewportRoi[0],
                              viewportRoi[1]);
    contentY = padContentAxis(minContentY, maxContentY, this->remoteDatasetHeight, viewportRoi[2],
                              viewportRoi[3]);
    contentZ = padContentAxis(minContentZ, maxContentZ, this->remoteDatasetDepth, viewportRoi[4],
                              viewportRoi[5]);

    const int minContentExtentX =
            std::max(4, std::min(this->remoteDatasetWidth, std::max(8, (viewportRoi[1] - viewportRoi[0] + 1) / 20)));
    const int minContentExtentY =
            std::max(4, std::min(this->remoteDatasetHeight, std::max(8, (viewportRoi[3] - viewportRoi[2] + 1) / 20)));
    const int minContentExtentZ =
            std::max(4, std::min(this->remoteDatasetDepth, std::max(6, (viewportRoi[5] - viewportRoi[4] + 1) / 20)));
    const int minMeaningfulVoxelCount = std::max(
            16,
            std::min(512, ((viewportRoi[1] - viewportRoi[0] + 1) * (viewportRoi[3] - viewportRoi[2] + 1)
                           * std::max(1, viewportRoi[5] - viewportRoi[4] + 1))
                              / 2000));
    if (meaningfulVoxelCount < minMeaningfulVoxelCount) {
        qDebug().noquote()
                << QStringLiteral("[remote-roi] content roi fallback to viewport meaningful=%1 minRequired=%2")
                           .arg(meaningfulVoxelCount)
                           .arg(minMeaningfulVoxelCount);
        return viewportRoi;
    }

    if (contentX[1] - contentX[0] + 1 < minContentExtentX
        || contentY[1] - contentY[0] + 1 < minContentExtentY
        || contentZ[1] - contentZ[0] + 1 < minContentExtentZ) {
        qDebug().noquote()
                << QStringLiteral("[remote-roi] content roi fallback to viewport extent=%1x%2x%3 min=%4x%5x%6")
                           .arg(contentX[1] - contentX[0] + 1)
                           .arg(contentY[1] - contentY[0] + 1)
                           .arg(contentZ[1] - contentZ[0] + 1)
                           .arg(minContentExtentX)
                           .arg(minContentExtentY)
                           .arg(minContentExtentZ);
        return viewportRoi;
    }

    qDebug().noquote()
            << QStringLiteral("[remote-roi] content roi x=%1..%2 y=%3..%4 z=%5..%6 meaningful=%7")
                       .arg(contentX[0])
                       .arg(contentX[1])
                       .arg(contentY[0])
                       .arg(contentY[1])
                       .arg(contentZ[0])
                       .arg(contentZ[1])
                       .arg(meaningfulVoxelCount);
    this->currentRemoteRefinementModeLabel = this->currentRemoteRoiThicknessExpanded
            ? u"Viewport + Content ROI + Min Thickness"_s
            : u"Viewport + Content ROI"_s;
    return { contentX[0], contentX[1], contentY[0], contentY[1], contentZ[0], contentZ[1] };
}

bool vtkWindowCube::requestHighResCube()
{
    if (this->usingHighResCube || this->remoteHighResCubeWatcher.isRunning()) {
        return false;
    }

    const auto roi = this->computeVisibleROI();
    // What the load will hold at its peak: the volume as it arrives (the slabs),
    // the volume assembled, and its copy on the GPU — three times the region,
    // beside whatever is already resident. A machine without that much RAM
    // was left to find out by swapping until the system killed the client
    // (a 1.9 GB cube on a laptop reached a 45 GB footprint); it is told first.
    const double roiBytes = double(roi[1] - roi[0] + 1) * double(roi[3] - roi[2] + 1)
            * double(roi[5] - roi[4] + 1) * 4.0;
    const double physical = double(hostPhysicalMemoryBytes());
    if (physical > 0.0 && 3.0 * roiBytes > physical) {
        const auto gib = [](double b) { return QString::number(b / (1024.0 * 1024.0 * 1024.0), 'f', 1); };
        qWarning().noquote() << QStringLiteral("[remote-roi] full-resolution load refused: "
                                               "needs ~%1 GiB, machine has %2 GiB")
                                        .arg(gib(3.0 * roiBytes), gib(physical));
        QMessageBox::warning(
                this, u"Full resolution"_s,
                u"This region is %1 GiB at full resolution. Loading it holds about three "
                u"times that, %2 GiB, while it arrives and is handed to the GPU, and this "
                u"machine has %3 GiB of memory.\n\nThe decimated proxy stays on screen. "
                u"Crop a region (Tools \u25b8 Crop Full Resolution), or render on a "
                u"remote backend."_s
                        .arg(gib(roiBytes), gib(3.0 * roiBytes), gib(physical)));
        // Nothing was requested, so nothing changes: whatever image is installed
        // (the proxy, or a smaller ROI loaded earlier) keeps its state, and the
        // caller that cleared a flag ahead of this call puts it back.
        return false;
    }
    // Full-resolution data replaces the preview a refined box was drawn on
    // (only once the load really starts: a refused one keeps the box).
    this->clearLod(u"Refined box removed: loading full-resolution data."_s, true);
    this->currentRemoteRoi = roi;
    qDebug().noquote()
            << QStringLiteral("[remote-roi] mode=%1 request x=%2..%3 y=%4..%5 z=%6..%7")
                       .arg(this->currentRemoteRefinementModeLabel)
                       .arg(roi[0])
                       .arg(roi[1])
                       .arg(roi[2])
                       .arg(roi[3])
                       .arg(roi[4])
                       .arg(roi[5]);
    this->setRemoteCubeDisplayState(RemoteCubeDisplayState::LoadingFullResolution);
    this->showPersistentStatusMessage(u"Loading full resolution..."_s);
    this->remoteHighResCubeWatcher.setProperty("requestId", ++this->currentRemoteHighResRequestId);
    this->remoteHighResCubeWatcher.setFuture(
            QtConcurrent::run(&fetchRemoteSubvolume, this->remoteBackendUrl, this->remoteDatasetId,
                              roi, this->remoteSessionId, this->remoteBackendToken));
    return true;
}

void vtkWindowCube::setRemoteCuttingPlaneVisible(bool visible)
{
    if (this->remoteCuttingPlaneActor)
        this->remoteCuttingPlaneActor->SetVisibility(visible ? 1 : 0);
    if (this->remoteCuttingPlaneEdgeActor)
        this->remoteCuttingPlaneEdgeActor->SetVisibility(visible ? 1 : 0);
    // The regions on it come and go with it (#343).
    this->refreshPlaneRegionOverlay();
}

void vtkWindowCube::updateRemoteCuttingPlane(int sliceIndex)
{
    // Mirror the slice index to the SSR backend so the textured plane
    // in the remote scene shows the same channel. Cheap; throttled
    // automatically by RemoteRenderWidget's in-flight gate.
    // (The render session's plane is a z plane: along x or y the local plane
    // below moves, and the session's stays at the last z channel, #524.)
    if (this->sliceAlongZ()) {
        QVariantMap cmd;
        cmd[u"type"_s]        = u"set_cutting_plane"_s;
        cmd[u"slice_index"_s] = this->clampRemoteSliceIndex(sliceIndex);
        this->sendRemoteRenderStateCommand(cmd);
    }

    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!cubeImage) {
        qDebug().noquote() << QStringLiteral("[remote-plane] preview valid=0");
        this->setRemoteCuttingPlaneVisible(false);
        return;
    }

    int extent[6];
    cubeImage->GetExtent(extent);
    if (extent[0] > extent[1] || extent[2] > extent[3] || extent[4] > extent[5]) {
        qDebug().noquote()
                << QStringLiteral("[remote-plane] invalid extent=%1,%2,%3,%4,%5,%6")
                           .arg(extent[0])
                           .arg(extent[1])
                           .arg(extent[2])
                           .arg(extent[3])
                           .arg(extent[4])
                           .arg(extent[5]);
        this->setRemoteCuttingPlaneVisible(false);
        return;
    }

    const int clampedSlice = this->clampRemoteSliceIndex(sliceIndex);
    double bounds[6];
    cubeImage->GetBounds(bounds);
    this->placeCuttingPlane(clampedSlice);
    const double z = this->remoteCuttingPlaneSource->GetOrigin()[2];
    // From the checkbox, not unconditionally on: switching the plane off and
    // then changing channel used to bring it straight back. (This also
    // refreshes the regions drawn on it.)
    this->setRemoteCuttingPlaneVisible(!this->actionShowCuttingPlane
                                       || this->actionShowCuttingPlane->isChecked());
    qDebug().noquote()
            << QStringLiteral("[remote-plane] update z=%1 bounds=%2,%3,%4,%5,%6,%7 visible=%8")
                       .arg(z, 0, 'g', 12)
                       .arg(bounds[0], 0, 'g', 12)
                       .arg(bounds[1], 0, 'g', 12)
                       .arg(bounds[2], 0, 'g', 12)
                       .arg(bounds[3], 0, 'g', 12)
                       .arg(bounds[4], 0, 'g', 12)
                       .arg(bounds[5], 0, 'g', 12)
                       .arg(this->remoteCuttingPlaneActor->GetVisibility());
    // NOTE: caller is responsible for the next Render(). We used to call Render
    // here, but all 3 callers (applyCubeOpenResult, applyRemoteSliceResult,
    // updateRemoteSliceDragFeedback) already trigger a Render immediately
    // afterwards — and during the full-res swap that internal Render was
    // firing the synchronous GPU volume upload *before* the deferred render
    // in applyCubeOpenResult, causing the macOS beach-ball.
}

void vtkWindowCube::placeCuttingPlane(int channel)
{
    // One formula for the plane and for whatever is drawn on it (the regions,
    // #343): cube pixel i, of the full-resolution slice the plane wears, is at
    // cubeToDisplay(i), and the channel at cubeToDisplay(channel). The plane
    // used to span the preview's bounds and sit at a fraction of its depth,
    // which on a strided preview put the last texel and the plane's height a
    // fraction of a sample away from where the volume shows the same voxels.
    const auto rect = visivo::regions::cuttingPlane(
            std::max(1, this->remoteDatasetWidth), std::max(1, this->remoteDatasetHeight),
            channel, this->m_displaySampling);
    if (this->sliceAlongZ()) {
        this->remoteCuttingPlaneSource->SetOrigin(rect.x0, rect.y0, rect.z);
        this->remoteCuttingPlaneSource->SetPoint1(rect.x1, rect.y0, rect.z);
        this->remoteCuttingPlaneSource->SetPoint2(rect.x0, rect.y1, rect.z);
    } else {
        // A simulation volume sliced along x or y (issue #524): the plane spans
        // the two other axes at the plane's position, texture axes as the
        // slice image has them (horizontal first).
        const auto &s = this->m_displaySampling;
        const double xa = CubeLodGeometry::toWorld(-0.5, s);
        const double xb = CubeLodGeometry::toWorld(std::max(1, this->remoteDatasetWidth) - 0.5, s);
        const double ya = CubeLodGeometry::toWorld(-0.5, s);
        const double yb = CubeLodGeometry::toWorld(std::max(1, this->remoteDatasetHeight) - 0.5, s);
        const double za = CubeLodGeometry::toWorld(-0.5, s);
        const double zb = CubeLodGeometry::toWorld(std::max(1, this->remoteDatasetDepth) - 0.5, s);
        const double at = CubeLodGeometry::toWorld(double(channel), s);
        if (m_sliceAxis == visivo::simvol::SliceAxis::Y) {
            this->remoteCuttingPlaneSource->SetOrigin(xa, at, za);
            this->remoteCuttingPlaneSource->SetPoint1(xb, at, za);
            this->remoteCuttingPlaneSource->SetPoint2(xa, at, zb);
        } else {
            this->remoteCuttingPlaneSource->SetOrigin(at, ya, za);
            this->remoteCuttingPlaneSource->SetPoint1(at, yb, za);
            this->remoteCuttingPlaneSource->SetPoint2(at, ya, zb);
        }
    }
    this->m_planeChannel = channel;
    this->remoteCuttingPlaneSource->Modified();
    this->remoteCuttingPlaneSource->Update();
    if (auto *mapper = this->remoteCuttingPlaneActor->GetMapper()) {
        mapper->Modified();
    }
    this->remoteCuttingPlaneActor->Modified();
}

void vtkWindowCube::applyCubeOpenResult(const CubeOpenStageResult &result)
{
    if (!result.cubeImageData) {
        return;
    }
    // Another cube on screen (a new preview, the full cube, a region): a
    // refined box belonged to the one it replaces, and so did its cache.
    this->clearLod(QString(), true);

    QElapsedTimer totalTimer;
    totalTimer.start();

    const auto *currentCubeImage =
            vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (currentCubeImage != result.cubeImageData.GetPointer()) {
        if (result.preSanitized) {
            // Worker thread already scanned + sanitized the volume; just adopt
            // the visible range and sentinel without re-scanning here (which
            // would freeze the UI for multi-GB cubes).
            this->currentCubeVisibleRange = result.cubeRange;
            this->currentCubeInvisibleSentinel = result.invisibleSentinel;
            this->currentCubeBlankFraction = result.blankFraction;
        } else {
            const auto sanitized = sanitizeCubeScalarsInPlace(result.cubeImageData);
            this->currentCubeVisibleRange = sanitized.visibleRange;
            this->currentCubeInvisibleSentinel = sanitized.invisibleSentinel;
            // sanitizeCubeScalarsInPlace does not compute blankFraction; the
            // preview cube is small so a single quick rescan via the fast-path
            // computeBlankFraction is acceptable.
            this->currentCubeBlankFraction = computeBlankFraction(result.cubeImageData);
        }
    }

    // The camera of a window that took over another output's view, taken before
    // the data it is relative to is replaced (put back after the refit below).
    visivo::volseries::View keptSeriesCamera;
    if (m_seriesCarry.view.valid && m_seriesCarry.view.hasCamera && !m_seriesVolumePending
        && this->remoteDatasetWidth > 0
        && result.dataExtent
                == std::array<int, 6>{ 0, this->remoteDatasetWidth - 1, 0,
                                       this->remoteDatasetHeight - 1, 0,
                                       this->remoteDatasetDepth - 1 })
        this->captureCamera3d(keptSeriesCamera);

    this->cubeDisplaySource->SetOutput(result.cubeImageData);
    this->m_localCubeScale = this->sessionValueScale();   // read in the unit shown now
    this->cubeDisplaySource->Modified();
    result.cubeImageData->Modified();
    // The volume is drawn through the default mask on this grid (#755), or the
    // copy of the grid it replaced is released.
    this->refreshMaskedVolume();
    // The occlusion radius follows the cube's size, which the swap changed.
    this->refreshCinematicLighting(/*force=*/true);
    // A lasso selection on screen was placed against the display we just replaced.
    this->refreshLassoAfterDisplaySwap();
    // …and so was any amber ROI preview box (Export Sub-Cube / Mask 3-D / noise).
    this->refreshRegionPreviewAfterDisplaySwap();
    // …and so was the 3-D pick marker.
    this->refreshPick3dMarkerAfterDisplaySwap();
    // …and so was a clip box followed from the headset (issue #238).
    if (this->m_headsetCropping)
        this->applyHeadsetClip();
    // The surface on screen was made from the data this swap replaces (another sampling,
    // or the same cube in another unit): out of sight until the new one arrives, but the
    // mode is not undone, and the volume does not stand in for it (applyCube3dMode, below).
    // A swap made in Volume mode leaves nothing to wait for: the surface is dropped, so a
    // later switch to Isosurface shows the volume until the new surface is made.
    // A compute started on the data before the swap must not be drawn when it ends, nor
    // stand in the way of the one after it (the duplicate check skips an equal request).
    this->cancelIsosurfaceCompute();
    if (ui->actionIsosurface->isChecked() && this->isosurfaceMeshHeld()) {
        this->m_isoStale = true;
        for (vtkActor *surface : this->isoSurfaceActors())
            surface->SetVisibility(0);
        this->updateDataStatePanel();   // nothing sampled is on screen meanwhile
    } else {
        this->discardIsosurface();
    }
    // Fields added to the box (issue #525) are read again on the grid now drawn.
    this->fieldsFollowMainCube();
    if (result.momentImageData) {
        this->momentDisplaySource->SetOutput(result.momentImageData);
        this->momentDisplaySource->Modified();
        LutScale::setRange(this->lutMoment, this->m_sliceScaleMode,
                           result.momentRange[0], result.momentRange[1]);
        // Moment range changed → its colorbar labels may widen the gutter; re-fit
        // only if it actually changed (§3.0b).
        this->layout2dPaneFor(/*slice=*/false, /*force=*/false);
    }
    if (auto *mapper = this->volume->GetMapper()) {
        mapper->Modified();
    }
    if (this->currentIsosurfaceActor && this->currentIsosurfaceActor->GetMapper()) {
        this->currentIsosurfaceActor->GetMapper()->Modified();
    }

    const int clampedSlice = this->clampRemoteSliceIndex(ui->spinSlice->value() - 1);
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply clamp slice index: %1 ms").arg(
                       totalTimer.elapsed());

    QElapsedTimer sliderSyncTimer;
    sliderSyncTimer.start();
    {
        const QSignalBlocker blockSlider(ui->sliderSlice);
        const QSignalBlocker blockSpin(ui->spinSlice);
        const int maxSliceValue = std::max(1, this->remoteSliceCount());
        ui->sliderSlice->setMaximum(maxSliceValue);
        ui->spinSlice->setMaximum(maxSliceValue);
        ui->sliderSlice->setValue(clampedSlice + 1);
        ui->spinSlice->setValue(clampedSlice + 1);
    }
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply slider/spin sync: %1 ms").arg(
                       sliderSyncTimer.elapsed());

    QElapsedTimer cubeFieldsTimer;
    cubeFieldsTimer.start();
    {
        visivo::CubeGridStats grid;
        grid.range = this->currentCubeVisibleRange;
        if (result.meanRmsKnown) {
            grid.meanRms = std::array<double, 2>{ result.cubeMean, result.cubeRms };
            // A full-resolution grid is the whole cube unless it is a camera
            // ROI. (A cube with no backend geometry is taken whole.)
            const std::array<int, 6> whole{ 0, this->remoteDatasetWidth - 1,
                                            0, this->remoteDatasetHeight - 1,
                                            0, this->remoteDatasetDepth - 1 };
            grid.wholeCube = this->remoteDatasetWidth <= 0 || result.dataExtent == whole;
        }
        this->m_cubeGridStats = grid;
    }
    this->refreshCubeStatRows();
    this->setSpectralReadout(clampedSlice);
    this->refreshSpectralAxisUi();
    this->updateChannelCursors(clampedSlice);   // the spin box above was written under a blocker
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply cube UI fields: %1 ms").arg(
                       cubeFieldsTimer.elapsed());
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply data+ui sync: %1 ms").arg(totalTimer.elapsed());

    QElapsedTimer cameraTimer;
    cameraTimer.start();
    auto cubeRenderer = ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer();
    QElapsedTimer cubeFitTimer;
    cubeFitTimer.start();
    // A window that took over another output's view keeps the camera it was given
    // across the full-resolution load of the whole cube: the refit would recentre
    // it and may change the zoom. It is kept relative to the data (the preview and
    // the full cube have another sampling, so raw coordinates would not carry), and
    // put back against the new data. A camera-ROI or refined-box load frames its
    // own crop, as it always did.
    const bool cameraAsCarried = this->localViewCamera() == this->m_carriedCamera;
    this->refitLoadedCube(cubeRenderer, result.cubeImageData);
    if (keptSeriesCamera.hasCamera)
        this->applySeriesCamera3d(keptSeriesCamera, /*render=*/false);
    // A refit is not a turn of the user's: the session's own answer, still on
    // its way after a switch back, may replace it.
    if (cameraAsCarried)
        this->m_carriedCamera = this->localViewCamera();
    this->applyCameraForLocal();   // a switch back from Remote waited for this cube
    cubeRenderer->ResetCameraClippingRange();
    // A refit for new data is not a camera move to share (#338): a camera-ROI
    // or refined-box load frames its own crop, and sending that would pull
    // every linked window off the view it shows.
    this->m_linkCameraTracker.adopt(this->cubeCameraPose());
    // Keep the 3D WCS axes (if the user enabled them) aligned with the new
    // cube bounds and WCS range. No-op when the actor hasn't been created yet.
    if (this->wcs3dAxesActor) {
        this->refresh3dWcsAxes();
    }
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply cube clipping sync: %1 ms").arg(
                       cubeFitTimer.elapsed());

    auto sliceRenderer = this->sliceWin->GetRenderers()->GetFirstRenderer();
    // Slice camera is fit when a remote slice tile is applied (applyRemoteSliceResult).

    QElapsedTimer sliceClipTimer;
    sliceClipTimer.start();
    sliceRenderer->ResetCameraClippingRange();
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply slice clipping sync: %1 ms").arg(
                       sliceClipTimer.elapsed());

    auto momentRenderer = this->momentWin->GetRenderers()->GetFirstRenderer();
    QElapsedTimer momentClipTimer;
    momentClipTimer.start();
    momentRenderer->ResetCameraClippingRange();
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply moment clipping sync: %1 ms").arg(
                       momentClipTimer.elapsed());
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply camera sync: %1 ms").arg(cameraTimer.elapsed());

    QElapsedTimer imgFieldsTimer;
    imgFieldsTimer.start();
    if (result.momentImageData) {
        ui->lineImgMin->setText(fmtStat(result.momentRange[0]));
        ui->lineImgMax->setText(fmtStat(result.momentRange[1]));
        double mean, rms;
        computeImageStats(result.momentImageData, mean, rms);
        ui->lineImgMean->setText(fmtStat(mean));
        this->updateSliceStatsCaption();
        ui->lineImgRms->setText(fmtStat(rms));
        this->updateLUTCustomizer();
    }
    if (this->probeModeActive && this->probeValid) {
        this->refreshProbeOverlay();
        auto *currentImage = this->viewingSlice()
                ? vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0))
                : vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
        this->updateProbeReadout(currentImage);
    }
    qDebug().noquote()
            << QStringLiteral("[perf][cube] apply image UI fields: %1 ms").arg(
                       imgFieldsTimer.elapsed());

    // The mode itself (not applyCube3dMode, which leaves Volume mode alone): the volume is
    // added here the first time, and in Isosurface mode the surface held stays in its place.
    this->setCubeRenderModeLocally(ui->actionIsosurface->isChecked());
    {
        // NOTE: do NOT call updateRemoteCuttingPlane() here — it triggers a
        // synchronous Render(), which would be the *first* render with the new
        // volume data and would block the UI thread on the GPU texture upload.
        // It is deferred into the singleShot below so the upload happens after
        // the event loop has had a chance to pump pending UI events.
        if (ui->actionIsosurface->isChecked()) {
            const double threshold = ui->lineThreshold->value();
            qDebug().noquote()
                    << QStringLiteral("[remote-iso] block range=%1..%2 threshold=%3")
                               .arg(this->currentCubeVisibleRange[0], 0, 'g', 8)
                               .arg(this->currentCubeVisibleRange[1], 0, 'g', 8)
                               .arg(threshold, 0, 'g', 8);
            // Levels (issue #526) do not use the threshold: a level outside the
            // block is reported when its surface is missing.
            if (!this->isoLevelsActive()
                && (threshold < this->currentCubeVisibleRange[0]
                    || threshold > this->currentCubeVisibleRange[1])) {
                qDebug().noquote()
                        << QStringLiteral("[remote-iso] recompute skipped threshold outside current ROI range");
                this->persistentStatusActive = false;
                this->statusMessageClearTimer.stop();
                this->statusBar()->showMessage(
                        u"Isosurface threshold is outside the current ROI data range (%1 .. %2)."_s
                                .arg(this->currentCubeVisibleRange[0], 0, 'g', 6)
                                .arg(this->currentCubeVisibleRange[1], 0, 'g', 6),
                        5000);
                {
                    const QSignalBlocker blockIso(ui->actionIsosurface);
                    const QSignalBlocker blockVolume(ui->actionVolume);
                    ui->actionIsosurface->setChecked(false);
                    ui->actionVolume->setChecked(true);
                }
                this->discardIsosurface();
                this->setCubeRenderModeLocally(false);
            } else {
                // Push the isosurface recompute well after the GPU has settled
                // from the volume upload below, so the iso compute does not
                // pile on top of the swap stall (C). 500 ms + 150 ms debounce.
                QTimer::singleShot(500, this, [this]() {
                    if (ui->actionIsosurface->isChecked()) {
                        this->scheduleIsosurfaceRecompute();
                    }
                });
            }
        }
    }
    cubeRenderer->Modified();
    ui->vtkCube->renderWindow()->Modified();

    // Keep the 3D WCS axes (if visible) in sync with the new cube bounds.
    if (this->wcs3dAxesActor && this->actionShow3dWcsAxes
        && this->actionShow3dWcsAxes->isChecked()) {
        this->refresh3dWcsAxes();
    }

    // Defer the final renders by one event-loop tick (B). The data swap above
    // is cheap; the cost is the GPU volume upload that happens on the next
    // Render(). Letting the event loop pump first means pending UI events
    // (paint, status updates, cursor) are processed before the GPU stall,
    // so the transition no longer feels like a freeze of the whole app.
    QTimer::singleShot(50, this, [this, clampedSlice]() {
        this->updateRemoteCuttingPlane(clampedSlice);
        // Pump pending paint / status updates BEFORE the cube Render(), so
        // "Loading full resolution..." and any other UI changes are visible
        // before the synchronous GPU volume upload below blocks the thread.
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

        QElapsedTimer renderTimer;
        renderTimer.start();
        // First Render with the new volume — this is the actual GPU texture
        // upload. Inherently synchronous in vtkGPUVolumeRayCastMapper. Kept
        // as a canary timer so future regressions on volume-upload cost are
        // visible in logs.
        ui->vtkCube->renderWindow()->Render();
        qDebug().noquote()
                << QStringLiteral("[perf][cube] apply cube Render (GPU upload): %1 ms")
                           .arg(renderTimer.elapsed());

        this->active2dWin()->Render();
        this->requestRemoteSlice(clampedSlice);
    });
    qDebug().noquote() << QStringLiteral("[perf][cube] apply total (sync): %1 ms").arg(
            totalTimer.elapsed());
    // A full-resolution or ROI cube replaced the one the caption counted.
    this->updateThresholdShare(ui->lineThreshold->value());
}

void vtkWindowCube::startRemotePreviewLoad()
{
    this->showPersistentStatusMessage(u"Loading preview..."_s);
    this->m_deferredPreview.reset();   // superseded by this request
    this->m_previewInNewUnit = false;   // reloadInShownUnit() says so after
    this->remotePreviewWatcher.setProperty("requestId", ++this->currentRemotePreviewRequestId);
    // Adaptive preview downsample — target the user's PreviewTargetMb
    // setting (default 100 MB). For a small cube this comes out to
    // factor 1 (the preview IS the full data); for an SKA-scale cube
    // it can reach 30-60 per axis and we still hit the target. See
    // computePreviewDownsample() docstring for the math.
    // Use a short-lived Settings instance pointed at the canonical
    // workDir (matches MainWindow's construction at startup); this
    // reads from the same Cube/preview_target_mb key the dialog
    // would write to once we wire the UI.
    const QString workDir = QDir::home().absoluteFilePath(qApp->applicationName());
    Settings settings(workDir);
    const int targetMb = settings.getPreviewTargetMb();
    const int downsample = computePreviewDownsample(
            this->remoteDatasetWidth,
            this->remoteDatasetHeight,
            this->remoteDatasetDepth,
            static_cast<double>(targetMb));
    this->m_previewStride = std::max(1, downsample);
    qDebug().noquote() << QStringLiteral(
            "[preview-debug] launching fetcher requestId=%1 url=%2 dataset=%3 "
            "cube=%4x%5x%6 target=%7MB downsample=%8")
                                  .arg(this->currentRemotePreviewRequestId)
                                  .arg(this->remoteBackendUrl)
                                  .arg(this->remoteDatasetId)
                                  .arg(this->remoteDatasetWidth)
                                  .arg(this->remoteDatasetHeight)
                                  .arg(this->remoteDatasetDepth)
                                  .arg(targetMb)
                                  .arg(downsample);
    this->remotePreviewWatcher.setFuture(
            QtConcurrent::run(&fetchRemotePreview, this->remoteBackendUrl, this->remoteDatasetId,
                              downsample, this->remoteSessionId, this->remoteBackendToken));
    qDebug().noquote() << QStringLiteral("[preview-debug] setFuture returned, isRunning=%1")
                                  .arg(this->remotePreviewWatcher.isRunning());
}

void vtkWindowCube::updateSlice()
{
    // Debounce ALL slice-change paths (slider drag, spinbox arrows,
    // mouse wheel on slider, ChannelOverlay scrubber) through the same
    // 300 ms timer. Previously this method called requestRemoteSlice
    // immediately on every spinSlice valueChanged, bypassing the debounce
    // entirely — a mouse-wheel scroll over 50 channels generated 50
    // separate POSTs, saturating the SSH tunnel for ~5-10 s of pure
    // wasted bandwidth before the user's intended slice arrived.
    //
    // For paths that should be IMMEDIATE (typed value, animation tick,
    // programmatic) callers can still bypass the debounce by stopping
    // the timer and calling requestRemoteSlice() directly — see the
    // existing animation handlers.
    const int slice = ui->spinSlice->value() - 1;
    // Apply the visual cutting-plane feedback synchronously so the
    // user sees the new slice position move during the debounce window
    // — only the network fetch is delayed.
    this->updateRemoteSliceDragFeedback(slice);
    if (this->tryApplyCachedRemoteSlice(slice)) {
        this->remoteSliceDebounceTimer.stop();
        return;
    }
    this->pendingRemoteSliceIndex = slice;
    this->remoteSliceDebounceTimer.start(remoteSliceDebounceDelayMs);
}

























void vtkWindowCube::updateMomentProvenancePanel()
{
    // §3.0b (d): the full moment provenance lives in Inspector › Parameters (fed
    // via the registered product's params). The status line carries only the
    // short summary of the product in the ACTIVE pane (issue #404).
    updateActiveProductSummary();
}

void vtkWindowCube::updateActiveProductSummary()
{
    if (!this->momentProvenanceLabel)
        return;
    // A map or the PV diagram: a spectrum's header already says what it is.
    QString productId;
    if (m_activePane >= 0 && m_activePane < 4
        && m_slots[m_activePane].view.kind == ViewId::Product) {
        const QString pid = m_slots[m_activePane].view.productId;
        if (m_products2d.contains(pid) || pvWidgetFor(pid))
            productId = pid;
    }
    const AnalysisProduct p = productId.isEmpty() ? AnalysisProduct()
                                                  : ProductRegistry::instance().product(productId);
    if (p.productId.isEmpty()) {
        this->momentProvenanceLabel->clear();
        this->momentProvenanceLabel->setToolTip(QString());
        this->momentProvenanceLabel->hide();
        return;
    }
    const QString label =
            p.label.isEmpty() ? viewTitle(PaneView{ ViewId::Product, productId }) : p.label;
    // A long recipe (an RM map over a region) must not push the readouts off the
    // bar: elided, with the whole of it in the tooltip.
    // The label is capped too, so the readouts to its left keep their place.
    constexpr int kSummaryMaxWidth = 420;
    constexpr int kSummaryPadding = 12;   // the stylesheet's padding-left, and a margin
    this->momentProvenanceLabel->setMaximumWidth(kSummaryMaxWidth);
    this->momentProvenanceLabel->setText(this->momentProvenanceLabel->fontMetrics().elidedText(
            visivo::productSummary(label, p.params), Qt::ElideMiddle,   // the unit at the end stays
            kSummaryMaxWidth - kSummaryPadding));
    // Everything the recipe holds, for the hover; Inspector › Parameters has it too.
    QStringList lines;
    for (auto it = p.params.constBegin(); it != p.params.constEnd(); ++it)
        lines << u"%1: %2"_s.arg(it.key(), it.value().toString());
    this->momentProvenanceLabel->setToolTip(lines.join(u'\n'));
    this->momentProvenanceLabel->show();
}

void vtkWindowCube::updateSanityPanel()
{
    if (!m_uiAssembler)
        return;

    // blankFraction is cached from the worker-thread sanitization, so this
    // method runs in O(1) — no per-call rescan of the (possibly multi-GB) cube.
    const auto report = buildCubeSanityReport(this->remoteDatasetCtype, this->remoteDatasetCunit,
                                              this->remoteDatasetCrval, this->remoteDatasetCrpix,
                                              this->remoteDatasetCdelt,
                                              visivo::plutoview::isCartesianViewPath(this->filepath)
                                                      ? 0.0   // NaN outside the run's domain, by design
                                                      : this->currentCubeBlankFraction);
    CubeUiAssembler::SanityStatusData d;
    d.text    = report.summary;
    d.tooltip = report.details;
    m_uiAssembler->updateSanityStatus(d);
}

void vtkWindowCube::updateWcsStatusIndicator()
{
    if (!m_uiAssembler)
        return;

    if (this->remoteWcsStatus.compare(u"ok"_s, Qt::CaseInsensitive) == 0) {
        m_uiAssembler->updateWcsStatus({false, {}, {}, {}});
        this->wcsDiagnosticPublished = false;
        return;
    }

    const bool degraded = this->remoteWcsStatus.compare(u"degraded"_s, Qt::CaseInsensitive) == 0;
    const QString message =
            this->remoteWcsWarningMessage.isEmpty()
            ? (degraded ? u"Remote cube opened with degraded WCS metadata."_s
                        : u"Remote cube opened with sanitized WCS metadata."_s)
            : this->remoteWcsWarningMessage;

    CubeUiAssembler::WcsStatusData d;
    d.visible    = true;
    d.text       = degraded ? u"WCS degraded"_s : u"WCS repaired"_s;
    d.styleSheet = degraded
            ? u"QLabel { padding-left: 8px; font-weight: 700; color: #b54708; }"_s
            : u"QLabel { padding-left: 8px; font-weight: 600; color: #9a6700; }"_s;
    d.tooltip    = message;
    m_uiAssembler->updateWcsStatus(d);

    if (!this->wcsDiagnosticPublished) {
        DiagnosticsManager::instance()->publish(
                DiagnosticsLevel::Warning,
                DiagnosticsCategory::WCS, QStringLiteral("vtkWindowCube"), message,
                this->remoteDatasetId, this->remoteSessionId, QStringLiteral("dataset-open"));
        this->wcsDiagnosticPublished = true;
    }
    this->updateInfoStatsPage();
}

void vtkWindowCube::updateDataStatePanel()
{
    if (!m_uiAssembler)
        return;

    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    QString representation;
    {
        const std::array<int, 6> fullExtent = { 0,
                                                std::max(0, this->remoteDatasetWidth - 1),
                                                0,
                                                std::max(0, this->remoteDatasetHeight - 1),
                                                0,
                                                std::max(0, this->remoteDatasetDepth - 1) };
        switch (this->remoteCubeDisplayState) {
        case RemoteCubeDisplayState::Preview:
            // Which preview (#320): "Preview: block means, pyramid level 3".
            representation = this->m_previewStride > 1
                    ? CubeLodStatus::previewText(this->m_previewSource, this->m_previewLevel,
                                                 this->m_previewStride)
                    : u"Preview proxy"_s;
            break;
        case RemoteCubeDisplayState::LoadingFullResolution:
            representation = u"Preview -> full loading"_s;
            break;
        case RemoteCubeDisplayState::FullResolution:
            representation = (this->usingHighResCube && this->currentRemoteRoi != fullExtent)
                    ? u"ROI / subvolume"_s
                    : u"Full resolution"_s;
            break;
        }
    }
    const QString refinement = this->currentRemoteRefinementModeLabel;

    const QString loadedBounds = formatCubeBoundsSummary(cubeImage);
    const QString datasetBounds =
            u"x=0..%1 y=0..%2 z=0..%3"_s.arg(std::max(0, this->remoteDatasetWidth - 1))
                    .arg(std::max(0, this->remoteDatasetHeight - 1))
                    .arg(std::max(0, this->remoteDatasetDepth - 1));
    const QString degenerateSummary = this->remoteDegenerateAxesSummary;

    // Compact badge: where the 3-D view is drawn + resolution state + refinement
    // mode. The data's origin (which backend holds it, on this machine or remote)
    // is in the tooltip: in the badge it read as the rendering mode.
    const QString drawn = this->m_effectiveRenderMode == RenderMode::Remote
            ? u"Remote"_s
            : (!this->m_remoteQueueStatus.isEmpty() ? u"Local, queued for remote"_s
                                                    : u"Local"_s);
    // A sampled isosurface is what the 3-D view shows, whatever the data's
    // resolution: its step takes that word's place (#1124).
    const QString surface = this->isoSamplingOnScreen();
    QString shown = representation;
    if (!surface.isEmpty()) {
        shown = this->remoteCubeDisplayState == RemoteCubeDisplayState::LoadingFullResolution
                ? representation + u" \u00b7 "_s + surface
                : surface;
    }
    QString badge = u"%1 \u00b7 %2"_s.arg(drawn, shown);
    if (this->useCameraRoiRefinement) {
        badge += u" \u00b7 ROI"_s;
    }
    // The plane of each axis the cube does not show, so "Q" is never mistaken for "I".
    QStringList extraShort;
    for (const visivo::ExtraAxis &axis : std::as_const(m_extraAxes))
        extraShort << visivo::describeExtraAxisShort(axis);
    if (!extraShort.isEmpty())
        badge += u" \u00b7 "_s + extraShort.join(u", "_s);
    if (!degenerateSummary.isEmpty()) {
        badge += u" \u26a0"_s; // warning sign — collapsed axes
    }

    // Full provenance in tooltip.
    QString tip =
            u"3-D view drawn: %8\n%1\nResolution: %2\nRefinement: %3\n"
            u"Loaded: %4\nDataset: %5\nWCS frame: %6\nSpectral axis: %7\n"
            u"Probe/profile: loaded block only"_s
                    .arg(CubeLodStatus::dataOriginText(this->backendIsLocal()), representation,
                         refinement, loadedBounds, datasetBounds,
                         this->currentWcsFrameLabel(), this->spectralAxisTitle(),
                         this->m_effectiveRenderMode == RenderMode::Remote
                                 ? u"on the backend's GPU"_s
                                 : u"on this machine"_s);
    if (!degenerateSummary.isEmpty()) {
        tip += u"\n\u26a0 Collapsed axes: %1"_s.arg(degenerateSummary);
    }
    if (!m_extraAxes.isEmpty()) {
        tip += u"\nShowing: %1 (the other planes are not in this window)"_s.arg(
                visivo::describeExtraAxes(m_extraAxes));
    }
    if (!surface.isEmpty()) {
        tip += u"\nIsosurface: %1"_s.arg(CubeLodStatus::surfaceSamplingMessage(
                this->m_isoStride, this->m_isoSampledFor, this->isoLevelsActive()));
    }
    // A refined box over the preview (#321).
    if (!this->m_lodStatus.isEmpty()) {
        badge += u" \u00b7 refined box"_s;
        tip += u"\n"_s + this->m_lodStatus;
    }

    CubeUiAssembler::DataStateUiData d;
    d.text    = badge;
    d.tooltip = tip;
    m_uiAssembler->updateDataState(d);
    this->updateInfoStatsPage();
}


QString vtkWindowCube::isoSamplingOnScreen() const
{
    const bool rayTraced = this->m_rtView && this->m_renderStack
            && this->m_renderStack->currentWidget() == this->m_rtView;
    const bool onScreen = this->m_isosurfaceDrawn && !this->m_isoStale && this->m_show3dRendering
            && this->m_effectiveRenderMode != RenderMode::Remote && !rayTraced;
    return onScreen ? CubeLodStatus::surfaceSamplingText(this->m_isoStride) : QString();
}

void vtkWindowCube::set2dWcsOverlayVisible(bool visible)
{
    // Legend actors require local AstroUtils (not available in backend mode); always use overlay axes.
    this->legendSlice->SetVisibility(false);
    this->legendMoment->SetVisibility(false);
    this->sliceOverlayXAxis->SetVisibility(visible);
    this->sliceOverlayYAxis->SetVisibility(visible);
    this->sliceOverlayXTitleActor->SetVisibility(visible);
    this->sliceOverlayYTitleActor->SetVisibility(visible);
    this->momentOverlayXAxis->SetVisibility(visible);
    this->momentOverlayYAxis->SetVisibility(visible);
    this->momentOverlayXTitleActor->SetVisibility(visible);
    this->momentOverlayYTitleActor->SetVisibility(visible);
    for (const auto &actor : this->sliceOverlayXTickActors) {
        if (actor) {
            actor->SetVisibility(visible);
        }
    }
    for (const auto &actor : this->sliceOverlayYTickActors) {
        if (actor) {
            actor->SetVisibility(visible);
        }
    }
    for (const auto &actor : this->momentOverlayXTickActors) {
        if (actor) {
            actor->SetVisibility(visible);
        }
    }
    for (const auto &actor : this->momentOverlayYTickActors) {
        if (actor) {
            actor->SetVisibility(visible);
        }
    }
    // §3.2 B3: product panes render into their own Pane2DView — propagate the toggle.
    for (int i = 0; i < 4; ++i)
        if (m_paneViews[i])
            m_paneViews[i]->setWcsAxesVisible(visible);
}













void vtkWindowCube::showPersistentStatusMessage(const QString &text, int minDurationMs)
{
    this->statusMessageClearTimer.stop();
    this->persistentStatusActive = true;
    this->statusMessageMinDurationMs = minDurationMs;
    this->statusMessageElapsed.restart();
    this->statusBar()->showMessage(text);
}

void vtkWindowCube::clearPersistentStatusMessage()
{
    // Whatever reason the bar is being cleared for, a slice error that was on it
    // is gone with the message - the flag must not outlive what it protects.
    this->m_sliceErrorOnStatusBar = false;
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

void vtkWindowCube::thresholdSliderChanged(int action)
{
    Q_UNUSED(action);
    this->m_userSetThreshold = true;
    const int p = ui->sliderThreshold->sliderPosition();
    // The slider runs along the volume's scale (linear unless chosen otherwise).
    const auto [lo, hi] = this->thresholdSpan();
    const float threshold = static_cast<float>(this->volumeScaleValue(0.01 * p, lo, hi));
    ui->lineThreshold->setValue(visivo::thresholdValue(threshold));
    if (this->m_volumeBlendMode == visivo::volramp::kMinIntensityBlend)
        this->m_minipThreshold.userSet(threshold);
    this->updateCube();
}

void vtkWindowCube::thresholdLineChanged()
{
    // editingFinished also fires on Enter or leaving the field without an
    // edit: only an edit makes the threshold the user's. Without one nothing
    // changed, and a remote session keeps the backend's threshold.
    const bool wasEdited = ui->lineThreshold->isModified();
    if (wasEdited)
        this->m_userSetThreshold = true;
    else if (!this->m_userSetThreshold)
        return;
    const auto [lo, hi] = this->thresholdSpan();
    const float threshold = std::clamp(static_cast<float>(ui->lineThreshold->value()), lo, hi);
    ui->lineThreshold->setValue(visivo::thresholdValue(threshold));
    const int p = static_cast<int>(std::lround(100.0 * this->volumeScalePosition(threshold, lo, hi)));
    ui->sliderThreshold->setValue(p);
    // Only an edit makes it the user's MinIP threshold (a value put in by code, such
    // as an undo, is not).
    if (this->m_volumeBlendMode == visivo::volramp::kMinIntensityBlend && wasEdited)
        this->m_minipThreshold.userSet(threshold);
    this->updateCube();
}

void vtkWindowCube::sliceSliderChanged(int action)
{
    Q_UNUSED(action);
    if (this->cubeOpenWatcher.isRunning() || this->remotePreviewWatcher.isRunning()) {
        const QSignalBlocker blockSpin(ui->spinSlice);
        ui->spinSlice->setValue(ui->sliderSlice->sliderPosition());
        return;
    }

    const int sliderValue = ui->sliderSlice->sliderPosition();
    if (ui->sliderSlice->isSliderDown()) {
        const QSignalBlocker blockSpin(ui->spinSlice);
        ui->spinSlice->setValue(sliderValue);
        const int sliceIndex = sliderValue - 1;
        this->updateRemoteSliceDragFeedback(sliceIndex);
        if (this->tryApplyCachedRemoteSlice(sliceIndex)) {
            this->remoteSliceDebounceTimer.stop();
            return;
        }

        this->pendingRemoteSliceIndex = sliceIndex;
        this->remoteSliceDebounceTimer.start(remoteSliceDebounceDelayMs);
        return;
    }

    ui->spinSlice->setValue(sliderValue);
    // updateSlice is called by spinSlice
}

void vtkWindowCube::sliceSpinChanged(int value)
{
    if (this->cubeOpenWatcher.isRunning() || this->remotePreviewWatcher.isRunning()) {
        const QSignalBlocker blockSlider(ui->sliderSlice);
        ui->sliderSlice->setValue(value);
        return;
    }

    ui->sliderSlice->setValue(value);
    this->remoteSliceDebounceTimer.stop();
    this->updateSlice();
}

void vtkWindowCube::changeLegendWCS()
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
    this->requestWcsOverlayRender();
    this->refresh3dWcsAxesIfShown();
}

void vtkWindowCube::showLUTCustomizer()
{
    if (this->openLutPanelFor(LutPanelTarget::Slice))
        return;
    if (!this->lutCustomizer) {
        this->lutCustomizer = new LUTCustomizerDialog(this);
        QObject::connect(this->lutCustomizer, &LUTCustomizerDialog::lutUpdated, this,
                         [this]() {
                             if (!this->lutCustomizer)
                                 return;
                             // The window holds what it applies: no rebinding under it.
                             const QScopedValueRollback<bool> editing(this->m_sliceLutDialogEditing,
                                                                      true);
                             this->onSliceLutEdited(this->lutCustomizer->editor());
                         });
    }

    this->updateLUTCustomizer();
    this->lutCustomizer->show();
    this->lutCustomizer->raise();
    this->lutCustomizer->activateWindow();
}

void vtkWindowCube::updateLUTCustomizer()
{
    this->bindLutPanel(/*force=*/true, LutPanelTarget::Slice);
    if (!this->lutCustomizer) {
        return;
    }

    // STEP6-P4: capture which LUT the dialog targets NOW (its callback fires later, when
    // viewingSlice() may differ) so only a genuine slice edit broadcasts to linked peers.
    this->m_lutCustomizerTargetsSlice = this->viewingSlice();
    if (this->m_lutCustomizerTargetsSlice) {
        this->lutCustomizer->init(
                vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0)),
                this->lutSlice, this->m_sliceScaleMode, this->m_sliceScaleGamma);
    } else {
        this->lutCustomizer->init(
                vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0)),
                this->lutMoment, this->m_sliceScaleMode, this->m_sliceScaleGamma);
    }
    this->refreshValueUnits();
}

void vtkWindowCube::rebindSliceLutEditors()
{
    // The docked panel (it holds off during its own edit), then the floating window:
    // only the one opened on the slice, on a moment map it edits that map's table.
    this->bindLutPanel(/*force=*/true, LutPanelTarget::Slice);
    if (this->m_sliceLutDialogEditing || !this->lutCustomizer || !this->lutCustomizer->isVisible()
        || !this->m_lutCustomizerTargetsSlice)
        return;
    this->lutCustomizer->init(
            vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0)),
            this->lutSlice, this->m_sliceScaleMode, this->m_sliceScaleGamma);
}

void vtkWindowCube::showLUTCustomizer3D()
{
    if (this->openLutPanelFor(LutPanelTarget::Volume))
        return;
    if (!this->lutCustomizer3D) {
        this->lutCustomizer3D = new LUTCustomizerDialog(this);
        QObject::connect(this->lutCustomizer3D, &LUTCustomizerDialog::lutUpdated, this,
                         [this]() {
                             if (this->lutCustomizer3D)
                                 this->onVolumeLutEdited(this->lutCustomizer3D->editor());
                         });
    }

    this->bindVolumeLutEditor(this->lutCustomizer3D->editor());
    this->refreshValueUnits();
    this->lutCustomizer3D->show();
    this->lutCustomizer3D->raise();
    this->lutCustomizer3D->activateWindow();
}

void vtkWindowCube::onSliceLutEdited(LUTCustomizerWidget *editor)
{
    // Remember the chosen stretch so reopening the dialog
    // and colormap swaps keep it.
    this->m_sliceScaleMode = editor->scaleMode();
    this->m_sliceScaleGamma = editor->scaleGamma();
    // Adopt the colormap the dialog just applied (it renamed the
    // slice LUT) so the DISPLAY combo + a later scale change don't
    // rebuild lutSlice with a stale name. Key on the dialog's
    // captured target, not the (non-modal, Product-inclusive)
    // viewingSlice() — else a slice-bound Apply after switching panes
    // would leave m_activeSliceLutName stale and broadcast the old
    // colormap.
    if (this->m_lutCustomizerTargetsSlice && this->lutSlice) {
        if (editor->rangeEdited()) {
            this->m_backdropRangeFollows = false;   // a range chosen for the map on the slice
        } else {
            // A new stretch may have floored the range: the editor did that, not the user.
            const double *r = this->lutSlice->GetTableRange();
            this->m_backdropInstalledRange = { r[0], r[1] };
        }
        const std::string nm = this->lutSlice->GetObjectName();
        if (!nm.empty())
            this->m_activeSliceLutName = QString::fromStdString(nm);
        // STEP6-P4: the customizer rebuilt lutSlice via LutScale::build,
        // WITHOUT re-applying m_sliceInvert — re-run applySliceLutByName so
        // the sender's slice LUT matches (scale+gamma+invert) what it
        // broadcasts, and broadcast the slice colour once through it. Only
        // when the dialog actually targets the SLICE (it also edits the
        // moment LUT); the captured target is reliable, viewingSlice() is
        // not (non-modal; true for a Product pane).
        this->applySliceLutByName(this->m_activeSliceLutName);
    }
    this->renderImage();
    updateDisplaySectionForActivePane();   // resync the DISPLAY combo
    this->syncSliceHistogram(/*resample=*/false);   // the editor may have moved the range
}

void vtkWindowCube::onVolumeLutEdited(LUTCustomizerWidget *editor)
{
    // lutVolume was already updated and rebuilt by the dialog.
    // Remember the stretch, then re-derive the CTF from the
    // (already-stretched) member LUT and re-render.
    const bool scaleChanged =
            this->m_volumeScaleMode != editor->scaleMode()
            || this->m_volumeScaleGamma
                       != editor->scaleGamma();
    this->m_volumeScaleMode = editor->scaleMode();
    this->m_volumeScaleGamma = editor->scaleGamma();
    // A stretch chosen here is the user's: the masked view's Sqrt does not replace it.
    if (scaleChanged)
        this->m_defaultScalePlain = false;
    // The editor rewrites the table whatever was edited: only a Min or Max typed, dragged
    // or reset in it is the user's range (#1134, as on the 2-D panes).
    const bool rangeEdited = editor->rangeEdited();
    {
        const double *table = this->lutVolume->GetTableRange();
        const auto typed = LutScale::typedRange(this->m_volumeScaleMode, this->m_volumeTypedRange,
                                                table[0], table[1]);
        const visivo::defmask::HeldRange held = visivo::defmask::editorApplied(
                { this->m_volumeLutUserRange, this->m_volumeRangeIsDefault,
                  this->m_defaultVolumeRangeApplied,
                  { this->m_volumeTypedRange[0], this->m_volumeTypedRange[1] } },
                rangeEdited, { typed[0], typed[1] });
        this->m_volumeLutUserRange = held.own;
        this->m_volumeRangeIsDefault = held.isDefault;
        this->m_defaultVolumeRangeApplied = held.defaultApplied;
        this->m_volumeTypedRange = { held.typed.first, held.typed.second };
    }
    const std::string name = this->lutVolume->GetObjectName();
    const QString mapName = QString::fromStdString(name);
    if (visivo::defmask::editorRebuildsRange(rangeEdited)) {
        if (!this->buildVolumeLutOverOwnRange(mapName)) {
            this->applyVolumeLutToPipeline(mapName);
            this->buildVolumeLutOverRemoteRange(mapName);
        }
        editor->showLutRange();
    }
    if (scaleChanged)
        QTimer::singleShot(0, this, [this]() {
            // The editor built the colours over its own range.
            this->onVolumeScaleChanged(/*rebuildColours=*/false);
        });
    ColorMaps::SetColorTransferFunction(this->lutVolume,
                                        this->volumeColorTransferFunction);
    this->volumeColorTransferFunction->SetObjectName(name);
    this->m_activeColorMapName = mapName;
    this->refreshVolumeColorbar();
    this->applyCube3dMode();
    // A remote view follows too (a scale change sends from onVolumeScaleChanged). With no
    // range of the view's, a Linear one draws with the backend's own LUT, which takes the
    // map by name; else it takes the colours built here.
    if (!scaleChanged) {
        if (this->m_volumeScaleMode == LutScale::Mode::Linear && !this->m_volumeLutUserRange)
            this->sendRemoteVolumeLut(mapName);
        else
            this->pushVolumeTransferFunctionsToRemote();
    }
    // Keep the sidebar combo in sync (without re-triggering applyColorMapByName)
    if (auto *combo = m_uiAssembler ? m_uiAssembler->lutCombo() : nullptr)
        visivo::colourmap::show(combo, this->m_activeColorMapName);
    this->refresh3dPaneLutStrips();
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
    // Linked views: a volume stretch change is part of
    // the shared colour state.
    if (this->m_linkViews && !this->m_applyingLinkedUpdate)
        this->broadcastLinkedColour();
}

void vtkWindowCube::onPaneLutEdited(LUTCustomizerWidget *editor, Pane2DView *p)
{
    if (!p || !p->lookupTable())
        return;
    // The dialog mutated the pane's OWN lut in place (name via ObjectName, range,
    // stretch). Adopt name+scale+gamma so getters/Linked aren't stale, then re-fit.
    // adoptLutState emits lutChanged → the pane's own slot refreshes its strip and
    // runs the Linked propagation (no explicit propagate here — would double-flash).
    // The editor rewrites the table whatever was edited; only a Min or Max typed, dragged
    // or reset in it is the user's range (#752). A colour map or stretch edit is not.
    for (int i = 0; i < 4; ++i)
        if (m_paneViews[i] == p)
            visivo::momentrange::editorApplied(m_paneRange[i], editor->rangeEdited());
    p->adoptLutState(QString::fromStdString(p->lookupTable()->GetObjectName()),
                     editor->scaleMode(), editor->scaleGamma());
    updateDisplaySectionForActivePane();
}

void vtkWindowCube::bindVolumeLutEditor(LUTCustomizerWidget *editor)
{
    // Drawn only on the backend and never coloured over its range yet: the
    // editor opens on the data's Min/Max (applyVolumeLutToPipeline).
    if (!(this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0])
        && !this->m_volumeLutUserRange && !this->m_activeColorMapName.isEmpty())
        this->applyVolumeLutToPipeline(this->m_activeColorMapName);
    this->buildVolumeLutOverRemoteRange(this->m_activeColorMapName);
    // Always reinitialise with the current cube data and member LUT.
    if (!this->volumeHasLocalData()) {
        this->initVolumeEditorFromBackend(editor);
        return;
    }
    auto *cubeImage =
            vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (cubeImage && cubeImage->GetNumberOfPoints() > 0) {
        editor->init(cubeImage, this->lutVolume, this->m_volumeScaleMode,
                     this->m_volumeScaleGamma);
    }
}

bool vtkWindowCube::volumeHasLocalData() const
{
    // The placeholder of a view drawn only on the backend holds one voxel.
    auto *image = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    return image && image->GetNumberOfPoints() > 1
            && this->m_localCubeScale == this->sessionValueScale();
}

void vtkWindowCube::initVolumeEditorFromBackend(LUTCustomizerWidget *editor)
{
    // No voxels to count: the distribution the backend sampled from the whole
    // cube (the statistics the Inspector shows), or a line saying it is coming.
    // Asking is once per window, so this is the first request when the panel is
    // opened before the Inspector's page was built.
    this->fetchCubeStatsAsync();
    const bool answered = this->m_fullCubeStats && this->m_fullCubeStats->valid;
    const std::vector<double> none;
    const std::vector<double> &counts = answered ? this->m_fullCubeStats->histogramCounts : none;
    std::optional<std::pair<double, double>> levels;
    if (this->m_remoteRangeKnown && this->m_remoteDataMax > this->m_remoteDataMin)
        levels = std::make_pair(this->m_remoteDataMin, this->m_remoteDataMax);
    const visivo::LutHistogram histogram = visivo::backendVolumeHistogram(
            answered, this->m_cubeStatsFailed,
            answered ? this->m_fullCubeStats->histogramMin : 0.0,
            answered ? this->m_fullCubeStats->histogramMax : 0.0, counts,
            answered ? this->m_fullCubeStats->histogramPositiveP1 : 0.0, levels);
    if (this->m_backendNewsShown && editor->showsBackendHistogram()) {
        // The counts or the range arrived under an open editor: its Min, Max,
        // scale and map may be half-typed and are not rewritten.
        editor->setHistogram(histogram, this->m_volumeScaleMode, this->m_volumeScaleGamma);
        return;
    }
    editor->init(histogram, this->lutVolume, this->m_volumeScaleMode, this->m_volumeScaleGamma);
}

void vtkWindowCube::refreshVolumeEditorsForBackend(bool rebuildColours)
{
    // Once the cube is here, in the unit shown, the editors count its voxels
    // (applyCubeOpenResult rebinds them): nothing to add, except for an editor
    // that still plots the backend's counts from while the voxels were in another
    // unit (the unit switched away and back): it counts the voxels again.
    if (this->volumeHasLocalData()) {
        if (this->m_lutPanel && this->m_lutPanel->editor()->showsBackendHistogram())
            this->bindLutPanel(/*force=*/true, LutPanelTarget::Volume);
        if (this->lutCustomizer3D && this->lutCustomizer3D->isVisible()
            && this->lutCustomizer3D->editor()->showsBackendHistogram())
            this->bindVolumeLutEditor(this->lutCustomizer3D->editor());
        return;
    }
    const QScopedValueRollback<bool> news(this->m_backendNewsShown, true);
    if (rebuildColours && !this->m_volumeLutUserRange && !this->m_activeColorMapName.isEmpty()) {
        // The colours over the range the backend reported; the colour bar's
        // refresh rebinds the panel.
        this->applyVolumeLutToPipeline(this->m_activeColorMapName);
    } else {
        this->bindLutPanel(/*force=*/true, LutPanelTarget::Volume);
    }
    this->rebindVolumeLutDialog();
}

void vtkWindowCube::rebindVolumeLutDialog()
{
    if (this->lutCustomizer3D && this->lutCustomizer3D->isVisible())
        this->bindVolumeLutEditor(this->lutCustomizer3D->editor());
}

QString vtkWindowCube::scopedProductId(const QString &stem) const
{
    return QStringLiteral("%1@%2#%3").arg(stem, this->datasetPersistKey(), this->m_windowScope);
}

QString vtkWindowCube::registerAnalysisProduct(const QString &kind, const QString &label,
                                               const QVariantMap &params, QWidget *window,
                                               const QString &stableId, const QString &renderer,
                                               const QVariantMap &origin,
                                               bool selectInSession,
                                               const QList<ReplayStep> &replay,
                                               const QString &replayCaveat)
{
    AnalysisProduct p;
    p.productId = stableId;
    p.parentKey = this->datasetPersistKey();
    p.parentLabel = visivo::datasetDisplayName(this->filepath);
    p.kind = kind;
    p.label = label;
    p.renderer = renderer;
    p.params = params;
    p.sourceDatasetId = this->remoteDatasetId;
    p.sessionId = this->remoteSessionId;
    p.ownerId = this->m_windowScope;   // this window owns + renders the product
    p.window = window;
    p.origin = origin;
    p.replay = replay;
    p.replayCaveat = replayCaveat;
    const QString id = ProductRegistry::instance().registerProduct(std::move(p));
    if (this->m_workspaceChrome) {
        // Select the new product so Provenance is populated, and refresh the left rail's
        // product count. The Inspector stays on the tab the user is working in, as in the image
        // window: a result's numbers are in its Results tab, its provenance one click away.
        if (selectInSession) {
            this->m_workspaceChrome->selectSessionProduct(id);
            this->holdSessionRow();   // the refresh that follows must not take it back
        }
        // Count only THIS window's products (the registry is session-wide; a sibling window on
        // the same dataset shares parentKey but has a different ownerId).
        const auto dsProducts =
                ProductRegistry::instance().productsFor(this->datasetPersistKey());
        int mine = 0;
        for (const AnalysisProduct &ap : dsProducts)
            if (ap.ownerId == this->m_windowScope)
                ++mine;
        this->m_workspaceChrome->setSessionRailCount(mine);
    }
    // A recompute in the active pane changes what its summary says.
    updateActiveProductSummary();
    this->refreshProductChecks();
    return id;
}

void vtkWindowCube::recordSourceFindRun(const QString &label, const QVariantMap &params,
                                        const QList<ReplayStep> &replay)
{
    // No window: the dialog is closed long before the row is reopened, and
    // what reopens is the mask cube named in the params.
    this->registerAnalysisProduct(u"sourcefind"_s, label, params, nullptr, QString(), QString(),
                                  {}, /*selectInSession=*/true, replay);
}

QVector<vtkWindowCube::CubeTool> vtkWindowCube::cubeTools() const
{
    // Grouped by what the astronomer is trying to DO, not by which part of the
    // code owns the action. The Tools menu used to list all of these in one run
    // of thirty-one entries broken by two separators, which is a list you read
    // top to bottom every time instead of going where you meant to.
    const auto *self = this;
    QVector<CubeTool> t;
    // No label: the QAction carries its own text, and every surface now reads it
    // from there. A second copy here would be one more thing to keep in step.
    // Every tool says what it does with its switch once it has done its job (ToolRole): the one
    // rule for "does it stay on after its result", so a new tool has to choose.
    using ToolRole = ToolRowText::ToolRole;
    // The table is read-only, but the compute group is a child of the window and made on first use.
    QObject *window = const_cast<QObject *>(static_cast<const QObject *>(this));
    const auto add = [&t, window](const QString &g, QAction *a, ToolRole role) {
        if (!a)
            return;
        ToolRowText::declareRole(window, a, role);   // a compute tool joins the one-at-a-time group (#1029)
        Q_ASSERT_X(role != ToolRole::Compute || a->property(ToolRowText::kPanelToolProperty).toBool(),
                   "cubeTools", "a Compute tool is a panel tool (ToolRowText::markPanelTool)");
        t.append({ g, a });
    };

    add(u"Spectral"_s, ui->actionExtractSpectrum, ToolRole::Pointer);
    // The 3-D counterpart of Extract Spectrum: click the cutting plane in the
    // 3-D view instead of a pixel on the slice. The gate already knew about it
    // (view3dTools) but it was listed nowhere a user browses tools — only in
    // the View menu and (until #684) the INTERACTION dock.
    add(u"Spectral"_s, self->actionPickSpectrum3d, ToolRole::Pointer);
    add(u"Spectral"_s, self->actionExtractPvDiagram, ToolRole::Gesture);
    add(u"Spectral"_s, ui->actionLinewidthMap, ToolRole::Compute);
    add(u"Spectral"_s, ui->actionBaselineSubtract, ToolRole::Compute);
    add(u"Spectral"_s, ui->actionStackCubes, ToolRole::Compute);
    add(u"Spectral"_s, self->m_actLteCo, ToolRole::Compute);
    // Several Gaussian or Lorentzian lines on the spectrum in the active pane
    // (issue #492): switched on here, set up in Inspector > Parameters.
    add(u"Spectral"_s, self->m_actLineFit, ToolRole::Mode);

    add(u"Maps"_s, ui->actionComputeMoment, ToolRole::Compute);
    add(u"Maps"_s, self->m_actChannelMaps, ToolRole::Compute);
    // Issue #29: texture of the moment map on screen. Gated on a moment
    // existing (applyMomentToolGate), settings in Inspector > Parameters.
    add(u"Maps"_s, self->m_actMomentPower, ToolRole::Compute);
    add(u"Maps"_s, self->m_actMomentSkeleton, ToolRole::Compute);

    add(u"Statistics"_s, self->actionEstimateNoise, ToolRole::Compute);
    add(u"Statistics"_s, self->m_actSliceHistogram, ToolRole::Command);
    // Issue #493: Gaussian components of a region of the slice or moment map.
    add(u"Statistics"_s, self->m_actImageFit, ToolRole::Compute);

    // Contours of the 2-D slice and of the maps in the panes: switched on here,
    // set up in Inspector > Parameters (vtkWindowCube_Contours.cpp).
    add(u"Contours"_s, self->m_actContours, ToolRole::Mode);
    add(u"Contours"_s, self->m_actExportContours, ToolRole::Command);

    // Polarimetry (vtkWindowCube_Polarisation.cpp). This table is the ONLY way
    // into the Tools menu: regroupToolsMenu() rebuilds the menu from it and
    // detaches everything it does not list, so an action added straight to
    // menuTools is created, wired, and then silently removed before the user
    // ever sees it. The Inspector's Analysis tab is built from the same table,
    // so listing here is also what puts them in the sidebar.
    add(u"Polarimetry"_s, self->m_actLoadStokesCompanions, ToolRole::Command);
    add(u"Polarimetry"_s, self->m_actPolarisedIntensity, ToolRole::Command);
    add(u"Polarimetry"_s, self->m_actRmSynthesis, ToolRole::Command);

    add(u"Regions"_s, self->actionBoxRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->actionCircleRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->actionPolygonRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->actionAnnulusRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->actionPolylineRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->m_actPathProfile, ToolRole::Mode);
    add(u"Regions"_s, self->m_actMaskRegion, ToolRole::Command);
    // The region list (issue #341): what acts on the selected region. Region Properties is not
    // here: it edits the region, so it is the right-click menu and double-click (#947).
    add(u"Regions"_s, self->m_actAnalyseRegion, ToolRole::Command);
    add(u"Regions"_s, self->m_actDeleteRegion, ToolRole::Command);
    add(u"Regions"_s, self->m_actUndoRegion, ToolRole::Command);
    add(u"Regions"_s, self->m_actRedoRegion, ToolRole::Command);
    add(u"Regions"_s, self->m_actHiDistance, ToolRole::Mode);
    add(u"Regions"_s, self->m_actLiveRegionSpectra, ToolRole::Mode);
    add(u"Regions"_s, self->m_actOverlayRegionSpectra, ToolRole::Mode);
    add(u"Regions"_s, self->m_actKeepAllRegionSpectra, ToolRole::Command);
    add(u"Regions"_s, self->m_actImportCubeRegion, ToolRole::Command);
    add(u"Regions"_s, self->m_actExportCubeRegion, ToolRole::Command);
    add(u"Regions"_s, self->m_actSendSelectedRegion, ToolRole::Command);
    add(u"Regions"_s, self->m_actSendAllRegions, ToolRole::Command);

    add(u"Sources & Kinematics"_s, self->m_actSourceFind, ToolRole::Command);
    add(u"Sources & Kinematics"_s, self->m_actKinematicLasso, ToolRole::Pointer);
    add(u"Sources & Kinematics"_s, self->m_actKinematicModel, ToolRole::Compute);

    add(u"Catalogue"_s, self->actionLoadCatalogueOverlay, ToolRole::Command);
    add(u"Catalogue"_s, self->actionShowCatalogueOverlay, ToolRole::Mode);
    add(u"Catalogue"_s, self->actionShowCatalogueLabels, ToolRole::Mode);
    add(u"Catalogue"_s, self->actionClearCatalogueOverlay, ToolRole::Command);

    // ONE export of the data, which follows the focused pane and re-labels
    // itself. The four it replaced — sub-cube, current channel, displayed map,
    // moment map — are still the code underneath, and are still reachable
    // programmatically; they are simply not four things the user has to choose
    // between while looking at one pane. Smooth / Regrid writes a new cube
    // rather than exporting this one, and a movie is not the data, so those
    // two keep their own entries.
    add(u"Export"_s, self->m_actExportSelected, ToolRole::Command);
    add(u"Export"_s, self->m_actFilterFits, ToolRole::Command);
    add(u"Export"_s, self->m_actExportMovie, ToolRole::Command);
    add(u"Export"_s, self->m_actSaveView, ToolRole::Command);

    add(u"Views"_s, self->m_actSendSliceToImage, ToolRole::Command);
    add(u"Views"_s, self->m_actLinkViews, ToolRole::Mode);
    add(u"Views"_s, self->m_actOpenInVR, ToolRole::Mode);
    add(u"Views"_s, self->m_actOpenInVrHeadset, ToolRole::Command);
    add(u"Views"_s, self->m_actShowInHeadset, ToolRole::Command);
    add(u"Views"_s, self->m_actShowCubeOnHeadset, ToolRole::Command);
    add(u"Views"_s, self->m_actHeadsetActivity, ToolRole::Mode);
    // Issue #321: a box of the 3-D preview at a finer level of the cube.
    add(u"Views"_s, self->m_actIsoLevels, ToolRole::Compute);
    add(u"Views"_s, self->m_actRefineBox, ToolRole::Command);
    add(u"Views"_s, self->m_actClearRefinedBox, ToolRole::Command);
    return t;
}

void vtkWindowCube::regroupToolsMenu()
{
    if (!ui->menuTools)
        return;
    // Rebuild rather than reorder: the actions were added to the menu from a
    // dozen places as they were created, so their order is construction order.
    //
    // NOT via QMenu::clear(). Most of these were created by
    // menu->addAction("text"), which parents them to the MENU — and clear()
    // deletes the actions it owns. It spares one that is currently shown in
    // another widget, which would have made this look fine as long as the
    // Inspector happened to be built first, and turn into dangling QActions the
    // day that order changed. Reparent to the window
    // first, then detach one by one.
    const auto tools = cubeTools();
    const auto existing = ui->menuTools->actions();
    for (QAction *a : existing) {
        if (!a)
            continue;
        if (a->parent() == ui->menuTools)
            a->setParent(this);
        ui->menuTools->removeAction(a);
    }

    QString current;
    QMenu *sub = nullptr;
    // The notes lived in the submenus just detached: start them again.
    for (const QPointer<QAction> &note : std::as_const(m_toolGateNotes))
        if (note)
            note->deleteLater();
    m_toolGateNotes.clear();
    m_toolSubmenu.clear();
    for (const CubeTool &t : tools) {
        if (!t.action)
            continue;
        if (t.group != current) {
            current = t.group;
            sub = ui->menuTools->addMenu(current);
            // Not inherited from the parent menu: without this the "why is this
            // greyed out" tooltips that menuTools shows would stop appearing the
            // moment the entries moved into submenus.
            if (sub)
                sub->setToolTipsVisible(ui->menuTools->toolTipsVisible());
        }
        if (sub) {
            sub->addAction(t.action);
            m_toolSubmenu.insert(t.action.data(), sub);
        }
    }
    refreshToolMenuGateNotes();
}

void vtkWindowCube::refreshToolMenuGateNotes()
{
    // A tool the gate greyed out carries its reason as tooltip and status tip.
    // Neither shows for a disabled entry of the macOS menu bar, so the menu
    // says it on a line of its own under the tool: disabled, never a command
    // (the command palette skips it by the property), shown only while the
    // reason holds. Updated in place: deleting an action of a menu that is
    // open is not safe, hiding one is.
    for (auto it = m_toolSubmenu.cbegin(); it != m_toolSubmenu.cend(); ++it) {
        QAction *tool = it.key();
        QMenu *menu = it.value();
        if (!tool || !menu)
            continue;
        const QString base = m_toolBaseTooltips.value(tool);
        const bool gated = !tool->isEnabled() && m_toolBaseTooltips.contains(tool)
                && !tool->toolTip().isEmpty() && tool->toolTip() != base;
        QPointer<QAction> &note = m_toolGateNotes[tool];
        if (!gated) {
            if (note)
                note->setVisible(false);
            continue;
        }
        if (!note) {
            note = new QAction(menu);
            note->setEnabled(false);
            note->setProperty("visivoGateNote", true);
            const auto acts = menu->actions();
            const qsizetype at = acts.indexOf(tool);
            QAction *before = (at >= 0 && at + 1 < acts.size()) ? acts.at(at + 1) : nullptr;
            menu->insertAction(before, note);
        }
        QString reason = tool->toolTip();
        reason[0] = reason.at(0).toUpper();
        note->setText(u"    \u21b3 "_s + reason);
        note->setVisible(true);
    }
}


void vtkWindowCube::regroupViewMenu()
{
    if (!ui->menuView)
        return;
    // Same treatment, and the same reason, as regroupToolsMenu(): the entries
    // are added from a dozen places as they are created, so the menu's order was
    // construction order. It had grown to twenty-seven entries with submenus
    // interleaved — display state, docks, animation, data resolution,
    // diagnostics and one actual TOOL, in the order the code happened to run.
    //
    // Four groups, each answering a different question:
    //   Workspace  — where do the panels go
    //   Display    — how is the data drawn
    //   Animation  — how does it move
    //   Data       — how much of it is loaded
    // with the developer-facing entries last, after a separator.
    //
    // Removed rather than moved: "Pick Spectrum on Plane Click" is a TOOL and
    // lives in Tools ▸ Spectral and Inspector ▸ Analysis, and "Use Camera ROI"
    // is about what the camera frames, so it is in Camera now.
    //
    // NOT via QMenu::clear() — see regroupToolsMenu() for why that deletes
    // actions the menu owns. Reparent, then detach.
    // Every menu in this window shows its action tooltips, so a greyed entry can
    // state its reason. It was set on Tools alone, which is why the Camera and
    // Edit tooltips written next to their actions never appeared.
    for (QMenu *m : { ui->menuView, ui->menuCamera, ui->menuEdit, ui->menuWCS,
                      ui->menu3DRendering, ui->menu2DPanel,
                      this->m_menuVolumeRendering.data(), m_menuCuttingPlaneOpacity.data(),
                      m_menuRenderMode.data(),
                      m_menuAnimationSpeed.data(), m_menuAnimationMode.data() }) {
        if (m)
            m->setToolTipsVisible(true);
    }

    const auto existing = ui->menuView->actions();
    for (QAction *a : existing) {
        if (!a)
            continue;
        if (a->parent() == ui->menuView)
            a->setParent(this);
        ui->menuView->removeAction(a);
    }

    const auto addAct = [this](QAction *a) {
        if (a)
            ui->menuView->addAction(a);
    };
    const auto addSub = [this](QMenu *m) {
        if (m)
            ui->menuView->addMenu(m);
    };
    bool needSeparator = false;
    const auto group = [this, &needSeparator]() {
        if (needSeparator)
            ui->menuView->addSeparator();
        needSeparator = true;
    };

    // Workspace: what is on screen around the data.
    group();
    addAct(this->actionShowSessionPanel);
    addAct(this->actionShowControlsSidebar);
    if (m_lutPanel)
        addAct(m_lutPanel->toggleAction());
    addAct(m_actFocusMode);
    // The 2-pane split direction, the twin of a second click on the pane toolbar's "2" (#829).
    if (m_paneToolbar)
        addAct(m_paneToolbar->stackPanesAction());
    addAct(this->actionResetLayout);

    // Display: how the data is drawn. The 3-D representation and its blend mode
    // belong together, as do the cutting plane and its opacity.
    group();
    addSub(ui->menu3DRendering);
    addSub(this->m_menuVolumeRendering);
    // Where the 3-D view is drawn: on this machine or on the backend's GPU.
    addSub(this->m_menuRenderMode);
    addAct(this->actionShowCuttingPlane);
    addSub(m_menuCuttingPlaneOpacity);
    addSub(ui->menu2DPanel);
    addAct(this->actionShowWcsAxes);
    addAct(this->actionShow3dWcsAxes);
    addAct(this->m_actColourBars);
    // A simulation's physical units (absent on other data).
    addSub(m_menuUnits);

    // Animation along the spectral axis.
    group();
    addAct(this->actionPlaySlices);
    addSub(m_menuAnimationSpeed);
    addSub(m_menuAnimationMode);

    // How much of the cube is actually loaded (absent on a small cube).
    if (m_actLoadFullRes || m_actCropFullRes) {
        group();
        addAct(m_actLoadFullRes);
        addAct(m_actCropFullRes);
    }

    // Developer-facing, last.
    group();
    addAct(m_actDiagnostics);
    addAct(m_actCommandPalette);

    // Anything added after this point (a dock's toggleViewAction, for one) lands
    // at the end, which is where a per-dataset entry belongs.
}

// The Color map row of the 2-D Display page and of the cutting plane under the 3-D
// Layers: the curated maps, "More maps…" last, and Edit. One builder so the two
// pickers are the same widget (the plane is coloured by the slice's table).
static QWidget *colourMapPickerRow(QWidget *parent, QPointer<QComboBox> &combo, QToolButton *&edit)
{
    combo = new QComboBox(parent);
    // The shared list (ColourMapPicker): the six curated maps, then "More maps…".
    visivo::colourmap::fill(combo);
    visivo::dock::styleColourMapCombo(combo);
    edit = new QToolButton(parent);
    edit->setText(u"Edit"_s);
    visivo::dock::styleLinkButton(edit);
    return visivo::dock::makeKeyValueRow(
            u"Color map"_s, visivo::dock::makeValueWithAction(combo, edit, parent), parent);
}

// The Scale row: Linear / Log / Sqrt (LutScale has no Asinh; Sqrt is the DS9/CARTA stretch).
// One builder for the 2-D Display page and Display > 3-D View, so the control is the same
// widget wherever the stretch is set.
static QWidget *scaleSegmentRow(QWidget *parent, QPointer<SegmentedToggle> &seg,
                                QObject *receiver, std::function<void(LutScale::Mode)> pick)
{
    seg = new SegmentedToggle(parent);
    seg->addItem(u"Linear"_s);
    seg->addItem(u"Log"_s);
    seg->addItem(u"Sqrt"_s);
    seg->setMinimumWidth(0);
    // segmentClicked, not currentIndexChanged: Square and Power (editor-only) show as
    // Linear, and a click on that segment has to be able to leave them. `pick` is
    // called for a click on the segment already shown too, so it ignores a stretch
    // that is already in force.
    QObject::connect(seg, &SegmentedToggle::segmentClicked, receiver,
                     [pick](int i) { pick(visivo::scaleForSegment(i)); });
    return visivo::dock::makeKeyValueRow(u"Scale"_s, seg, parent);
}

QWidget *vtkWindowCube::buildFlatLeftDockControls()
{
    const QLatin1StringView fgMuted(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView fg(VisivoTheme::kOnSurface());
    const QLatin1StringView pri(VisivoTheme::kPrimary());
    const QString labelCss =
            QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;").arg(fgMuted);

    auto *root = new QWidget();
    auto *rootLay = new QVBoxLayout(root);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    // Collapsible flat section: the shared header (▼/▶) + content, the same one
    // the Inspector's sections use (issue #684). A full-width rule is drawn only
    // when @p divider: a section reads from the weight of its header, so the
    // collapsible ▶ sections (INTERACTION / SLICE ANIMATION) carry no line
    // (§3.0c).
    auto addSection = [&](const QString &title, bool expanded, bool divider = true,
                          visivo::dock::CollapsibleSection **outSection = nullptr)
            -> QVBoxLayout * {
        auto *section = new visivo::dock::CollapsibleSection(title, expanded, divider, root);
        if (outSection)
            *outSection = section;
        rootLay->addWidget(section);
        return section->contentLayout();
    };

    // Detach a widget from its current layout before re-hosting it, so no stale
    // layout item is left behind in the (hidden) assembler card.
    auto rehost = [](QWidget *w) {
        if (!w) return;
        if (auto *p = w->parentWidget())
            if (auto *l = p->layout())
                l->removeWidget(w);
    };

    // ── DISPLAY — <active pane> (§5.2): a stacked section. Page 0 = the 3D controls
    // (unchanged). Page 1 = the 2D/Moment pane page driving the active Pane2DView. The
    // header text + current page follow the active pane via activePaneChanged.
    visivo::dock::CollapsibleSection *dispSection = nullptr;
    QVBoxLayout *disp = addSection(u"DISPLAY, 3D"_s, true, true, &dispSection);
    m_displaySection = dispSection;
    auto *dispStack = new QStackedWidget(root);
    m_displayStack = dispStack;
    disp->addWidget(dispStack);
    // A QStackedWidget sizes itself to its LARGEST page, hidden ones included:
    // the 2D page (266 px) pushed the dock content to 286 px against a 272 px
    // dock, and the 3D page was clipped on the right. Only the current page
    // counts; the others are Ignored until they are shown.
    QObject::connect(dispStack, &QStackedWidget::currentChanged, dispStack, [dispStack](int cur) {
        for (int i = 0; i < dispStack->count(); ++i) {
            QWidget *pg = dispStack->widget(i);
            pg->setSizePolicy(i == cur ? QSizePolicy::Preferred : QSizePolicy::Ignored,
                              i == cur ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        }
        dispStack->updateGeometry();
    });
    auto *page3d = new QWidget(dispStack);
    auto *p3 = new QVBoxLayout(page3d);
    p3->setContentsMargins(0, 0, 0, 0);
    p3->setSpacing(6);
    dispStack->addWidget(page3d);   // index 0
    QVBoxLayout *disp3d = p3;       // the 3D widgets below go into the 3D PAGE, not `disp`
    // The analysis rendering's controls, above and below the ray-traced light:
    // hidden while that style is on, as they draw nothing in it.
    const auto classicBox = [p3](QWidget *&box) {
        box = new QWidget();
        auto *l = new QVBoxLayout(box);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(p3->spacing());
        return l;
    };
    QWidget *classicTopBox = nullptr, *classicBottomBox = nullptr;
    QVBoxLayout *classicTop = classicBox(classicTopBox);
    QVBoxLayout *classicBottom = classicBox(classicBottomBox);
    m_classic3dTop = classicTopBox;
    m_classic3dBottom = classicBottomBox;
    // The threshold, shared with the ray-traced light when it darkens.
    QWidget *thresholdBox = nullptr;
    QVBoxLayout *thresholdRows = classicBox(thresholdBox);
    m_thresholdBox = thresholdBox;
    SegmentedToggle *modeCombo = m_uiAssembler->renderModeCombo();
    if (modeCombo) {
        rehost(modeCombo);
        modeCombo->setMinimumWidth(0);   // let segments share the narrow dock, never overflow
        modeCombo->setParent(root);
        classicTop->addWidget(modeCombo);
    }
    QWidget *volRow = nullptr;
    if (auto *v = m_uiAssembler->volumeModeCombo()) {
        // Labelled, like the "Surface color" row it swaps with. Bare, it was a
        // second full-width segmented bar sitting directly under the
        // Isosurface/Volume one and looking exactly like it, so switching mode,
        // which replaces this row with the sparser surface-colour row, read as
        // the mode selector itself changing size. A word in front makes them two
        // controls instead of twins.
        rehost(v);
        v->setMinimumWidth(0);
        volRow = visivo::dock::makeKeyValueRow(u"Blend"_s, v, root);
        classicTop->addWidget(volRow);
    }
    // Cinematic lighting (issue #101), with the blend mode it modifies.
    QWidget *cineRow = new QWidget();
    {
        auto *h = new QHBoxLayout(cineRow);
        h->setContentsMargins(0, 0, 0, 0);
        auto *cb = new QCheckBox(u"Cinematic lighting"_s, cineRow);
        cb->setStyleSheet(labelCss);
        cb->setChecked(this->m_cinematicLighting);
        this->m_cinematicCheck = cb;   // its tooltip and state follow the view (refreshCinematicLighting)
        QObject::connect(cb, &QCheckBox::toggled, this,
                         [this](bool on) { this->applyCinematicLighting(on); });
        h->addWidget(cb, 1);
        cineRow->setFixedHeight(28);
        classicTop->addWidget(cineRow);
    }
    disp3d->addWidget(classicTopBox);
    // Ray-traced light (issue #106): its settings and output open under it.
    {
        QWidget *rtRow = new QWidget();
        auto *h = new QHBoxLayout(rtRow);
        h->setContentsMargins(0, 0, 0, 0);
        auto *cb = new QCheckBox(u"Ray-traced light"_s, rtRow);
        cb->setStyleSheet(labelCss);
        cb->setToolTip(u"The cube as light, accumulated without a ceiling and graded by a tone "
                       u"curve, so its faint emission and its bright cores both show; its "
                       u"colour from its values or from another field (a density lit by its "
                       u"temperature). Drawn on this machine's GPU; stills and movies by the "
                       u"backend."_s);
        this->m_rtCheck = cb;
        QObject::connect(cb, &QCheckBox::toggled, this,
                         [this](bool on) { this->setRaytraced(on); });
        h->addWidget(cb, 1);
        rtRow->setFixedHeight(28);
        disp3d->addWidget(rtRow);
        auto *card = new QWidget();
        card->setObjectName(u"raytraceCard"_s);
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(0, 0, 0, 6);
        card->hide();
        this->m_rtCard = card;
    }
    {   // Threshold: label + mono value in the dock's label/value grid, then the slider.
        const QString thresholdTip =
                u"Voxels below this value are transparent in the volume (in MIP, a ray whose "
                u"maximum is below it) and emit no light in the ray-traced view; "
                u"in MinIP it is the other way round: the voxels above it are transparent. "
                u"The isosurface is drawn at it. The slider follows the colour map's scale "
                u"(Edit)."_s;
        if (ui->lineThreshold)
            ui->lineThreshold->setToolTip(thresholdTip);
        if (ui->sliderThreshold)
            ui->sliderThreshold->setToolTip(thresholdTip);
        if (ui->lineThreshold) {
            rehost(ui->lineThreshold);
            ui->lineThreshold->setAlignment(Qt::AlignRight);
            // Mono 12, right-aligned value; the row gives it the value column
            // and the shared field height.
            ui->lineThreshold->setStyleSheet(
                    u"QLineEdit { font-family:'JetBrains Mono','SF Mono',monospace;"
                    u" font-size:12px; padding:2px 8px; }"_s);
            auto *row = visivo::dock::makeKeyValueRow(
                    u"Threshold"_s,
                    visivo::dock::makeValueWithAction(ui->lineThreshold,
                                                      ui->lineThreshold->unitLabel(root), root),
                    root);
            row->setToolTip(thresholdTip);
            thresholdRows->addWidget(row);
        }
    }
    if (ui->sliderThreshold) {
        rehost(ui->sliderThreshold);
        ui->sliderThreshold->setParent(root);
        // Compact row step (§3.0c): setMaximumHeight alone loses to the QSlider's
        // style-imposed minimumHeight (groove + 14px handle + margin:-5px), so the
        // slider kept rendering ~39 px and dominated the Threshold->slider step.
        // setFixedHeight forces min==max==22.
        ui->sliderThreshold->setFixedHeight(22);
        thresholdRows->addWidget(ui->sliderThreshold);
    }
    {   // The default mask of a line cube (#755), shown only where the view has one.
        auto *check = new QCheckBox(u"Default mask"_s, root);
        check->setStyleSheet(labelCss);
        check->setChecked(true);
        check->setToolTip(
                u"The 3-D view of a spectral-line cube starts through a mask, as SoFiA finds "
                u"sources: the cube is lightly smoothed, the voxels above 3.5 sigma of the "
                u"smoothed noise are kept where at least 24 of them connect, and only those are "
                u"drawn, with the threshold and colour range of the kept voxels. Off: the plain "
                u"threshold view. A threshold or colour range you set yourself stays."_s);
        check->hide();
        m_defaultMaskCheck = check;
        QObject::connect(check, &QCheckBox::toggled, this,
                         [this](bool on) { this->onDefaultMaskToggled(on); });
        thresholdRows->addWidget(check);
    }
    {   // What the threshold keeps, in voxels (issue #83).
        m_thresholdShareLabel = new QLabel(root);
        m_thresholdShareLabel->setStyleSheet(labelCss);
        m_thresholdShareLabel->setAlignment(Qt::AlignRight);
        // It wraps rather than being cut at the column's edge ("22 % of voxels
        // above" read "22 % of voxels abo").
        m_thresholdShareLabel->setWordWrap(true);
        m_thresholdShareLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_thresholdShareLabel->setToolTip(
                u"The share of the cube's voxels above the threshold, in the copy this "
                u"viewer holds. Voxels below it are transparent in the volume; "
                u"the isosurface is drawn at it."_s);
        m_thresholdShareLabel->hide();   // until there is a cube to count
        thresholdRows->addWidget(m_thresholdShareLabel);
    }
    disp3d->addWidget(thresholdBox);
    // The ray-traced settings under the threshold, which both styles share;
    // the colour map is the analysis rendering's only.
    disp3d->addWidget(m_rtCard);
    disp3d->addWidget(classicBottomBox);
    QWidget *lutRow = nullptr;   // the volume's map: Volume mode only, a surface has one colour
    {   // Color map: LUT combo + "Edit" link (no full-width "Advanced…").
        QWidget *lutField = m_uiAssembler->lutCombo();
        QToolButton *edit = m_uiAssembler->lutEdit3dButton();
        if (auto *lut = m_uiAssembler->lutCombo()) {
            rehost(lut);
            visivo::dock::styleColourMapCombo(lut);
        }
        if (edit) {
            rehost(edit);
            edit->setText(u"Edit"_s);
            visivo::dock::styleLinkButton(edit);
        }
        lutRow = visivo::dock::makeKeyValueRow(
                u"Color map"_s, visivo::dock::makeValueWithAction(lutField, edit, root), root);
        classicBottom->addWidget(lutRow);
        // The volume's stretch under its map: the LUT editor's Scale, one click away
        // (#997). Volume mode only, like the map.
        m_volumeScaleRow = scaleSegmentRow(
                root, m_volumeScaleSeg, this,
                [this](LutScale::Mode mode) { this->setVolumeScale(mode); });
        m_volumeScaleSeg->setToolTip(u"How the colours are spread over the volume's range. "
                                     u"Also set in the colour-map editor."_s);
        syncVolumeScaleRow();
        classicBottom->addWidget(m_volumeScaleRow);
    }
    QWidget *surfRow = nullptr;
    if (ui->btnCubeColor) {
        // Surfaces at several levels are a tool of the right Inspector (Tools >
        // Isosurface Levels), not a button of this dock (issue #685).
        rehost(ui->btnCubeColor);
        surfRow = visivo::dock::makeKeyValueRow(u"Surface color"_s, ui->btnCubeColor, root);
        classicBottom->addWidget(surfRow);
    }
    {
        // Slack goes to the bottom, not into the controls.
        //
        // The stack is as tall as its TALLEST page, so the 3-D page usually has
        // spare height — and a QVBoxLayout with nowhere to put it grows whatever
        // children can grow. Every row here is height-pinned except the
        // Isosurface/Volume selector, so the selector absorbed the lot: measured
        // at 164 px in a 300 px page and 364 px in a 500 px one, against its
        // natural 28. That is the "sometimes it changes size" this started from
        // — the amount of slack varies with which page is taller and what is
        // visible, so the selector was a different height on different days.
        disp3d->addStretch(1);
    }
    // Volume-mode / surface-color rows follow the render mode. Drive off the
    // segmented control's OWN signal — the render-mode combo updates actionVolume
    // under a QSignalBlocker, so actionVolume::toggled would miss these changes.
    if (modeCombo) {
        auto applyVis = [this, volRow, surfRow, lutRow](int idx) {
            this->refresh3dPaneLutStrips();   // the header swatch follows the mode
            if (volRow) volRow->setVisible(idx == 1);
            if (m_volumeScaleRow) m_volumeScaleRow->setVisible(idx == 1);
            // The surface is one colour (Surface color) and the cutting plane's map has its
            // own picker under Layers: the volume's map does nothing in Isosurface mode.
            if (lutRow) lutRow->setVisible(idx == 1);
            if (surfRow) surfRow->setVisible(idx == 0);
            // The lighting does different things in the two modes, and none in MIP / MinIP.
            this->refreshCinematicLighting();
        };
        applyVis(modeCombo->currentIndex());
        QObject::connect(modeCombo, &SegmentedToggle::currentIndexChanged, root,
                         [applyVis](int i) { applyVis(i); });
        // Also follow the View-menu path: the action handlers set the combo under
        // a QSignalBlocker, so the combo signal alone would miss menu toggles.
        // Each source blocks the other, so wiring both cannot loop.
        if (ui->actionVolume)
            QObject::connect(ui->actionVolume, &QAction::toggled, root,
                             [applyVis](bool on) { applyVis(on ? 1 : 0); });
    }
    // Page 1 (§5.2): the 2D/Moment pane DISPLAY controls, driving the active Pane2DView.
    dispStack->addWidget(buildPaneDisplayPage());   // index 1
    // Page 2: the active view has no colour map driven from here (the PV diagram
    // carries its own controls, a spectrum has none). Saying so beats a page of
    // colour controls that do nothing.
    {
        auto *page = new QWidget();
        auto *v = new QVBoxLayout(page);
        v->setContentsMargins(12, 8, 12, 8);
        // The PV diagram's stretch: the same three segments as a map's, driving
        // the diagram's own colour scale (it is not a Pane2DView).
        m_pvScaleSeg = new SegmentedToggle(page);
        m_pvScaleSeg->addItem(u"Linear"_s);
        m_pvScaleSeg->addItem(u"Log"_s);
        m_pvScaleSeg->addItem(u"Sqrt"_s);
        m_pvScaleSeg->setMinimumWidth(0);
        m_pvScaleRow = visivo::dock::makeKeyValueRow(u"Scale"_s, m_pvScaleSeg, page);
        m_pvScaleRow->hide();
        v->addWidget(m_pvScaleRow);
        buildPvDisplayControls(page, v);
        QObject::connect(m_pvScaleSeg, &SegmentedToggle::currentIndexChanged, this,
                         [this](int i) {
                             PvDiagramWidget *pv = this->pvWidgetFor(this->activePanePvId());
                             if (m_applyingPaneDisplay || !pv)
                                 return;
                             // A refusal comes back through logScaleUnavailable.
                             pv->setScale(visivo::scaleForSegment(i));
                         });
        m_displayNoControls = new QLabel(page);
        m_displayNoControls->setWordWrap(true);
        m_displayNoControls->setStyleSheet(
                QStringLiteral("QLabel { color: %1; font-size: 11px; }")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
        v->addWidget(m_displayNoControls);
        v->addStretch(1);
        dispStack->addWidget(page);   // index 2
    }
    // Pages added after the first never emitted currentChanged: size them now.
    emit dispStack->currentChanged(dispStack->currentIndex());
    // The DISPLAY section header + which page follow the active pane (the section
    // keeps its glyph in step with collapse and expand by itself).
    QObject::connect(this, &vtkWindowCube::activePaneChanged, root,
                     [this](int) { updateDisplaySectionForActivePane(); });
    updateDisplaySectionForActivePane();

    // ── LAYERS — visibility rows, filtered to the active pane ─────────────────
    QVBoxLayout *lay = addSection(u"LAYERS"_s, true, /*divider=*/false);
    // Returns the row so the caller can keep it for pane-dependent visibility.
    auto layerCheck = [&](const QString &label, QAction *act, const QString &disabledReason,
                          QWidget *trailing) -> QWidget * {
        auto *row = new QWidget();
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(8);
        auto *cb = new QCheckBox(label, row);
        cb->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;").arg(fg));
        if (act) {
            cb->setChecked(act->isChecked());
            cb->setEnabled(act->isEnabled());
            // The reason applies to an action-backed box too. An action can be
            // disabled for a good reason — no catalogue loaded yet, say — and a
            // grey box with no tooltip is indistinguishable from a broken one.
            const auto syncReason = [cb, act, disabledReason]() {
                // Only while it IS disabled: left in place, "Load a catalogue
                // first" would still be sitting there after one was loaded.
                cb->setToolTip(act->isEnabled() ? QString() : disabledReason);
            };
            if (!disabledReason.isEmpty())
                syncReason();
            QObject::connect(cb, &QCheckBox::clicked, act, [act]() { act->trigger(); });
            QObject::connect(act, &QAction::toggled, cb,
                             [cb](bool on) { QSignalBlocker b(cb); cb->setChecked(on); });
            QObject::connect(act, &QAction::changed, cb,
                             [cb, act, disabledReason, syncReason]() {
                                 cb->setEnabled(act->isEnabled());
                                 if (!disabledReason.isEmpty())
                                     syncReason();
                             });
        } else {
            cb->setEnabled(false);
            cb->setToolTip(disabledReason);
        }
        h->addWidget(cb, 1);
        if (trailing) { rehost(trailing); trailing->setParent(row); trailing->setMaximumWidth(96); h->addWidget(trailing, 0); }
        lay->addWidget(row);
        return row;
    };
    // A visibility layer, not a second render-mode control.
    //
    // It used to mirror the Isosurface/Volume segmented control, so clearing it
    // just switched to Isosurface — which the selector two rows above already
    // does, and which left the user with no way to say "show me the cube box and
    // the slice, without the rendering on top". That is what a LAYERS entry is
    // for, so this now hides whichever of the two is mounted and leaves the mode
    // alone. Hence the label: "Volume" named one of the two things it governs.
    {
        auto *row = new QWidget();
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(8);
        auto *cb = new QCheckBox(u"3D rendering"_s, row);
        cb->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;").arg(fg));
        cb->setToolTip(u"Show the volume or isosurface. Clear it to leave just the "
                       u"cube outline, the cutting plane and any overlays - the "
                       u"Isosurface / Volume selector above chooses which of the "
                       u"two is drawn when this is on."_s);
        cb->setChecked(m_show3dRendering);
        QObject::connect(cb, &QCheckBox::clicked, this, [this](bool on) {
            m_show3dRendering = on;
            apply3dRenderingVisibility();
        });
        h->addWidget(cb, 1);
        lay->addWidget(row);
        m_layerRowVolume = row;
    }
    m_layerRowCuttingPlane = layerCheck(u"Cutting plane"_s, actionShowCuttingPlane, QString(),
                                        nullptr);

    // The opacity slider gets its own labelled row, indented under the checkbox
    // it belongs to. Trailing the checkbox it was a bare slider with nothing to
    // say what it did — of the several things one might expect a slider next to
    // "Cutting plane" to move, position is the obvious guess and opacity is the
    // answer. It also follows the checkbox: a control for a layer that is off is
    // not worth the row.
    if (m_cuttingPlaneOpacitySlider) {
        rehost(m_cuttingPlaneOpacitySlider);
        m_cuttingPlaneOpacitySlider->setToolTip(u"Opacity of the cutting plane."_s);
        // A row of the dock's label/value grid, like every other: its slider
        // starts where the fields above and below it do.
        auto *row = visivo::dock::makeKeyValueRow(u"Opacity"_s, m_cuttingPlaneOpacitySlider, root);
        lay->addWidget(row);
        m_layerRowCuttingPlaneOpacity = row;

        // One predicate, shared with the pane filter. An earlier version asked
        // m_layerRowCuttingPlane->isVisible(), which is false while LAYERS is
        // merely collapsed — so toggling the plane from the View menu with the
        // section shut hid this row, and expanding the section did not bring it
        // back, because expanding shows the parent without re-running the filter.
        if (actionShowCuttingPlane)
            QObject::connect(actionShowCuttingPlane, &QAction::toggled, row,
                             [this](bool) { updateCuttingPlaneOpacityRowVisibility(); });
        updateCuttingPlaneOpacityRowVisibility();
    }
    {   // The plane's colour map: the SAME table as the 2-D slice's (lutSlice), so the two
        // change together. Same picker and Edit as the 2-D Display page.
        QToolButton *edit = nullptr;
        QWidget *row = colourMapPickerRow(root, m_planeLutCombo, edit);
        row->setToolTip(u"Same colours as the 2-D slice"_s);
        m_planeLutCombo->setToolTip(u"Same colours as the 2-D slice"_s);
        edit->setToolTip(u"Same colours as the 2-D slice: edits its colour table"_s);
        lay->addWidget(row);
        m_layerRowCuttingPlaneColourMap = row;
        QObject::connect(m_planeLutCombo, &QComboBox::currentTextChanged, this,
                         [this](const QString &name) {
                             if (!visivo::colourmap::isMoreMaps(name))   // answered on activation
                                 this->setCuttingPlaneColorMap(name);
                         });
        visivo::colourmap::bindMoreMaps(m_planeLutCombo, this, [this]() {
            const QString picked =
                    visivo::colourmap::pickFromRegistry(this, this->m_activeSliceLutName);
            if (!picked.isEmpty())
                this->setCuttingPlaneColorMap(picked);
            this->syncCuttingPlaneLutPicker();   // back to what is active
        });
        QObject::connect(edit, &QToolButton::clicked, this, [this]() { this->showLUTCustomizer(); });
        this->syncCuttingPlaneLutPicker();
        updateCuttingPlaneOpacityRowVisibility();
    }

    if (QWidget *catalogueRow = layerCheck(
                u"Catalogue sources"_s, actionShowCatalogueOverlay,
                u"Load a catalogue first: Tools \u25b8 Load Catalogue Overlay."_s, nullptr);
        catalogueRow && actionShowCatalogueOverlay) {
        // Gone with the catalogue tools on a cube without sky coordinates
        // (applyMomentToolGate hides the action).
        QAction *act = actionShowCatalogueOverlay;
        // The box's text says "N of M shown" once some sources are hidden (#967).
        m_catalogueLayerCheck = catalogueRow->findChild<QCheckBox *>();
        refreshCatalogueLayerLabel();
        catalogueRow->setVisible(act->isVisible());
        QObject::connect(act, &QAction::changed, catalogueRow, [catalogueRow, act]() {
            if (catalogueRow->isHidden() == act->isVisible())
                catalogueRow->setVisible(act->isVisible());
        });
    }
    m_layerRow3dWcsAxes = layerCheck(remoteHasCelestialAxes() ? u"3D WCS axes"_s : u"3D axes"_s,
                                     actionShow3dWcsAxes, QString(), nullptr);

    // Again, now that the rows exist. The call above runs while building the
    // DISPLAY section, before any of these are constructed, so it set nothing —
    // and every row would have stayed visible until the first pane change.
    updateDisplaySectionForActivePane();

    // NO tools section here. The left dock answers "how is this view drawn" —
    // colour map, scale, clip, layers, slice animation — and the tool list
    // answers "what can I compute", which is Inspector ▸ Analysis's question. A
    // second copy of the same thirty actions in this panel had no authority
    // (which one is canonical?) and sat away from the state that belongs to it:
    // the gating tooltips and the SPECTRUM controls of the product a tool just
    // produced both live in the Inspector. Reach is covered by the Tools menu
    // and ⌘K, and the Inspector's rail expands in one click (user request).

    // ── A simulation volume's display controls: slice axis and position, units
    // and time, the fields, the AMR mesh (issue #684). They decide how the data
    // looks, so they are here with DISPLAY and LAYERS, not in the Inspector.
    this->addSimulationDisplaySections(rootLay);
    // A radio cube's brightness unit is display too: its own UNITS section.
    this->addBrightnessDisplaySection(rootLay);

    // No INTERACTION section any more: its one control, "Pick spectrum on cutting
    // plane", is a tool, and tools are switched on from Tools ▸ Spectral (and the
    // Inspector's Analysis list), which already list the same action (issue #684).

    // ── SLICE ANIMATION ▶ (collapsed) ─────────────────────────────────────────
    QVBoxLayout *anim = addSection(u"SLICE ANIMATION"_s, false, /*divider=*/false);
    {
        // The real controls, re-hosted. This section used to hold one line of
        // text sending the reader to the channel scrubber — which steps channels
        // by hand and is not what animation means. Play, Speed and Mode existed
        // all along, built and wired, on a page that is added to a hidden holder
        // and never shown; only the View menu could reach them.
        // Compact padding to go with the 28 px row step. The global theme gives
        // these controls a 13 px font and 8 px of vertical padding, which needs
        // more than 28 px — pinning the height alone would clip the ▶/⏸ glyph.
        const QString compactCss =
                QStringLiteral("font-family:'Lato'; font-size:11px; padding:2px 8px;");
        if (m_animPlayBtn) {
            rehost(m_animPlayBtn);
            m_animPlayBtn->setParent(nullptr);
            m_animPlayBtn->setStyleSheet(compactCss);
            m_animPlayBtn->setFixedHeight(28);
            anim->addWidget(m_animPlayBtn);
        }
        const auto labelled = [&](const QString &text, QWidget *w) {
            if (!w)
                return;
            auto *row = new QWidget();
            auto *h = new QHBoxLayout(row);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(8);
            auto *l = new QLabel(text, row);
            l->setStyleSheet(labelCss);
            h->addWidget(l, 0);
            rehost(w);
            w->setParent(row);
            w->setMinimumWidth(0);
            w->setStyleSheet(compactCss);
            h->addWidget(w, 1);
            row->setFixedHeight(28);   // the same row step as the rest of the dock
            anim->addWidget(row);
        };
        labelled(u"Speed"_s, m_animFpsCombo);
        labelled(u"Mode"_s, m_animModeCombo);
        if (!m_animPlayBtn && !m_animFpsCombo && !m_animModeCombo) {
            auto *ph = new QLabel(u"Animation controls are unavailable for this cube."_s);
            ph->setWordWrap(true);
            ph->setStyleSheet(labelCss);
            anim->addWidget(ph);
        }
    }

    rootLay->addStretch(1);   // stretch at the BOTTOM — sections stay flex:none

    // Instrumentation (measure, don't eyeball): if the content's minimum width
    // exceeds the dock viewport, the right side clips (h-scroll is off).
    QTimer::singleShot(0, root, [root]() {
        QWidget *vp = root->parentWidget();
        qDebug().noquote() << QStringLiteral(
                "[leftdock] content minWidth=%1  width=%2  viewport=%3  %4")
                .arg(root->minimumSizeHint().width())
                .arg(root->width())
                .arg(vp ? vp->width() : -1)
                .arg(vp && root->minimumSizeHint().width() <= vp->width()
                             ? u"OK (fits)"_s : u"OVERFLOW → clips"_s);
    });
    return root;
}

// Central-percentile clip range (CARTA-style): pct=99.9 keeps the central 99.9% of finite
// values, i.e. clip at the (100-pct)/2 and 100-(100-pct)/2 percentiles. pct=100 → min/max.
static bool percentileClipRange(vtkImageData *img, double pct, double &lo, double &hi)
{
    vtkDataArray *sc = img ? img->GetPointData()->GetScalars() : nullptr;
    if (!sc)
        return false;
    std::vector<double> v;
    const vtkIdType n = sc->GetNumberOfTuples();
    v.reserve(static_cast<size_t>(n));
    for (vtkIdType i = 0; i < n; ++i) {
        const double x = sc->GetComponent(i, 0);
        if (std::isfinite(x))
            v.push_back(x);
    }
    if (v.size() < 4)
        return false;
    std::sort(v.begin(), v.end());
    const double tail = std::clamp((100.0 - pct) / 2.0, 0.0, 50.0) / 100.0;
    auto at = [&](double f) {
        const double idx = f * static_cast<double>(v.size() - 1);
        const size_t i0 = static_cast<size_t>(idx);
        const size_t i1 = std::min(i0 + 1, v.size() - 1);
        const double frac = idx - static_cast<double>(i0);
        return v[i0] * (1.0 - frac) + v[i1] * frac;
    };
    lo = at(tail);
    hi = at(1.0 - tail);
    if (!(hi > lo)) {
        lo = v.front();
        hi = v.back();
    }
    return hi > lo;
}

Pane2DView *vtkWindowCube::activePane2DView() const
{
    if (m_activePane < 0 || m_activePane > 3)
        return nullptr;
    if (m_slots[m_activePane].view.kind != ViewId::Product)
        return nullptr;
    // #5: only an IMAGE product (m_products2d) has a Pane2DView. A spectrum product
    // (m_products1d) renders a ProfileWidget — return null so the DISPLAY dock / LUT strip
    // never operate on a stale/empty 2-D view for it.
    if (!m_products2d.contains(m_slots[m_activePane].view.productId))
        return nullptr;
    return m_paneViews[m_activePane];
}

// ── §5.4 follow-up: DISPLAY-page dispatch (Product pane vs 2D Slice) ─────────────
bool vtkWindowCube::activePaneIsSlice() const
{
    return m_activePane >= 0 && m_activePane < 4
            && m_slots[m_activePane].view.kind == ViewId::Slice2D;
}

vtkImageData *vtkWindowCube::activeDisplayImageData() const
{
    if (Pane2DView *pv = activePane2DView())
        return pv->imageData();
    if (activePaneIsSlice() && this->remoteSliceDisplaySource)
        return vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0));
    return nullptr;
}

QString vtkWindowCube::activeDisplayColorMapName() const
{
    if (Pane2DView *pv = activePane2DView())
        return pv->colorMapName();
    if (activePaneIsSlice())
        return this->m_activeSliceLutName;
    return QString();
}

LutScale::Mode vtkWindowCube::activeDisplayScale() const
{
    if (Pane2DView *pv = activePane2DView())
        return pv->scale();
    if (activePaneIsSlice())
        return this->m_sliceScaleMode;
    return LutScale::Mode::Linear;
}

double vtkWindowCube::activeDisplayRangeLo() const
{
    return this->activeDisplayRange()[0];
}

double vtkWindowCube::activeDisplayRangeHi() const
{
    return this->activeDisplayRange()[1];
}

std::array<double, 2> vtkWindowCube::activeDisplayRange() const
{
    std::array<double, 2> range{ 0., 0. };
    if (Pane2DView *pv = activePane2DView())
        range = { pv->rangeMin(), pv->rangeMax() };
    else if (activePaneIsSlice() && this->lutSlice)
        range = { this->lutSlice->GetTableRange()[0], this->lutSlice->GetTableRange()[1] };
    // The range applied: on the Log scale a table may hold a Min of 0 that the
    // colours start above (#1050).
    if (range[1] > range[0])
        return LutScale::rangeFor(this->activeDisplayScale(), range[0], range[1]);
    return range;
}

void vtkWindowCube::setActiveDisplayColorMap(const QString &name)
{
    // §5.4b: a non-curated pick becomes this pane's persistent custom entry (top of the
    // popover + combo), replacing any prior one. Curated picks never clear it; MinMax is a
    // range mode, never a colormap, so it never becomes a custom entry.
    if (m_activePane >= 0 && m_activePane < 4 && !name.isEmpty() && name != u"MinMax"_s
        && !visivo::colourmap::curated().contains(name))
        m_paneCustomColorMap[m_activePane] = name;
    if (Pane2DView *pv = activePane2DView()) {
        pv->setColorMapName(name);   // emits lutChanged → strip refresh + Linked propagate
        return;
    }
    if (activePaneIsSlice()) {
        applySliceLutByName(name);   // rebuilds lutSlice; renders if the slice is on screen
        if (this->sliceWin)
            this->sliceWin->Render();
        refreshPaneLutStrip(m_activePane);   // §5.4: slice strip mirrors the new colormap
    }
}

// Anchor the slice LUT's log floor at the data's own faint end, rather than
// letting LutScale fall back to max x 1e-6 — six fixed decades on a map with two
// or three of real dynamic range leaves the whole bright end crammed into the
// top of the ramp.
//
// Returns false when log was asked for and the image has no positive values; the
// caller must then leave m_sliceScaleMode alone and tell the user. Only on the
// transition into log: re-anchoring while already logarithmic would discard a
// lower bound the user had set by hand.
bool vtkWindowCube::anchorSliceLogFloor(LutScale::Mode mode)
{
    if (mode != LutScale::Mode::Log || this->m_sliceScaleMode == mode || !this->lutSlice)
        return true;
    // The SLICE, not activeDisplayImageData(): this is called for a linked update
    // too, which has no active-pane restriction, and that accessor answers with
    // whatever pane has focus — a moment map, a product, or nothing at all when
    // the 3-D view is active. Anchoring lutSlice against another pane's pixels
    // would accept log for a slice with nothing positive in it, or refuse a good
    // slice because the focus happened to be elsewhere.
    auto *sliceImg = vtkImageData::SafeDownCast(
            this->remoteSliceDisplaySource->GetOutputDataObject(0));
    // No slice yet is not the same as a slice with nothing positive. A linked
    // window can be told to go logarithmic before its first channel has arrived,
    // and refusing there would drop the request for good — the peer would stay
    // in log and this window in linear until some later, unrelated LUT edit.
    // Accept it; applyRemoteSliceResult() samples the floor when the pixels land.
    if (!sliceImg || sliceImg->GetNumberOfPoints() <= 1)
        return true;
    const double floorValue = LutScale::sampledPositiveFloor(sliceImg);
    if (!(floorValue > 0.0))
        return false;
    const double *cur = this->lutSlice->GetTableRange();
    // A map's range floored by the stretch is still the one it came with (no user chose it).
    const bool installed = cur[0] == this->m_backdropInstalledRange[0]
            && cur[1] == this->m_backdropInstalledRange[1];
    this->lutSlice->SetTableRange(floorValue, std::max(cur[1], floorValue * (1.0 + 1e-6)));
    if (installed) {
        const double *now = this->lutSlice->GetTableRange();
        this->m_backdropInstalledRange = { now[0], now[1] };
    }
    return true;
}

void vtkWindowCube::setActiveDisplayScale(LutScale::Mode mode)
{
    if (Pane2DView *pv = activePane2DView()) {
        pv->setScale(mode);   // emits lutChanged → strip refresh + Linked propagate
        return;
    }
    if (activePaneIsSlice()) {
        if (!anchorSliceLogFloor(mode)) {
            this->statusBar()->showMessage(
                    u"Log scale needs positive values, and this image has none."_s, 4000);
            updateDisplaySectionForActivePane();   // control back on the real scale
            return;
        }
        this->m_sliceScaleMode = mode;
        applySliceLutByName(this->m_activeSliceLutName);   // re-apply the stretch at range
        // A log stretch moved the low end to the pixels' floor: Clip shows it.
        this->syncSliceHistogram(/*resample=*/false);
        this->showClipFields(/*leaveFocused=*/false);
        if (this->sliceWin)
            this->sliceWin->Render();
    }
}

void vtkWindowCube::setActiveDisplayRange(double lo, double hi)
{
    if (activePane2DView()) {
        this->setPaneDisplayRange(m_activePane, lo, hi);
        return;
    }
    if (activePaneIsSlice() && this->lutSlice)
        this->applySliceDisplayRange(lo, hi);
}

void vtkWindowCube::setPaneDisplayRange(int slot, double lo, double hi)
{
    // Typed, a preset or a percentile: the user's range once it is accepted, also when
    // it equals the one in force (no rangeChanged then), on the linked panes too;
    // kept on a recompute (#752).
    if (!visivo::momentrange::rangeActionApplied(m_paneRange, slot, linkedRangePeers(slot), lo,
                                                 hi))
        return;
    m_paneViews[slot]->setRange(lo, hi);   // emits rangeChanged → dock sync + Linked propagate
}

void vtkWindowCube::applySliceDisplayRange(double lo, double hi)
{
    if (!this->lutSlice || !std::isfinite(lo) || !std::isfinite(hi) || hi <= lo)
        return;
    LutScale::setRange(this->lutSlice, this->m_sliceScaleMode, lo, hi);
    this->lutSlice->Build();
    this->setSliceRangeLocked(true);   // a chosen range must survive the next channel
    this->m_backdropRangeFollows = false;   // …and a recompute of the map on the slice
    this->layout2dPaneFor(/*slice=*/true, /*force=*/false);
    if (this->sliceWin)
        this->sliceWin->Render();
    // The clip fields must show the range now in force (Cube range, presets):
    // stale values would be re-applied the next time a field loses focus.
    if (!m_applyingPaneDisplay)
        updateDisplaySectionForActivePane();
    // An open histogram's markers go where the range is, whoever chose it (a clip field, a
    // percentile, the histogram's own drag, which finds them already there).
    this->syncSliceHistogram(/*resample=*/false);
}

void vtkWindowCube::setSliceRangeLocked(bool locked)
{
    this->m_sliceRangeLocked = locked;
    if (m_sliceRangeLock && m_sliceRangeLock->isChecked() != locked) {
        const QSignalBlocker block(m_sliceRangeLock);
        m_sliceRangeLock->setChecked(locked);
    }
}

void vtkWindowCube::sliceGridDims(int dims[3]) const
{
    dims[0] = dims[1] = dims[2] = 0;
    if (auto *slice = vtkImageData::SafeDownCast(
                this->remoteSliceDisplaySource->GetOutputDataObject(0)))
        slice->GetDimensions(dims);
    // A wide channel is shown strided (issue #381): compare with the plane, not its samples.
    if (this->m_sliceBackdropProductId.isEmpty() && this->m_displayedSliceGrid[2] > 1) {
        dims[0] = this->m_displayedSliceGrid[0];
        dims[1] = this->m_displayedSliceGrid[1];
    }
}

bool vtkWindowCube::fitsSliceGrid(const QString &key, const Product2D &p, const int dims[3]) const
{
    if (!p.imageData || p.hasRegionOrigin || key == channelMirrorId() || isVariableRow(key))
        return false;   // a cropped map is not on the slice's pixel grid; channels are channels
    int pd[3] = { 0, 0, 0 };
    p.imageData->GetDimensions(pd);
    return !(dims[0] > 1 && (pd[0] != dims[0] || pd[1] != dims[1]));
}

bool vtkWindowCube::isSliceBackdropCandidate(const QString &productId) const
{
    const auto it = m_products2d.constFind(productId);
    if (it == m_products2d.constEnd())
        return false;
    int dims[3];
    sliceGridDims(dims);
    return fitsSliceGrid(it.key(), it.value(), dims);
}

QList<QPair<QString, QString>> vtkWindowCube::sliceBackdropCandidates() const
{
    QList<QPair<QString, QString>> out;
    int dims[3];
    sliceGridDims(dims);
    for (auto it = m_products2d.constBegin(); it != m_products2d.constEnd(); ++it) {
        if (!fitsSliceGrid(it.key(), it.value(), dims))
            continue;
        const Product2D &p = it.value();
        out.append({ it.key(), p.label.isEmpty() ? it.key() : p.label });
    }
    std::sort(out.begin(), out.end(),
              [](const auto &a, const auto &b) { return a.second < b.second; });
    return out;
}

void vtkWindowCube::refreshSliceBackdropCombo()
{
    if (!m_sliceBackdropProductId.isEmpty() && !m_products2d.contains(m_sliceBackdropProductId))
        setSliceBackdrop(QString());   // its product is gone
}

int vtkWindowCube::channelMirrorSlot() const
{
    const QString mirror = channelMirrorId();
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product && m_slots[i].view.productId == mirror)
            return i;
    return -1;
}

void vtkWindowCube::updateChannelMirror(vtkImageData *img, double lo, double hi)
{
    auto it = m_products2d.find(channelMirrorId());
    if (it == m_products2d.end() || !img)
        return;
    it->imageData = img;
    it->statsComputed = false;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product && m_slots[i].view.productId == it.key()
            && m_paneViews[i]) {
            Pane2DView *pv = m_paneViews[i];
            // A range the user set on the Channels pane (clip fields, presets,
            // window/level) differs from the one we installed: keep it, as the
            // slice keeps a chosen range across channels.
            const double tol = 1e-9 * std::max({ 1.0, std::abs(pv->rangeMin()), std::abs(pv->rangeMax()) });
            if (!m_channelMirrorUserRange && pv->lutInitialized()
                && (std::abs(pv->rangeMin() - m_channelMirrorInstalledRange[0]) > tol
                    || std::abs(pv->rangeMax() - m_channelMirrorInstalledRange[1]) > tol))
                m_channelMirrorUserRange = true;   // sticky until the mirror goes
            const double useLo = m_channelMirrorUserRange ? pv->rangeMin() : lo;
            const double useHi = m_channelMirrorUserRange ? pv->rangeMax() : hi;
            pv->setImageData(img, useLo, useHi);
            // Contours of the Channels pane follow the channel on screen.
            this->syncProductContours();
            pv->render();
            it->imageRange = { useLo, useHi };
            // What the pane ACTUALLY holds (a log stretch floors a non-positive
            // minimum): comparing against the request would read that as a user edit.
            if (!m_channelMirrorUserRange)
                m_channelMirrorInstalledRange = { pv->rangeMin(), pv->rangeMax() };
        }
}

QString vtkWindowCube::paneSurfaceKey(int slot) const
{
    // The channels mirror shows the channels: the surface the slice has with no map.
    const QString &id = m_slots[slot].view.productId;
    return id == channelMirrorId() ? QString() : id;
}

QList<ChannelOverlay *> vtkWindowCube::channelOverlays() const
{
    QList<ChannelOverlay *> out;
    if (this->channelOverlay)
        out << this->channelOverlay.data();
    if (this->channelOverlay2d)
        out << this->channelOverlay2d.data();
    return out;
}

void vtkWindowCube::attachChannelBar2d(QWidget *host)
{
    if (!this->channelOverlay2d || !host)
        return;
    // The view the bar sits on keeps room for it below its axes (and the one it
    // leaves gives that room back), so the bar never covers the x labels.
    const auto paneFor = [this](QWidget *w) -> Pane2DView * {
        for (Pane2DView *pv : m_paneViews)
            if (pv && pv->widget() == w)
                return pv;
        return nullptr;
    };
    QWidget *cur = this->channelOverlay2d->parentWidget();
    if (cur != host) {
        if (cur) {
            cur->removeEventFilter(this->channelOverlay2d);
            if (Pane2DView *pv = paneFor(cur))
                pv->setBottomReserve(0);
        }
        this->channelOverlay2d->setParent(host);
        host->installEventFilter(this->channelOverlay2d);
    }
    if (Pane2DView *pv = paneFor(host))
        pv->setBottomReserve(ChannelOverlay::reservedHeight());
}

int vtkWindowCube::momentPaneForSliceTools() const
{
    const auto candidates = sliceBackdropCandidates();
    const auto usable = [&](int i) {
        if (i < 0 || i > 3 || !m_slots[i].frame || !m_slots[i].frame->isVisible()
            || m_slots[i].view.kind != ViewId::Product)
            return false;
        for (const auto &c : candidates)
            if (c.first == m_slots[i].view.productId)
                return true;
        return false;
    };
    if (usable(m_activePane))
        return m_activePane;
    for (int i = 0; i < 4; ++i)
        if (usable(i))
            return i;
    return -1;
}

bool vtkWindowCube::ensureSliceForTools()
{
    // The pane the user is working in decides: a tool armed while a moment pane is
    // ACTIVE draws on that moment, even with the 2D Slice on screen elsewhere.
    int candidate = momentPaneForSliceTools();
    bool activeIsMoment = candidate >= 0 && candidate == m_activePane;
    // The channel to seed a new Channels pane with: when retargeting, the current
    // mirror's — restoring the slice may still be fetching its channel, and the
    // slice's pixels would then be the old map's.
    vtkSmartPointer<vtkImageData> channelSeed;
    std::array<double, 2> channelSeedRange{ 0.0, 0.0 };
    if (activeIsMoment && !m_sliceBackdropProductId.isEmpty()) {
        if (auto mit = m_products2d.constFind(channelMirrorId()); mit != m_products2d.constEnd()) {
            channelSeed = mit->imageData;
            channelSeedRange = mit->imageRange;
        }
        // Already drawing on another map: put that one back first (its panes as
        // they were), then take this one from a clean layout.
        const int keepActive = m_activePane;
        setSliceBackdrop(QString());
        if (keepActive != m_activePane)
            setActivePane(keepActive);
        candidate = momentPaneForSliceTools();
        activeIsMoment = candidate >= 0 && candidate == m_activePane;
    }
    if (slice2dVisible() && !activeIsMoment)
        return true;
    const int slot = candidate;
    if (slot < 0)
        return false;
    const QString productId = m_slots[slot].view.productId;
    // The map's look AS SHOWN in its pane (the user may have changed it there).
    m_pendingBackdropLook = {};
    if (Pane2DView *pv = m_paneViews[slot]; pv && pv->lutInitialized()) {
        m_pendingBackdropLook = { true, pv->colorMapName(), pv->scale(), pv->gamma(),
                                  pv->invert(), pv->clampOutliers(), pv->rangeMin(),
                                  pv->rangeMax(), m_paneRange[slot].userSet };
    }
    // The slice is one view: if another visible pane shows it, the two panes swap
    // (as the pane menu does), so that pane gets the map and none goes blank.
    int sliceSlot = -1;
    for (int i = 0; i < 4; ++i)
        if (i != slot && m_slots[i].view.kind == ViewId::Slice2D && m_slots[i].frame
            && m_slots[i].frame->isVisible()) {
            sliceSlot = i;
            break;
        }
    if (sliceSlot >= 0) {
        // That pane keeps the CHANNELS (display-only, following the channel bar):
        // seeded with the channel on screen now, with the slice's own colours.
        Product2D channels;
        const double *r = this->lutSlice ? this->lutSlice->GetTableRange() : nullptr;
        if (channelSeed) {
            channels.imageData = channelSeed;
            channels.imageRange = channelSeedRange;
        } else {
            channels.imageData = vtkImageData::SafeDownCast(
                    this->remoteSliceDisplaySource->GetOutputDataObject(0));
            channels.imageRange = r ? std::array<double, 2>{ r[0], r[1] }
                                    : std::array<double, 2>{ 0.0, 1.0 };
        }
        channels.lutName = this->m_activeSliceLutName;
        channels.scaleMode = this->m_sliceScaleMode;
        channels.gamma = this->m_sliceScaleGamma;
        channels.defaultScaleMode = channels.scaleMode;
        channels.defaultGamma = channels.gamma;
        channels.label = u"2D Slice"_s;   // what the user knows it as (#1001)
        channels.unit = this->m_brightnessUnit;
        m_products2d.insert(channelMirrorId(), channels);
        m_channelMirrorInstalledRange = channels.imageRange;
        m_channelMirrorUserRange = false;
    }
    m_slots[slot].view = { ViewId::Slice2D, {} };
    if (sliceSlot >= 0)
        m_slots[sliceSlot].view = { ViewId::Product, channelMirrorId() };
    clearViewFromOtherSlots(slot);
    mountView(slot);
    if (sliceSlot >= 0) {
        mountView(sliceSlot);
        // The baseline is what the pane installed (a log stretch floors the minimum).
        if (Pane2DView *mpv = m_paneViews[sliceSlot])
            m_channelMirrorInstalledRange = { mpv->rangeMin(), mpv->rangeMax() };
    }
    syncPick3d2d();
    refreshPaneChrome();
    layout2dPane(true);
    setActivePane(slot);
    m_sliceBackdropSlot = slot;
    setSliceBackdrop(productId);
    m_pendingBackdropLook = {};
    // The channel bar goes with the channels.
    if (sliceSlot >= 0 && m_paneViews[sliceSlot] && m_paneViews[sliceSlot]->widget()
        && this->channelOverlay2d) {
        QWidget *host = m_paneViews[sliceSlot]->widget();
        attachChannelBar2d(host);
        this->pushSpectralReadout(this->channelOverlay2d);
        this->channelOverlay2d->show();
        QResizeEvent ev(host->size(), host->size());
        QCoreApplication::sendEvent(host, &ev);   // place it at the host's bottom edge
    }
    this->refreshPvOverlay();   // the path on the channels too
    this->statusBar()->showMessage(
            u"The tool draws on %1. Choose 2D Slice in the pane's menu to see the channels."_s
                    .arg(m_products2d.value(productId).label),
            7000);
    return true;
}

void vtkWindowCube::setSliceBackdrop(const QString &productId)
{
    if (productId == m_sliceBackdropProductId)
        return;
    if (productId.isEmpty()) {
        const QString wornId = m_sliceBackdropProductId;
        const int wornSlot = m_sliceBackdropSlot;
        m_sliceBackdropProductId.clear();
        // The channel bar back on the slice.
        attachChannelBar2d(ui->vtkImage);
        // The layout as it was: the "Channels" pane becomes the slice again and the
        // map pane the map (unless something else was chosen there).
        const int mirrorSlot = channelMirrorSlot();
        if (mirrorSlot >= 0) {
            bool sliceElsewhere = false;
            for (int i = 0; i < 4; ++i)
                if (i != mirrorSlot && i != wornSlot && m_slots[i].view.kind == ViewId::Slice2D)
                    sliceElsewhere = true;
            if (wornSlot >= 0 && wornSlot < 4 && m_slots[wornSlot].view.kind == ViewId::Slice2D) {
                m_slots[wornSlot].view = { ViewId::Product, wornId };
            }
            m_slots[mirrorSlot].view = sliceElsewhere ? PaneView{ ViewId::Product, wornId }
                                                      : PaneView{ ViewId::Slice2D, {} };
            mountView(mirrorSlot);   // takes the slice widget first…
            if (wornSlot >= 0 && wornSlot < 4)
                mountView(wornSlot);   // …then the map's pane gets its own view
            m_products2d.remove(channelMirrorId());
        } else {
            m_products2d.remove(channelMirrorId());
        }
        // The channel's range comes back with it (and the lock as it was).
        // …and the slice's own colour map, stretch and range (taken off on entry).
        this->m_sliceScaleMode = this->m_sliceScaleBeforeBackdrop;
        this->m_sliceScaleGamma = this->m_sliceGammaBeforeBackdrop;
        this->m_sliceInvert = this->m_sliceInvertBeforeBackdrop;
        this->m_sliceBackdropSlot = -1;
        if (this->lutSlice) {
            this->lutSlice->SetUseBelowRangeColor(0);
            this->lutSlice->SetUseAboveRangeColor(0);
            if (this->m_sliceRangeBeforeBackdrop[1] > this->m_sliceRangeBeforeBackdrop[0])
                LutScale::setRange(this->lutSlice, this->m_sliceScaleMode,
                                   this->m_sliceRangeBeforeBackdrop[0],
                                   this->m_sliceRangeBeforeBackdrop[1]);
        }
        if (!this->m_sliceLutNameBeforeBackdrop.isEmpty())
            applySliceLutByName(this->m_sliceLutNameBeforeBackdrop);
        this->m_planeColours.followSlice();   // one table again, now the channel's is back
        this->setSliceRangeLocked(this->m_sliceRangeLockedBeforeBackdrop);
        if (this->channelOverlay)
            for (ChannelOverlay *co : this->channelOverlays())
                this->pushSpectralReadout(co);
        if (this->channelOverlay2d) {
            this->channelOverlay2d->show();   // channels on the slice again
            QResizeEvent ev(ui->vtkImage->size(), ui->vtkImage->size());
            QCoreApplication::sendEvent(ui->vtkImage, &ev);
        }
        const int channel = ui->spinSlice->value() - 1;
        this->m_displayedSliceIndex = -1;   // force the channel back onto the pane
        this->requestRemoteSlice(this->clampRemoteSliceIndex(channel));
    } else {
        auto it = m_products2d.constFind(productId);
        if (it == m_products2d.constEnd() || !it->imageData)
            return;
        if (m_sliceBackdropProductId.isEmpty() && this->lutSlice) {
            const double *r = this->lutSlice->GetTableRange();
            this->m_sliceRangeBeforeBackdrop = { r[0], r[1] };
            this->m_sliceRangeLockedBeforeBackdrop = this->m_sliceRangeLocked;
            this->m_sliceLutNameBeforeBackdrop = this->m_activeSliceLutName;
            this->m_sliceScaleBeforeBackdrop = this->m_sliceScaleMode;
            this->m_sliceGammaBeforeBackdrop = this->m_sliceScaleGamma;
            this->m_sliceInvertBeforeBackdrop = this->m_sliceInvert;
            this->m_planeColours.keepChannelLook();   // before the map's look goes on
        }
        m_sliceBackdropProductId = productId;
        this->m_slice2dLoadingActor->VisibilityOff();
        this->hideSliceDetail();
        this->remoteSliceDisplaySource->SetOutput(it->imageData);
        this->remoteSliceDisplaySource->Modified();
        this->sliceColors->SetInputData(it->imageData);
        // The map's OWN appearance — colour map, stretch, range, hidden out-of-range
        // pixels for a velocity field — so it looks as in its own pane.
        const BackdropLook &look = m_pendingBackdropLook;
        this->m_sliceScaleMode = look.valid ? look.scale : it->scaleMode;
        this->m_sliceScaleGamma = look.valid ? look.gamma : it->gamma;
        this->m_sliceInvert = look.valid && look.invert;
        const double lo = look.valid ? look.lo : it->imageRange[0];
        const double hi = look.valid ? look.hi : it->imageRange[1];
        const QString lutName = look.valid && !look.lutName.isEmpty() ? look.lutName : it->lutName;
        const bool clamp = look.valid ? look.clamp : it->clampOutliers;
        this->installBackdropRange(it->imageData, lo, hi);
        this->m_backdropRangeFollows = !look.userRange;
        if (!lutName.isEmpty())
            applySliceLutByName(lutName);
        if (this->lutSlice) {
            this->lutSlice->SetUseBelowRangeColor(clamp ? 1 : 0);
            this->lutSlice->SetUseAboveRangeColor(clamp ? 1 : 0);
            this->lutSlice->SetBelowRangeColor(0., 0., 0., 0.);
            this->lutSlice->SetAboveRangeColor(0., 0., 0., 0.);
        }
        // The map's own range; it does not leak into the channels (restored above).
        this->m_sliceRangeLocked = true;
        // The pane shows the map, not a channel: its channel bar would only confuse.
        // (The 3-D view keeps its own.)
        if (this->channelOverlay2d)
            this->channelOverlay2d->hide();
    }
    this->refreshSliceBarTitle();
    // An open histogram reads the map now. The channel is read when it arrives.
    if (!productId.isEmpty())
        this->syncSliceHistogram(/*resample=*/true);
    // With or without the channel bar the slice keeps a different bottom margin.
    this->layout2dPaneFor(/*slice=*/true, /*force=*/false);
    if (this->lutSlice)
        this->lutSlice->Build();
    this->refreshPvOverlay();
    if (this->regionValid)
        this->refreshRegionOverlay();
    this->refreshRegionListOverlay();
    this->layout2dPaneFor(/*slice=*/true, /*force=*/false);
    if (this->sliceWin)
        this->sliceWin->Render();
    refreshSliceBackdropCombo();
    // Pane title and menu show the map (or the slice again); the dock's range
    // fields follow the new image — unless this runs from inside the dock's own
    // repopulation (refreshSliceBackdropCombo dropping a vanished map).
    if (!m_applyingPaneDisplay) {
        refreshPaneChrome();
        updateDisplaySectionForActivePane();
    }
}

void vtkWindowCube::installBackdropRange(vtkImageData *map, double lo, double hi)
{
    if (!this->lutSlice)
        return;
    if (this->m_sliceScaleMode == LutScale::Mode::Log && !(lo > 0.0)) {
        const double floorValue = LutScale::sampledPositiveFloor(map);
        lo = floorValue > 0.0 ? floorValue : hi * 1e-6;
    }
    if (std::isfinite(lo) && std::isfinite(hi) && hi > lo)
        LutScale::setRange(this->lutSlice, this->m_sliceScaleMode, lo, hi);
    const double *r = this->lutSlice->GetTableRange();
    this->m_backdropInstalledRange = { r[0], r[1] };
}

void vtkWindowCube::showBackdropPixels(const Product2D &map)
{
    this->remoteSliceDisplaySource->SetOutput(map.imageData);
    this->remoteSliceDisplaySource->Modified();
    this->sliceColors->SetInputData(map.imageData);
    const double *r = this->lutSlice->GetTableRange();
    if (this->m_backdropRangeFollows && r[0] == this->m_backdropInstalledRange[0]
        && r[1] == this->m_backdropInstalledRange[1])
        this->installBackdropRange(map.imageData, map.imageRange[0], map.imageRange[1]);
    this->refreshSliceBarTitle();
    this->syncSliceHistogram(/*resample=*/true);
    if (this->sliceWin)
        this->sliceWin->Render();
}

void vtkWindowCube::showActiveDisplayLUTEditor()
{
    if (activePane2DView()) {
        showPaneLUTCustomizer();
        return;
    }
    if (activePaneIsSlice())
        showLUTCustomizer();   // the existing slice/3D customizer, already targets lutSlice
}

bool vtkWindowCube::activeDisplayInvert() const
{
    if (Pane2DView *pv = activePane2DView())
        return pv->invert();
    if (activePaneIsSlice())
        return this->m_sliceInvert;
    return false;
}

void vtkWindowCube::setActiveDisplayInvert(bool on)
{
    if (Pane2DView *pv = activePane2DView()) {
        pv->setInvert(on);   // emits lutChanged → strip refresh + Linked propagate
        return;
    }
    if (activePaneIsSlice()) {
        this->m_sliceInvert = on;
        applySliceLutByName(this->m_activeSliceLutName);   // rebuild + flip
        if (this->sliceWin)
            this->sliceWin->Render();
    }
}

void vtkWindowCube::resetActiveDisplayLut()
{
    // §5.4 Reset → the default appearance BY KIND. A Product pane re-seeds from the shared
    // product cache (the original colormap/scale/gamma/range the moment was registered
    // with); the Slice drops any stretch/invert and refits its full data range. The cache's
    // scaleMode and gamma are the stretch last chosen on a pane (#404), so the registered
    // ones are read from its defaults.
    if (Pane2DView *pv = activePane2DView()) {
        const QString pid = m_slots[m_activePane].view.productId;
        auto it = m_products2d.constFind(pid);
        if (it == m_products2d.constEnd())
            return;
        const Product2D &p = *it;
        {
            // Guarded so the signals of the reset don't propagate on their own; one explicit
            // full propagate after, which carries the cleared Invert to the linked panes.
            QScopedValueRollback<bool> guard(m_applyingPaneDisplay, true);
            pv->resetLut(p.imageRange[0], p.imageRange[1], p.lutName, p.defaultScaleMode,
                         p.defaultGamma, p.clampOutliers);
        }
        // Back on the product's default: a recompute takes its next default (#752).
        m_paneRange[m_activePane].seeded();
        propagatePaneLutWithinWindow(m_activePane);
        updateDisplaySectionForActivePane();
        refreshPaneLutStrip(m_activePane);
        return;
    }
    if (activePaneIsSlice() && this->lutSlice) {
        this->m_sliceInvert = false;
        this->m_sliceScaleMode = LutScale::Mode::Linear;
        this->setSliceRangeLocked(false);   // back to each channel's own range
        vtkImageData *img = activeDisplayImageData();
        if (img) {
            double range[2] = { 0., 0. };
            img->GetScalarRange(range);
            if (std::isfinite(range[0]) && std::isfinite(range[1]) && range[1] > range[0])
                LutScale::setRange(this->lutSlice, this->m_sliceScaleMode, range[0], range[1]);
        }
        // Back to the default: a recompute of a map on the slice brings its own again.
        const double *now = this->lutSlice->GetTableRange();
        this->m_backdropInstalledRange = { now[0], now[1] };
        this->m_backdropRangeFollows = true;
        applySliceLutByName(this->m_activeSliceLutName);
        this->layout2dPaneFor(/*slice=*/true, /*force=*/false);
        if (this->sliceWin)
            this->sliceWin->Render();
        updateDisplaySectionForActivePane();
        refreshPaneLutStrip(m_activePane);
    }
}

bool vtkWindowCube::volumeLutStripShown() const
{
    // The volume's map is a Volume-mode control, as the Display colour map is.
    return ui && ui->actionVolume && ui->actionVolume->isChecked();
}

void vtkWindowCube::refresh3dPaneLutStrips()
{
    for (int slot = 0; slot < 4; ++slot)
        if (m_slots[slot].view.kind == ViewId::View3D)
            refreshPaneLutStrip(slot);
}

void vtkWindowCube::refreshPaneLutStrip(int slot)
{
    // §5.4: the header strip mirrors THIS pane's colormap. Visible for a 2-D LUT pane (a
    // Product with cached pixels, or the 2D Slice) and for the 3-D view in Volume mode
    // (#997); hidden for a surface, a Spectrum and None.
    if (slot < 0 || slot > 3 || !m_slots[slot].lutBtn)
        return;
    QToolButton *btn = m_slots[slot].lutBtn;
    const PaneView &v = m_slots[slot].view;
    QString cmap;
    if (v.kind == ViewId::Product && m_paneViews[slot] && m_products2d.contains(v.productId))
        cmap = m_paneViews[slot]->colorMapName();   // image product only (a spectrum has no LUT)
    else if (v.kind == ViewId::Slice2D)
        cmap = m_activeSliceLutName;
    else if (v.kind == ViewId::View3D)
        cmap = m_activeColorMapName;
    const bool show = !cmap.isEmpty()
            && visivo::paneLutStripShown(v.kind == ViewId::Slice2D, v.kind == ViewId::Product,
                                         v.kind == ViewId::View3D, volumeLutStripShown());
    btn->setVisible(show);
    if (show)
        btn->setIcon(QIcon(CubeUiAssembler::buildLutPreview(cmap, 30, 9)));
}

void vtkWindowCube::showPaneLutStripPopover(int slot)
{
    using namespace Qt::StringLiterals;
    if (slot < 0 || slot > 3)
        return;
    // Clicking the strip activates the pane so the activeDisplay* dispatch targets it, then
    // offers the one-click colormap list + Edit/Invert/Reset — the same per-pane state the
    // left dock writes (§5.4).
    setActivePane(slot);
    const PaneView &v = m_slots[slot].view;
    const bool is2dLut = (v.kind == ViewId::Product && m_products2d.contains(v.productId))
            || v.kind == ViewId::Slice2D;   // spectrum products have no colormap popover (#5)
    // The 3-D view's popover drives the volume's map (Volume mode only, #997).
    const bool isVolumeLut = v.kind == ViewId::View3D && volumeLutStripShown();
    if (!is2dLut && !isVolumeLut)
        return;

    auto *menu = new QMenu(m_slots[slot].lutBtn ? m_slots[slot].lutBtn.data() : nullptr);
    menu->setToolTipsVisible(true);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const QString current = isVolumeLut ? m_activeColorMapName : activeDisplayColorMapName();
    // Sync the pane's custom entry to the current map right here — covers the same-active-pane
    // open where a non-curated current arrived via a path that didn't go through
    // setActiveDisplayColorMap (e.g. a legacy combo), so the current row is present + marked
    //. Never MinMax (a range mode).
    if (!isVolumeLut && !current.isEmpty() && current != u"MinMax"_s
        && !visivo::colourmap::curated().contains(current))
        m_paneCustomColorMap[slot] = current;
    const QLatin1StringView fg(VisivoTheme::kOnSurface());
    const QLatin1StringView fg2(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView line(VisivoTheme::kOutline());

    // §5.4b: custom rows (not plain checkable QActions) so the CURRENT map is visibly marked
    // — check on the right edge, semibold kOnSurface label, an rgba(4,138,191,0.14) fill with
    // a 1 px kOutline border — the app's selected-list-row treatment. Exactly one is marked.
    auto addMapRow = [&](const QString &qn) {
        const bool cur = (qn == current);
        auto *row = new QWidget(menu);
        row->setCursor(Qt::PointingHandCursor);
        row->setStyleSheet(cur ? QStringLiteral("background:rgba(4,138,191,0.14);"
                                                "border:1px solid %1;border-radius:3px;")
                                         .arg(line)
                               : u"background:transparent;border:1px solid transparent;"_s);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(8, 3, 8, 3);
        h->setSpacing(8);
        auto *sw = new QLabel(row);
        sw->setPixmap(CubeUiAssembler::buildLutPreview(qn, 40, 12));
        sw->setAttribute(Qt::WA_TransparentForMouseEvents);
        h->addWidget(sw, 0);
        auto *name = new QLabel(qn, row);
        name->setAttribute(Qt::WA_TransparentForMouseEvents);
        name->setStyleSheet(QStringLiteral("color:%1;font-family:'Lato';font-size:11px;%2")
                                    .arg(cur ? fg : fg2, cur ? u"font-weight:600;"_s : QString()));
        h->addWidget(name, 1);
        auto *check = new QLabel(cur ? u"✓"_s : QString(), row);
        check->setAttribute(Qt::WA_TransparentForMouseEvents);
        check->setStyleSheet(QStringLiteral("color:%1;font-size:11px;font-weight:700;")
                                     .arg(QLatin1StringView(VisivoTheme::kPrimary())));
        h->addWidget(check, 0);
        auto *wa = new QWidgetAction(menu);
        wa->setDefaultWidget(row);
        auto *filter = new RowClickFilter(menu);
        filter->onClick = [this, slot, qn, menu, isVolumeLut]() {
            setActivePane(slot);
            if (isVolumeLut) {
                applyColorMapByName(qn);   // the volume, its bar and the Display combo
            } else {
                setActiveDisplayColorMap(qn);
                updateDisplaySectionForActivePane();
            }
            refreshPaneLutStrip(slot);
            menu->close();
        };
        row->installEventFilter(filter);
        menu->addAction(wa);
    };
    // A non-standard pick (from More maps…) persists as the 7th row at the TOP, above the six.
    // The volume's own non-curated map is shown from the volume, not kept per pane.
    const QString topMap = isVolumeLut ? current : m_paneCustomColorMap[slot];
    if (visivo::colourmap::isListable(topMap) && !visivo::colourmap::curated().contains(topMap))
        addMapRow(topMap);
    for (const QString &qn : visivo::colourmap::curated())
        addMapRow(qn);
    menu->addSeparator();
    QObject::connect(menu->addAction(visivo::colourmap::moreMapsLabel()), &QAction::triggered, this,
                     [this, slot, isVolumeLut]() {
                         setActivePane(slot);
                         if (isVolumeLut)
                             pickVolumeColorMap();
                         else
                             showMoreColorMapsDialog();
                     });
    menu->addSeparator();
    QObject::connect(menu->addAction(u"Edit LUT…"_s), &QAction::triggered, this,
                     [this, slot, isVolumeLut]() {
                         setActivePane(slot);
                         if (isVolumeLut)
                             showLUTCustomizer3D();
                         else
                             showActiveDisplayLUTEditor();
                     });
    if (isVolumeLut) {
        // The volume has no invert and no per-kind default: nothing more to offer.
        QToolButton *volBtn = m_slots[slot].lutBtn;
        menu->popup(volBtn ? volBtn->mapToGlobal(QPoint(0, volBtn->height())) : QCursor::pos());
        return;
    }
    QAction *inv = menu->addAction(u"Invert"_s);
    inv->setCheckable(true);
    inv->setChecked(activeDisplayInvert());
    QObject::connect(inv, &QAction::triggered, this, [this, slot](bool on) {
        setActivePane(slot);
        setActiveDisplayInvert(on);
        updateDisplaySectionForActivePane();
        refreshPaneLutStrip(slot);
    });
    QObject::connect(menu->addAction(u"Reset"_s), &QAction::triggered, this,
                     [this, slot]() { setActivePane(slot); resetActiveDisplayLut(); });

    QToolButton *btn = m_slots[slot].lutBtn;
    menu->popup(btn ? btn->mapToGlobal(QPoint(0, btn->height())) : QCursor::pos());
}

void vtkWindowCube::showMoreColorMapsDialog()
{
    // Applies to the active display target (the pane the popover / combo was opened for).
    // exec() spins a nested loop — async work could change the active pane. Re-assert the
    // pane this picker was opened for before applying.
    const int slot = m_activePane;
    const QString picked = visivo::colourmap::pickFromRegistry(this, activeDisplayColorMapName());
    if (!picked.isEmpty()) {
        if (slot >= 0 && slot < 4)
            setActivePane(slot);
        setActiveDisplayColorMap(picked);
        updateDisplaySectionForActivePane();
        if (m_activePane >= 0 && m_activePane < 4)
            refreshPaneLutStrip(m_activePane);
    }
}

void vtkWindowCube::pickVolumeColorMap()
{
    // exec() spins a nested loop: the combo is put back to the active map whatever came
    // of it, so a cancelled "More maps…" does not stay on the combo.
    const QString picked = visivo::colourmap::pickFromRegistry(this, m_activeColorMapName);
    if (!picked.isEmpty())
        applyColorMapByName(picked);
    if (auto *combo = m_uiAssembler ? m_uiAssembler->lutCombo() : nullptr)
        visivo::colourmap::show(combo, m_activeColorMapName);
}

void vtkWindowCube::flashPaneLutStrip(int slot)
{
    // §5.5: a ~400ms confirmation flash on a pane that just RECEIVED a linked LUT, so the
    // propagation is visible ("correct implementation = no effect = looks broken").
    if (slot < 0 || slot > 3 || !m_slots[slot].lutBtn)
        return;
    QPointer<QToolButton> btn = m_slots[slot].lutBtn;
    const QLatin1StringView pri(VisivoTheme::kPrimary());
    const QString base =
            u"QToolButton{background:transparent;border:1px solid #2A3238;border-radius:2px;"
            u"padding:1px;}QToolButton:hover{border-color:%1;}"_s.arg(pri);
    btn->setStyleSheet(u"QToolButton{background:rgba(4,138,191,0.28);border:2px solid %1;"
                       u"border-radius:2px;padding:0px;}"_s.arg(pri));
    QTimer::singleShot(400, btn, [btn, base]() {
        if (btn)
            btn->setStyleSheet(base);
    });
}

void vtkWindowCube::refreshLinkedFacetChips()
{
    // Linking needs something to link to: >1 pane in this window OR >1 open cube
    // window (cross-window sync). The master used to stay clickable regardless,
    // as a preference armable before any peer existed — but then it reads as an
    // available tool whose only effect is a "enable it on another cube" hint, so
    // it is gated on real targets now (the Tools ▸ Link Views action is gated
    // with it, in applyMomentToolGate, and states the reason).
    // Disabled chips keep their checked state, so re-enabling restores the choice.
    const bool hasLinkTargets =
            (m_paneCount > 1 || s_registry.size() > 1 || vtkWindowImage::openCount() > 0);
    if (m_paneToolbar)
        m_paneToolbar->setLinkAvailable(hasLinkTargets, m_linkViews);
    PaneToolbar::setChipChecked(m_linkCameraChip, m_linkCamera);
    PaneToolbar::setChipChecked(m_linkChannelChip, m_linkChannel);
    PaneToolbar::setChipChecked(m_linkLutChip, m_linkLut);
    PaneToolbar::setChipChecked(m_linkRenderChip, m_linkRender);
    PaneToolbar::setChipChecked(m_linkBlendChip, m_linkBlend);
    // Every call site of this function is exactly a moment when the link-target
    // count can have changed (pane layout, a window opening or closing), so it
    // is also where the Link Views ACTION — menu + dock + Inspector — is re-gated.
    applyMomentToolGate();
}

void vtkWindowCube::showLinkNoReceiverHint(int srcSlot)
{
    // §5.5: Linked·LUT is on but nothing else shows this product, so the change had no
    // visible peer. Say it once (per layout) near the chip rather than leaving the user to
    // wonder why "Linked" did nothing.
    if (m_linkNoReceiverHintShown || srcSlot < 0 || srcSlot > 3)
        return;
    m_linkNoReceiverHintShown = true;
    const QString label = viewTitle(m_slots[srcSlot].view);
    const QString msg = QStringLiteral("Only pane showing %1 - nothing to link").arg(label);
    QWidget *anchor = m_linkLutChip ? m_linkLutChip.data()
                    : m_paneLinkedBtn ? m_paneLinkedBtn.data()
                                      : nullptr;
    if (anchor)
        QToolTip::showText(anchor->mapToGlobal(QPoint(0, anchor->height())), msg, anchor);
}

QWidget *vtkWindowCube::buildPaneDisplayPage()
{
    const QLatin1StringView fgMuted(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView pri(VisivoTheme::kPrimary());
    const QString labelCss =
            QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;").arg(fgMuted);

    auto *page = new QWidget();
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);

    // Color map + Edit (Edit → the active pane's OWN lookup table, §5.2).
    {
        QToolButton *edit = nullptr;
        lay->addWidget(colourMapPickerRow(page, m_paneLutCombo, edit));
        QObject::connect(m_paneLutCombo, &QComboBox::currentTextChanged, this,
                         [this](const QString &name) {
                             if (m_applyingPaneDisplay)
                                 return;
                             // "More maps…" is answered on activation, below.
                             if (!visivo::colourmap::isMoreMaps(name))
                                 setActiveDisplayColorMap(name);
                         });
        visivo::colourmap::bindMoreMaps(m_paneLutCombo, this, [this]() {
            if (m_applyingPaneDisplay)
                return;
            showMoreColorMapsDialog();
            updateDisplaySectionForActivePane();   // the combo back on the active map
        });
        QObject::connect(edit, &QToolButton::clicked, this,
                         [this]() { this->showActiveDisplayLUTEditor(); });
    }

    // Scale: the slice and every 2-D product pane (a column-density map spans
    // decades and needs Log as much as the slice does). Each Product pane keeps
    // its own; the product remembers the last choice for its next mount.
    {
        m_paneScaleRow = scaleSegmentRow(page, m_paneScaleSeg, this, [this](LutScale::Mode mode) {
            if (m_applyingPaneDisplay || mode == activeDisplayScale())
                return;
            setActiveDisplayScale(mode);
        });
        lay->addWidget(m_paneScaleRow);
    }

    // Same range, all channels (2D Slice only).
    {
        m_sliceRangeLock = new QCheckBox(u"Same range, all channels"_s, page);
        m_sliceRangeLock->setStyleSheet(labelCss);
        m_sliceRangeLock->setToolTip(
                u"Keep this colour range while you move through the channels, so emission "
                u"compares by colour from one channel to the next. Off: each channel is "
                u"stretched to its own minimum and maximum.\n\n"
                u"Choosing a range yourself (percentile, clip values, histogram, a drag on the "
                u"slice) turns this on."_s);
        auto *cubeBtn = new QToolButton(page);
        cubeBtn->setText(u"Cube range"_s);
        visivo::dock::styleLinkButton(cubeBtn);
        cubeBtn->setToolTip(u"Use the minimum and maximum of the whole cube for every channel "
                            u"(of the loaded cube: the preview's until the full resolution is "
                            u"loaded)."_s);
        m_sliceRangeLockRow = visivo::dock::makeCheckRow(m_sliceRangeLock, cubeBtn, page);
        lay->addWidget(m_sliceRangeLockRow);
        QObject::connect(m_sliceRangeLock, &QCheckBox::toggled, this, [this](bool on) {
            if (m_applyingPaneDisplay)
                return;
            setSliceRangeLocked(on);
        });
        QObject::connect(cubeBtn, &QToolButton::clicked, this, [this]() {
            const double lo = this->currentCubeVisibleRange[0];
            const double hi = this->currentCubeVisibleRange[1];
            if (!std::isfinite(lo) || !std::isfinite(hi) || hi <= lo) {
                this->statusBar()->showMessage(u"The cube's range is not known yet."_s, 3000);
                return;
            }
            setActiveDisplayRange(lo, hi);   // explicit range → locked
        });
    }

    // Symmetric about 0 (Moment only) — default on for velocity (mom1).
    {
        m_paneSymmetricRow = new QWidget();
        auto *h = new QHBoxLayout(m_paneSymmetricRow);
        h->setContentsMargins(0, 0, 0, 0);
        m_paneSymmetric = new QCheckBox(u"Symmetric about 0"_s, m_paneSymmetricRow);
        m_paneSymmetric->setStyleSheet(labelCss);
        // Only meaningful for a signed velocity field (Moment 1): force the colour range to
        // -v..+v so the diverging map puts systemic velocity (0) at the centre and shows
        // blueshift/redshift symmetrically. Meaningless for intensity (Moment 0) or width
        // (Moment 2), which are ≥ 0 — the row is hidden there.
        m_paneSymmetric->setToolTip(u"Centre the colour range on 0 (±max) so a velocity "
                                    u"field shows blueshift and redshift symmetrically."_s);
        h->addWidget(m_paneSymmetric, 1);
        m_paneSymmetricRow->setFixedHeight(28);
        lay->addWidget(m_paneSymmetricRow);
        QObject::connect(m_paneSymmetric, &QCheckBox::toggled, this, [this](bool on) {
            if (m_applyingPaneDisplay)
                return;
            Pane2DView *pv = activePane2DView();
            if (!pv)
                return;
            if (on) {
                const double m = std::max(std::fabs(pv->rangeMin()), std::fabs(pv->rangeMax()));
                // Also when the range was symmetric already (no rangeChanged then).
                if (visivo::momentrange::rangeActionApplied(m_paneRange, m_activePane,
                                                            linkedRangePeers(m_activePane), -m, m))
                    pv->setRange(-m, m);   // emits rangeChanged → Linked range propagate
            }
        });
    }

    // Range: CARTA percentile presets + manual clip min/max (§5.2, user-chosen).
    {
        // Bare numbers in a grid are a guess unless you already know CARTA, where
        // this control comes from. Name the row, and give each button the
        // percentiles it actually clips at — "99.5" meaning 0.25 to 99.75 is not
        // something to work out from the caption.
        auto *presetHdr = new QLabel(u"Percentile clip"_s);
        presetHdr->setStyleSheet(labelCss);
        presetHdr->setToolTip(
                u"Set the display range from the distribution of pixel values, keeping "
                u"the central N% and clipping the tails at each end.\n\n"
                u"Lower percentages bring out faint structure by saturating the "
                u"brightest pixels; 100 uses the full min–max of the data."_s);
        lay->addWidget(presetHdr);

        auto *presets = new QWidget();
        auto *pg = new QGridLayout(presets);
        pg->setContentsMargins(0, 0, 0, 0);
        pg->setHorizontalSpacing(4);
        pg->setVerticalSpacing(4);
        const struct {
            const char16_t *txt;
            double pct;
        } kPresets[] = { { u"90", 90. },      { u"95", 95. },       { u"99", 99. },
                         { u"99.5", 99.5 },   { u"99.9", 99.9 },    { u"99.95", 99.95 },
                         { u"99.99", 99.99 }, { u"100", 100. } };
        int col = 0, rowN = 0;
        for (const auto &pr : kPresets) {
            auto *b = new QToolButton(presets);
            b->setText(QString::fromUtf16(pr.txt));
            b->setCursor(Qt::PointingHandCursor);
            if (pr.pct >= 100.) {
                b->setToolTip(u"Full range: the minimum and maximum of the finite pixels, "
                              u"nothing clipped."_s);
            } else {
                const double tail = (100. - pr.pct) / 2.;
                b->setToolTip(u"Keep the central %1% of pixel values: clip below the "
                              u"%2 percentile and above the %3 percentile."_s
                                      .arg(QString::number(pr.pct))
                                      .arg(QString::number(tail, 'g', 4))
                                      .arg(QString::number(100. - tail, 'g', 6)));
            }
            b->setStyleSheet(QStringLiteral(
                    "QToolButton{background:%1;border:1px solid %2;border-radius:4px;"
                    "color:%3;font-size:10px;padding:3px 4px;}QToolButton:hover{border-color:%4;}")
                                     .arg(QLatin1StringView(VisivoTheme::kSurface()),
                                          QLatin1StringView(VisivoTheme::kOutline()),
                                          QLatin1StringView(VisivoTheme::kOnSurfaceVariant()), pri));
            // Four equal columns of the dock's width, whatever the label.
            b->setMinimumWidth(0);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            pg->addWidget(b, rowN, col);
            pg->setColumnStretch(col, 1);
            if (++col == 4) {
                col = 0;
                ++rowN;
            }
            const double pct = pr.pct;
            QObject::connect(b, &QToolButton::clicked, this, [this, pct]() {
                vtkImageData *img = activeDisplayImageData();
                if (!img)
                    return;
                double lo = 0., hi = 0.;
                if (!percentileClipRange(img, pct, lo, hi))
                    return;
                if (m_paneSymmetricRow && m_paneSymmetricRow->isVisible() && m_paneSymmetric
                    && m_paneSymmetric->isChecked()) {
                    const double m = std::max(std::fabs(lo), std::fabs(hi));
                    lo = -m;
                    hi = m;
                }
                setActiveDisplayRange(lo, hi);
            });
        }
        lay->addWidget(presets);
    }
    {
        const auto mkField = [&](const QString &key, const QString &which) {
            auto *field = new ValueLineEdit(page);
            field->setAlignment(Qt::AlignRight);
            field->setStyleSheet(u"QLineEdit{font-family:'JetBrains Mono','SF Mono',monospace;"
                                 u"font-size:11px;padding:2px 6px;}"_s);
            // One row each: the unit stays readable beside the number.
            auto *row = visivo::dock::makeKeyValueRow(
                    key,
                    visivo::dock::makeValueWithAction(field, field->unitLabel(page), page), page);
            const QString tip = u"The %1 of the display range, in data units: %2 "
                                u"The percentile buttons above fill it in; type to override."_s
                                        .arg(key.toLower(), which);
            row->setToolTip(tip);
            field->setToolTip(tip);
            lay->addWidget(row);
            return field;
        };
        m_paneRangeMin = mkField(u"Clip min"_s,
                                 u"pixels at or below it take the bottom colour."_s);
        m_paneRangeMax = mkField(u"Clip max"_s,
                                 u"pixels at or above it take the top colour."_s);
        QObject::connect(m_paneRangeMin, &QLineEdit::editingFinished, this,
                         [this]() { applyPaneDisplayRange(true); });
        QObject::connect(m_paneRangeMax, &QLineEdit::editingFinished, this,
                         [this]() { applyPaneDisplayRange(false); });
    }
    lay->addStretch(1);   // same reason as the 3-D page: slack at the bottom
    return page;
}

void vtkWindowCube::applyPaneDisplayRange(bool /*fromMin*/)
{
    if (m_applyingPaneDisplay)
        return;
    if (!m_paneRangeMin || !m_paneRangeMax)
        return;
    // editingFinished also fires on Enter without an edit: only a typed value is a choice
    // (and on the slice, a choice locks the range). An end not typed is the one in force.
    if (!m_paneRangeMin->edited() && !m_paneRangeMax->edited())
        return;
    bool loOk = true, hiOk = true;
    double lo = m_paneRangeMin->edited() ? m_paneRangeMin->value(&loOk) : activeDisplayRangeLo();
    double hi = m_paneRangeMax->edited() ? m_paneRangeMax->value(&hiOk) : activeDisplayRangeHi();
    if (!loOk || !hiOk)
        return;
    // A typed 0 or negative on the Log scale is raised to the data's positive
    // floor, as the colour map editor does (#1050), and the field says so.
    bool raised = false;
    if (activeDisplayScale() == LutScale::Mode::Log) {
        const double floor = LutScale::sampledPositiveFloor(activeDisplayImageData());
        const double typedLo = lo, typedHi = hi;
        if (m_paneRangeMin->edited())
            lo = visivo::raisedToLogFloor(lo, floor);
        if (m_paneRangeMax->edited())
            hi = visivo::raisedToLogFloor(hi, floor);
        raised = lo != typedLo || hi != typedHi;
    }
    if ((lo == activeDisplayRangeLo() && hi == activeDisplayRangeHi()) || (raised && !(hi > lo))) {
        // Nothing to apply: the fields go back to the range in force.
        if (raised)
            visivo::valuetext::setRange(m_paneRangeMin, m_paneRangeMax, activeDisplayRangeLo(),
                                        activeDisplayRangeHi());
        return;
    }
    if (m_paneSymmetricRow && m_paneSymmetricRow->isVisible() && m_paneSymmetric
        && m_paneSymmetric->isChecked()) {
        const double m = std::max(std::fabs(lo), std::fabs(hi));
        lo = -m;
        hi = m;
    }
    setActiveDisplayRange(lo, hi);
}

void vtkWindowCube::showPaneLUTCustomizer()
{
    Pane2DView *pv = activePane2DView();
    if (!pv)
        return;
    if (this->openLutPanelFor(LutPanelTarget::Pane))
        return;
    // Dedicated dialog instance (NOT the shared 3D/slice one) with a single lutUpdated
    // slot; the target pane is captured so Apply edits the pane that OPENED the dialog,
    // not whatever is active later (§5.2).
    if (!m_paneLutCustomizer) {
        m_paneLutCustomizer = new LUTCustomizerDialog(this);
        QObject::connect(m_paneLutCustomizer, &LUTCustomizerDialog::lutUpdated, this, [this]() {
            if (!m_paneLutCustomizer)
                return;
            // The window holds what it applies: no rebinding under it.
            const QScopedValueRollback<bool> editing(m_paneLutDialogEditing, true);
            this->onPaneLutEdited(m_paneLutCustomizer->editor(), m_paneLutTarget);
        });
    }
    m_paneLutTarget = pv;
    m_paneLutCustomizer->init(pv->imageData(), pv->lookupTable(), pv->scale(), pv->gamma());
    this->refreshValueUnits();
    m_paneLutCustomizer->show();
    m_paneLutCustomizer->raise();
    m_paneLutCustomizer->activateWindow();
}

void vtkWindowCube::rebindPaneLutEditors(Pane2DView *pane)
{
    // As rebindSliceLutEditors for the slice: an open editor on this pane shows its new map,
    // scale and range, or its Apply would put the old ones back (#1130). A pane emptied with
    // its product lets the editors release the pixels they hold.
    vtkImageData *image = pane->imageData();
    const bool emptied = !image || image->GetNumberOfPoints() <= 1;   // the placeholder
    if (this->m_lutPanel && this->m_lutPanelBound == LutPanelTarget::Pane
        && this->m_lutPanelPane == pane) {
        if (emptied) {
            this->m_lutPanel->editor()->unbind();
            this->m_lutPanelBound = LutPanelTarget::None;
            this->m_lutPanelImage = nullptr;
            this->m_lutPanelLut = nullptr;
        } else {
            // It holds off during its own edit.
            this->bindLutPanel(/*force=*/true, LutPanelTarget::Pane);
        }
    }
    if (this->m_paneLutDialogEditing || !this->m_paneLutCustomizer
        || this->m_paneLutTarget != pane)
        return;
    if (emptied || !this->m_paneLutCustomizer->isVisible()) {
        if (emptied)
            this->m_paneLutCustomizer->close();
        this->m_paneLutCustomizer->editor()->unbind();   // opening it binds it again
        return;
    }
    this->m_paneLutCustomizer->init(pane->imageData(), pane->lookupTable(), pane->scale(),
                                    pane->gamma());
    this->refreshValueUnits();
}

void vtkWindowCube::updateDisplaySectionForActivePane()
{
    // The active pane may have changed: the colour map panel follows it, and so does the list
    // of fields in the left dock (Add Field goes to the active pane, #825).
    this->bindLutPanel(/*force=*/false);
    this->followFieldsContext();
    // And the pixel histogram: the 2-D pane in front, or the one worked in last (#1105).
    if (visivo::panes::showsImage(this->mapPaneKind(m_activePane)))
        m_lastImagePane = m_activePane;
    this->syncSliceHistogram(/*resample=*/false);
    if (!m_displayStack || !m_displaySection)
        return;
    const ViewId kind =
            (m_activePane >= 0 && m_activePane < 4) ? m_slots[m_activePane].view.kind : ViewId::None;
    const bool is3d = (kind == ViewId::View3D);
    // Page 1 (the per-pane controls) drives EITHER an IMAGE Product pane (its own Pane2DView)
    // or the 2D Slice (shared lutSlice) via the activeDisplay* dispatch. A spectrum Product
    // (#5) has no colormap/range/scale → the page stays disabled for it.
    const bool activeIsImageProduct =
            (kind == ViewId::Product && m_activePane >= 0 && m_activePane < 4
             && m_products2d.contains(m_slots[m_activePane].view.productId));
    const bool isPane = (activeIsImageProduct || kind == ViewId::Slice2D);

    m_displayStack->setCurrentIndex(is3d ? 0 : (isPane ? 1 : 2));
    if (auto *p1 = m_displayStack->widget(1))
        p1->setEnabled(isPane);
    PvDiagramWidget *activePv = kind == ViewId::Product && m_activePane >= 0 && m_activePane < 4
            ? this->pvWidgetFor(m_slots[m_activePane].view.productId) : nullptr;
    const bool activeIsPv = activePv != nullptr;
    if (m_pvScaleRow) {
        m_pvScaleRow->setVisible(activeIsPv);
        if (activeIsPv && m_pvScaleSeg) {
            const QSignalBlocker block(m_pvScaleSeg);
            m_pvScaleSeg->setCurrentIndex(visivo::scaleSegment(activePv->scale()));
        }
    }
    syncPvDisplayControls();
    if (m_displayNoControls && !is3d && !isPane) {
        m_displayNoControls->setText(
                activeIsPv
                ? u"The PV diagram's width, curve and exports are in the diagram itself; "
                  u"its colour bar follows the scale and colour map above."_s
                : kind == ViewId::Product
                        ? u"A spectrum has no colour map: its tools (compare, fit, line list, "
                          u"export) are in Inspector › Analysis."_s
                        : u"Pick a view for this pane from its ▾ menu."_s);
    }

    // Header text `DISPLAY — <active pane title>` (pane name in primary is handled by the
    // section style; keep it simple text here). The built-in setTxt would revert this on
    // toggle, so this runs on toggle too.
    const bool hasActive = (m_activePane >= 0 && m_activePane < 4);
    const bool wearingMap = (kind == ViewId::Slice2D) && !m_sliceBackdropProductId.isEmpty();
    QString title = is3d ? u"3D VIEW"_s
                  : wearingMap ? viewTitle(PaneView{ ViewId::Product, m_sliceBackdropProductId }).toUpper()
                  : (kind == ViewId::Slice2D)  ? u"2D SLICE"_s
                  : (kind == ViewId::Product)  ? viewTitle(m_slots[m_activePane].view).toUpper()
                  : (kind == ViewId::Spectrum) ? u"SPECTRUM"_s
                  : hasActive                  ? u"NO PRODUCT"_s   // a None "empty" pane is active
                                               : u"NO PANE SELECTED"_s;
    m_displaySection->setTitle(u"DISPLAY - "_s + title);

    // LAYERS follows the active pane. Volume, the cutting plane and the WCS axes
    // are 3-D actors; contours are drawn into the slice renderer. Showing all of
    // them at once meant half the section was inert whichever pane you were on,
    // and a checkbox you cannot press because you are looking elsewhere is noise
    // rather than information. Catalogue sources stays: it applies to both, and
    // its own tooltip explains the one reason it greys out.
    //
    // ABOVE the isPane guard, deliberately. isPane means "has the DISPLAY page's
    // colormap/range controls", which is true for the slice and image products
    // and false for the 3-D view — the very pane three of these four rows exist
    // for. Below the return, opening in 3-D left every row showing and switching
    // slice → 3-D left the 3-D rows hidden.
    const bool isSlice = (kind == ViewId::Slice2D);
    // The ray-traced light draws none of the 3-D layers.
    const bool layers3d = is3d && !raytracedShown();
    if (m_layerRowVolume)        m_layerRowVolume->setVisible(layers3d);
    if (m_layerRowCuttingPlane)  m_layerRowCuttingPlane->setVisible(layers3d);
    updateCuttingPlaneOpacityRowVisibility();
    if (m_layerRow3dWcsAxes)     m_layerRow3dWcsAxes->setVisible(layers3d);

    if (!isPane)
        return;

    // Repopulate the pane page from the active display target (Product pane or 2D Slice)
    // via the activeDisplay* dispatch; guard the two-way binding.
    QSignalBlocker bMin(m_paneRangeMin), bMax(m_paneRangeMax), bSym(m_paneSymmetric),
            bScale(m_paneScaleSeg), bLut(m_paneLutCombo);
    // E-07/M7: RAII guard — a throw mid-repopulate must not leave the flag stuck
    // true, which would permanently disable propagatePaneLut/RangeWithinWindow.
    QScopedValueRollback<bool> paneDisplayGuard(m_applyingPaneDisplay, true);
    if (m_paneScaleRow)
        m_paneScaleRow->setVisible(true);   // the slice and every image product
    // "Same range, all channels" means nothing while the slice shows a map.
    if (m_sliceRangeLockRow)
        m_sliceRangeLockRow->setVisible(kind == ViewId::Slice2D
                                        && m_sliceBackdropProductId.isEmpty());
    if (kind == ViewId::Slice2D)
        refreshSliceBackdropCombo();
    if (m_sliceRangeLock)
        m_sliceRangeLock->setChecked(this->m_sliceRangeLocked);

    // Symmetric-about-0 only makes sense for a SIGNED velocity field (Moment 1). Intensity
    // (Moment 0) and width (Moment 2) are ≥ 0, so hide it there — showing it on Moment 0
    // reads as a no-op control.
    bool velocityMoment = false;
    if (kind == ViewId::Product) {
        const QString pid = m_slots[m_activePane].view.productId;
        auto it = m_products2d.constFind(pid);
        velocityMoment = (it != m_products2d.constEnd() && it->order == 1);
    }
    if (m_paneSymmetricRow)
        m_paneSymmetricRow->setVisible(velocityMoment);   // Symmetric: velocity Moment only
    const QString cmap = activeDisplayColorMapName();
    // Keep the pane's persistent custom entry in sync with ANY non-curated current — whether
    // it arrived via More maps…, Edit LUT…, or a legacy combo — so the popover marks it and
    // the dock combo can show it. Never MinMax (a range mode, not a colormap) (§5.4b).
    if (!cmap.isEmpty() && cmap != u"MinMax"_s && !visivo::colourmap::curated().contains(cmap)
        && m_activePane >= 0 && m_activePane < 4)
        m_paneCustomColorMap[m_activePane] = cmap;
    if (m_paneLutCombo && !cmap.isEmpty()) {
        // The combo lists the six curated maps + "More maps…". The active pane's persistent
        // non-standard pick (m_paneCustomColorMap) shows as a REAL top entry that stays put
        // for re-selection — not a transient label; a newer non-standard replaces it (§5.4b).
        const QString custom =
                (m_activePane >= 0 && m_activePane < 4) ? m_paneCustomColorMap[m_activePane]
                                                        : QString();
        visivo::colourmap::show(m_paneLutCombo, cmap, custom);
    }
    if (m_paneRangeMin && m_paneRangeMax)
        visivo::valuetext::setRange(m_paneRangeMin, m_paneRangeMax, activeDisplayRangeLo(),
                                    activeDisplayRangeHi());
    this->refreshValueUnits();
    if (m_paneScaleSeg) {
        m_paneScaleSeg->setCurrentIndex(visivo::scaleSegment(activeDisplayScale()));
    }
    // paneDisplayGuard restores m_applyingPaneDisplay on scope exit (RAII).
}

void vtkWindowCube::syncSliceClipFields()
{
    // The Clip fields read the range in force. A plane that arrives sets it (the first one after
    // a restored layout replaces the placeholder range; a log stretch samples its floor from the
    // pixels; a channel changes it), and the fields must show it, not what they were filled with.
    this->syncSliceHistogram(/*resample=*/false);   // an open histogram's markers follow too
    if (this->activePaneIsSlice() && this->lutSlice)
        this->showClipFields(/*leaveFocused=*/true);
}

void vtkWindowCube::showClipFields(bool leaveFocused)
{
    if (!m_paneRangeMin || !m_paneRangeMax || !(this->activePane2DView() || this->activePaneIsSlice()))
        return;
    // A field the user is typing in is left alone: a plane arriving (a Play frame) would replace
    // the text, or the selection about to be typed over, before it is committed. A stretch chosen
    // by the user moves the range even under a cursor left in a field.
    const QWidget *focus = QApplication::focusWidget();
    const auto typing = [focus, leaveFocused](const ValueLineEdit *w) {
        return focus == w && (leaveFocused || w->edited());
    };
    const QSignalBlocker a(m_paneRangeMin), b(m_paneRangeMax);
    const double low = this->activeDisplayRangeLo(), high = this->activeDisplayRangeHi();
    const int digits = visivo::valuetext::rangeDigits(low, high);
    if (!typing(m_paneRangeMin))
        m_paneRangeMin->setValue(low, digits);
    if (!typing(m_paneRangeMax))
        m_paneRangeMax->setValue(high, digits);
    this->refreshValueUnits();
}

void vtkWindowCube::propagatePaneLutWithinWindow(int srcSlot)
{
    // §5.5: with Linked on, a pane's LUT change follows only panes showing the SAME
    // product (same kind AND productId) — never across kinds, never moment→slice. This
    // is within-window and separate from the cross-window broadcastLinkedColour path.
    if (!m_linkViews || !m_linkLut || m_applyingPaneDisplay || srcSlot < 0 || srcSlot > 3)
        return;
    Pane2DView *src = m_paneViews[srcSlot];
    if (!src || m_slots[srcSlot].view.kind != ViewId::Product)
        return;
    const QString pid = m_slots[srcSlot].view.productId;
    int receivers = 0;
    {
        QScopedValueRollback<bool> guard(m_applyingPaneDisplay, true);
        for (int j = 0; j < 4; ++j) {
            if (j == srcSlot || !m_paneViews[j])
                continue;
            if (m_slots[j].view.kind != ViewId::Product || m_slots[j].view.productId != pid)
                continue;
            m_paneViews[j]->applyLut(src->colorMapName(), src->scale(), src->gamma(),
                                     src->invert());
            m_paneViews[j]->setRange(src->rangeMin(), src->rangeMax());
            // The range copied is the source's: the user's when theirs, else a default.
            // A default copied over a peer's own clip (Reset, a stretch) is that peer's default now.
            if (m_paneRange[srcSlot].userSet)
                m_paneRange[j].chosen();
            else
                m_paneRange[j].seeded();
            refreshPaneLutStrip(j);
            flashPaneLutStrip(j);   // §5.5: the receiver flashes so propagation is VISIBLE
            ++receivers;
        }
    }
    // §5.5: with Linked·LUT on but nothing showing the same product, say so once — otherwise
    // "correct = no effect" reads as broken. (A cross-window peer may still receive it below.)
    if (receivers == 0)
        showLinkNoReceiverHint(srcSlot);
    // STEP6-P4: also push to linked peer WINDOWS — moment / image products matched by the
    // window-independent stem (m_products2d stems are deterministic: moment<order>, linewidth_*).
    this->broadcastLinked2DImageLut(productStem(pid), src->colorMapName(),
                                    static_cast<int>(src->scale()), src->gamma(), src->invert());
}

void vtkWindowCube::propagatePaneRangeWithinWindow(int srcSlot)
{
    // §5.5: cheap path used on a LIVE window/level drag — only the RANGE follows the
    // same-product peers (no colormap rebuild), so a linked drag doesn't re-Build LUTs
    // on every mouse move. Colormap/scale/invert use the full path (lutChanged). Range is
    // part of the "LUT" facet (colour map / range), so it obeys m_linkLut too.
    if (m_applyingPaneDisplay)
        return;
    const std::vector<int> peers = linkedRangePeers(srcSlot);
    if (peers.empty())
        return;
    QScopedValueRollback<bool> guard(m_applyingPaneDisplay, true);
    for (int j : peers) {
        m_paneViews[j]->setRange(m_paneViews[srcSlot]->rangeMin(),
                                 m_paneViews[srcSlot]->rangeMax());
        m_paneRange[j].chosen();   // the user's range, followed here (#752)
    }
}

std::vector<int> vtkWindowCube::linkedRangePeers(int srcSlot) const
{
    // The other panes showing the same product, when Linked·LUT is on: the ones a range
    // chosen on srcSlot reaches.
    std::vector<int> peers;
    if (!m_linkViews || !m_linkLut || srcSlot < 0 || srcSlot > 3 || !m_paneViews[srcSlot]
        || m_slots[srcSlot].view.kind != ViewId::Product)
        return peers;
    const QString pid = m_slots[srcSlot].view.productId;
    for (int j = 0; j < 4; ++j)
        if (j != srcSlot && m_paneViews[j] && m_slots[j].view.kind == ViewId::Product
            && m_slots[j].view.productId == pid)
            peers.push_back(j);
    return peers;
}

void vtkWindowCube::propagate2DCamera(int srcSlot)
{
    // Linked 2D: a pan/zoom on one 2-D view follows every other visible 2-D view — image-product
    // panes (Pane2DView) AND the 2-D slice (STEP6-P1). They share the same cube spatial grid, and
    // the view is copied GUTTER-INDEPENDENTLY (data-area centre + world height, STEP6-P3), so panes
    // with different colorbar gutters frame the same feature at the same zoom. Gated on the Linked
    // master + camera facet. Receivers adopt the camera they are given before drawing it
    // (LinkedCameraSync), so they never send it back.
    if (!m_linkViews || !m_linkCamera || srcSlot < 0 || srcSlot > 3)
        return;
    double center[2] = { 0., 0. };
    double worldHeight = 0.;
    bool ok = false;
    const ViewId sk = m_slots[srcSlot].view.kind;
    if (sk == ViewId::Slice2D)
        ok = this->sliceCameraNormalized(center, worldHeight);
    else if (sk == ViewId::Product && m_paneViews[srcSlot]
             && m_products2d.contains(m_slots[srcSlot].view.productId))
        ok = m_paneViews[srcSlot]->cameraStateNormalized(center, worldHeight);
    if (!ok || !(worldHeight > 0.))
        return;   // spectra / PV / no geometry → nothing to sync
    // STEP6-P2: remember the shared view so a later fit() on any linked pane re-adopts it.
    m_linked2DCenter[0] = center[0];
    m_linked2DCenter[1] = center[1];
    m_linked2DWorldHeight = worldHeight;
    m_linked2DValid = true;
    this->applyNormalizedTo2DPanes(center, worldHeight, srcSlot);
    // STEP6-P4: also push to linked peer WINDOWS on the same spatial grid.
    this->broadcastLinked2DCamera(center, worldHeight, srcSlot);
}

void vtkWindowCube::applyNormalizedTo2DPanes(const double dataCenterXY[2], double worldHeight,
                                             int skipSlot)
{
    for (int j = 0; j < 4; ++j) {
        if (j == skipSlot)
            continue;
        if (!m_slots[j].frame || !m_slots[j].frame->isVisible())
            continue;   // don't render parked/hidden panes (they re-sync when shown)
        const ViewId jk = m_slots[j].view.kind;
        if (jk == ViewId::Slice2D)
            this->applySliceCameraNormalized(dataCenterXY, worldHeight);
        else if (jk == ViewId::Product && m_paneViews[j]
                 && m_products2d.contains(m_slots[j].view.productId))
            m_paneViews[j]->setCameraStateNormalized(dataCenterXY, worldHeight);
    }
}

void vtkWindowCube::reassertLinked2DCamera(int slot)
{
    // STEP6-P2: a pane just re-fitted (range/LUT/resize letterbox), discarding the shared zoom.
    // If Linked·camera is on and we HAVE a shared 2D camera, re-apply it so the pane rejoins the
    // group's view instead of snapping back to full-frame. Applies echo-guarded and does not call
    // fit(), so this can't recurse. First user pan/zoom seeds m_linked2DValid.
    if (!m_linkViews || !m_linkCamera || !m_linked2DValid || slot < 0 || slot > 3)
        return;
    if (!m_slots[slot].frame || !m_slots[slot].frame->isVisible())
        return;
    const ViewId k = m_slots[slot].view.kind;
    if (k == ViewId::Slice2D)
        this->applySliceCameraNormalized(m_linked2DCenter, m_linked2DWorldHeight,
                                         /*render=*/true, /*refit=*/true);
    else if (k == ViewId::Product && m_paneViews[slot]
             && m_products2d.contains(m_slots[slot].view.productId))
        m_paneViews[slot]->setCameraStateNormalized(m_linked2DCenter, m_linked2DWorldHeight);
}

int vtkWindowCube::sliceSlot() const
{
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Slice2D && m_slots[i].frame
            && m_slots[i].frame->isVisible())
            return i;
    return -1;
}

bool vtkWindowCube::sliceCameraNormalized(double dataCenterXY[2], double &worldHeight) const
{
    // STEP6-P1: the slice viewport's gutter-independent camera — same math as Pane2DView, on the
    // singular slice renderer + its own gutter (gutter2dFor(slice)).
    if (!this->sliceWin)
        return false;
    auto *rc = this->sliceWin->GetRenderers();
    auto *renderer = rc ? rc->GetFirstRenderer() : nullptr;
    if (!renderer)
        return false;
    const int *size = renderer->GetSize();
    if (!size)
        return false;
    auto *image = vtkImageData::SafeDownCast(
            this->remoteSliceDisplaySource->GetOutputDataObject(0));
    const auto data = CubeGeom::dataAreaFor(size, image, this->gutter2dFor(/*slice=*/true));
    return CubeGeom::readNormalizedCamera(renderer, data, dataCenterXY, worldHeight);
}

bool vtkWindowCube::linkFrame(int slot, visivo::linkview::Frame &frame) const
{
    int size[2] = { 0, 0 };
    CubeGeom::ImageRect area;
    const auto fromSlice = [&]() {
        if (!this->sliceWin || !this->remoteSliceDisplaySource)
            return false;
        auto *rc = this->sliceWin->GetRenderers();
        auto *renderer = rc ? rc->GetFirstRenderer() : nullptr;
        const int *rs = renderer ? renderer->GetSize() : nullptr;
        if (!rs || rs[0] <= 0 || rs[1] <= 0)
            return false;
        size[0] = rs[0];
        size[1] = rs[1];
        area = CubeGeom::dataAreaFor(
                size, vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0)),
                this->gutter2dFor(/*slice=*/true));
        return area.valid;
    };
    const auto fromPane = [&](int j) {
        return j >= 0 && j < 4 && m_slots[j].view.kind == ViewId::Product && m_paneViews[j]
                && m_slots[j].frame && m_slots[j].frame->isVisible()
                && m_paneViews[j]->viewFrame(size, area);
    };
    bool ok = false;
    if (slot >= 0 && slot < 4)
        ok = m_slots[slot].view.kind == ViewId::Slice2D ? fromSlice() : fromPane(slot);
    else {
        ok = this->sliceSlot() >= 0 && fromSlice();
        for (int j = 0; !ok && j < 4; ++j)
            ok = fromPane(j);
    }
    if (!ok)
        return false;
    frame = { double(size[0]), double(size[1]), area.x, area.y, area.width, area.height };
    return true;
}

void vtkWindowCube::applySliceCameraNormalized(const double dataCenterXY[2], double worldHeight,
                                               bool render, bool refit)
{
    if (!this->sliceWin)
        return;
    auto *rc = this->sliceWin->GetRenderers();
    auto *renderer = rc ? rc->GetFirstRenderer() : nullptr;
    if (!renderer)
        return;
    const int *size = renderer->GetSize();
    if (!size)
        return;
    auto *image = vtkImageData::SafeDownCast(
            this->remoteSliceDisplaySource->GetOutputDataObject(0));
    const auto data = CubeGeom::dataAreaFor(size, image, this->gutter2dFor(/*slice=*/true));
    double focalXY[2] = { 0., 0. }, parScale = 0.;
    if (!CubeGeom::normalizedToFocalScale(size, data, dataCenterXY, worldHeight, focalXY, parScale))
        return;
    auto *cam = renderer->GetActiveCamera();
    double f[3] = { 0., 0., 0. }, p[3] = { 0., 0., 0. };
    cam->GetFocalPoint(f);
    cam->GetPosition(p);
    f[0] = focalXY[0]; f[1] = focalXY[1];
    p[0] = focalXY[0]; p[1] = focalXY[1];   // parallel down-Z: keep the z components
    cam->SetFocalPoint(f);
    cam->SetPosition(p);
    cam->SetParallelScale(parScale);
    // The shared view is not this slice's move: recorded before any frame shows it, so it is
    // never sent back. Remember it as the slice's fit baseline too, so layout2dPaneFor's guard
    // treats the shared zoom as already fitted and doesn't snap it back.
    if (refit)
        this->refitSliceCamera();
    else
        this->adoptSliceCamera();
    this->m_slice2dFitSize = { size[0], size[1] };
    const auto fitGutter = this->gutter2dFor(/*slice=*/true);
    this->m_slice2dFitRight = fitGutter.right;
    this->m_slice2dFitBottom = fitGutter.bottom;
    this->m_slice2dFitLeft = fitGutter.left;
    this->m_slice2dFitTop = fitGutter.top;
    if (render)
        this->sliceWin->Render();
}

namespace {
// The camera of a 2-D window's first renderer (no camera: a default pose).
LinkedCameraSync::Pose firstRendererPose(vtkRenderWindow *win)
{
    LinkedCameraSync::Pose pose;
    auto *rc = win ? win->GetRenderers() : nullptr;
    auto *renderer = rc ? rc->GetFirstRenderer() : nullptr;
    auto *cam = renderer ? renderer->GetActiveCamera() : nullptr;
    if (!cam)
        return pose;
    cam->GetPosition(pose.position.data());
    cam->GetFocalPoint(pose.focalPoint.data());
    cam->GetViewUp(pose.viewUp.data());
    pose.viewAngle = cam->GetViewAngle();
    pose.parallelScale = cam->GetParallelScale();
    return pose;
}
}  // namespace

LinkedCameraSync::Pose vtkWindowCube::sliceCameraPose() const
{
    return firstRendererPose(this->sliceWin);
}

void vtkWindowCube::refitIfViewportChanged(bool slice)
{
    if (this->m_movieFrameActive)
        return;   // a movie frame is drawn at the movie's shape, not the pane's
    auto *win = slice ? this->sliceWin.GetPointer() : this->momentWin.GetPointer();
    auto *renderers = win ? win->GetRenderers() : nullptr;
    auto *renderer = renderers ? renderers->GetFirstRenderer() : nullptr;
    const int *size = renderer ? renderer->GetSize() : nullptr;
    if (!size)
        return;
    auto &gate = slice ? this->m_sliceRefitGate : this->m_momentRefitGate;
    const auto &fitted = slice ? this->m_slice2dFitSize : this->m_moment2dFitSize;
    if (!gate.shouldRefit({ size[0], size[1] }, fitted))
        return;
    // Out of the frame: the fit renders, and a render inside the observer of a render
    // would draw the pane twice over. Not forced: if the pane is back at the fitted size by
    // then, the user's zoom stays.
    QTimer::singleShot(0, this, [this, slice]() { this->layout2dPaneFor(slice, /*force=*/false); });
}

void vtkWindowCube::onMomentCameraFrame()
{
    if (this->m_momentOverlayFollow.frame(firstRendererPose(this->momentWin)))
        this->m_momentOverlayRedraw.start();
}

void vtkWindowCube::adoptSliceCamera()
{
    // A camera taken from a linked view: the frames that show it are not the user's move, and a
    // send still waiting is dropped, since the linked view's camera is the newer shared one.
    this->m_sliceCameraTracker.adopt(this->sliceCameraPose());
}

void vtkWindowCube::refitSliceCamera()
{
    // A refit made in code (initial fit, new channel, resize, the shared view put back): not the
    // user's move either, but a send the user's zoom left waiting still goes out.
    this->m_sliceCameraTracker.refit(this->sliceCameraPose());
}

void vtkWindowCube::onSliceCameraFrame()
{
    if (this->m_movieFrameActive)
        return;   // a movie frame draws the slice at the movie's shape: not the user's move
    // Issue #358: the slice used to send its camera from the interactor's InteractionEvent /
    // EndInteractionEvent, which only mouse gestures raise; Shift+R reset the slice and left the
    // linked views behind. The pose is tracked even while unlinked, so it is never stale when
    // linking is switched on.
    const LinkedCameraSync::Pose pose = this->sliceCameraPose();
    // Issue #362: this frame went out with the labels of the camera before it. Draw it again once
    // the camera settles, whatever moved it (a camera taken from a linked view included).
    if (this->m_sliceOverlayFollow.frame(pose))
        this->m_sliceOverlayRedraw.start();
    const bool schedule = this->m_sliceCameraTracker.frame(pose, this->m_applyingLinkedUpdate);
    if (!this->m_sliceCameraTracker.lastFrameMoved())
        return;
    this->scheduleSliceDetail();
    // Record the new view as the shared one on every frame of the move, not when the send goes
    // out: a slice that arrives in between (a channel scrub) refits the slice and puts the shared
    // view back, and that must be this view, not the one before the zoom.
    if (this->m_linkViews && this->m_linkCamera && this->sliceSlot() >= 0) {
        double center[2] = { 0., 0. };
        double worldHeight = 0.;
        if (this->sliceCameraNormalized(center, worldHeight) && std::isfinite(center[0])
            && std::isfinite(center[1]) && std::isfinite(worldHeight) && worldHeight > 0.) {
            this->m_linked2DCenter[0] = center[0];
            this->m_linked2DCenter[1] = center[1];
            this->m_linked2DWorldHeight = worldHeight;
            this->m_linked2DValid = true;
        }
    }
    if (!schedule)
        return;   // the send already waiting will carry this frame's camera
    // Sent on the next turn of the event loop: a drag's burst of frames joins one send, and the
    // other views do not draw while this one is still finishing its frame.
    QTimer::singleShot(0, this, [this]() {
        if (!this->m_sliceCameraTracker.takePending() || !this->m_linkViews || !this->m_linkCamera)
            return;
        const int s = this->sliceSlot();
        if (s >= 0)
            this->propagate2DCamera(s);
    });
}

void vtkWindowCube::setActivePane(int pane)
{
    if (pane < 0 || pane > 3)
        return;
    const bool changed = (m_activePane != pane);
    // Moving the focus does NOT disarm the 3-D picker any more. It listens to the
    // 3-D view and that view keeps its input while armed (paneIsArmedTarget), so
    // selecting another pane — the picker's own live spectrum, typically, to reach
    // its controls — used to stop the tool and delete the preview the user had
    // just made. The amber border says where it is listening; Esc ends it.
    m_activePane = pane;
    // A pane takes the focus back from the spectrum row. Two selections, on purpose: the DISPLAY
    // dock follows the PANE (m_activePane), while the Inspector's spectrum controls follow the
    // ROW while it is selected (m_rowSelected). Every direct write to m_activePane clears the
    // latter too.
    const bool rowWasSelected = m_rowSelected;
    m_rowSelected = false;
    refreshPaneActiveStyles();   // also re-gates interactors (§5.1)
    if (changed)
        emit activePaneChanged(pane);   // §5.2: DISPLAY dock follows the active pane
    else if (rowWasSelected) {
        // The same pane, taken back from the row: the tree leaves the row's spectrum too.
        this->syncSessionTreeToActivePane();
        this->updateSpectrumTarget();
    }
}

void vtkWindowCube::focusSessionViewIfVisible(const QString &viewTag, const QString &productId)
{
    using namespace Qt::StringLiterals;
    // The gentle half of activateSessionView: selecting a row says "this is what I
    // am looking at", so the pane showing it becomes the active one — and the left
    // dock's DISPLAY section, which follows the ACTIVE PANE, is then about that row.
    // Without this, highlighting "2D Slice" while the 3-D pane stayed active left
    // the dock headed "DISPLAY - 3D VIEW", and the colour map changed there went to
    // the volume (user report).
    //
    // What it deliberately does NOT do is mount anything or move panes around: a
    // row that is not on screen is left alone, and double-click still mounts it.
    // The row of an added field: its settings come up in the left dock's FIELDS
    // section (#684). Not a pane to focus, so nothing else to do.
    if (const QString field = this->addedFieldOfRow(productId); !field.isEmpty()) {
        if (m_detailField != field) {
            m_wantedField = field;
            this->rebuildFieldsPanel();
            this->followFieldInLutPanel(field);
        }
        return;
    }
    // The row of a field added to the active pane (#825): its card, not the pane that may show
    // that variable of its own.
    if (const QString variable = this->variableOfRow(productId);
        !variable.isEmpty() && m_activePane >= 0 && m_activePane < 4
        && m_paneFields[std::size_t(m_activePane)].extraNamed(variable)) {
        if (m_fieldsSlot != m_activePane || m_paneFields[std::size_t(m_activePane)].detail != variable) {
            m_wantedField = variable;
            this->rebuildFieldsPanel();
            this->followFieldInLutPanel(variable);
        }
        return;
    }

    PaneView target;
    if (viewTag == u"view3d"_s)
        target = { ViewId::View3D, {} };
    else if (viewTag == u"slice2d"_s) {
        // While the slice wears a map, the channels beside it are the 2D Slice (#1001).
        const int mirror = this->channelMirrorSlot();
        if (mirror >= 0 && m_slots[mirror].frame && m_slots[mirror].frame->isVisible())
            target = m_slots[mirror].view;
        else if (m_sliceBackdropProductId.isEmpty())
            target = { ViewId::Slice2D, {} };
        else
            return;   // the slice pane shows the map: the click decides (showSliceFromRowClick)
    } else if (!productId.isEmpty())
        target = { ViewId::Product, productId };
    else
        return;

    // A product duplicated into two panes matches both. If one of them is already
    // active, stay there: switching to the lowest-numbered match would move the
    // focus off the pane the user is working in, for a row that describes it too.
    if (m_activePane >= 0 && m_activePane < 4 && m_slots[m_activePane].frame
        && m_slots[m_activePane].frame->isVisible() && m_slots[m_activePane].view == target) {
        return;
    }
    for (int i = 0; i < 4; ++i) {
        if (m_slots[i].frame && m_slots[i].frame->isVisible() && m_slots[i].view == target) {
            setActivePane(i);
            return;
        }
    }
    // A spectrum in the row (#843): the row is the pane that shows it.
    if (target.kind == ViewId::Product)
        this->selectSpectrumInRow(target.productId);
}

void vtkWindowCube::activateSessionView(const QString &viewTag, const QString &productId)
{
    // Resolve the Session-tree row to a pane view. A dataset root (both empty) has no
    // pane — leave the selection alone.
    using namespace Qt::StringLiterals;
    // Whatever the row turns out to be, show WHERE it came from. The numbers or
    // the curve say what was measured; the overlay says on which pixels, which
    // is the half a product could not answer before (user report). Harmless for
    // rows with no geometry: restoreProductOrigin returns false and draws
    // nothing.
    if (!productId.isEmpty()) {
        const AnalysisProduct product = ProductRegistry::instance().product(productId);
        if (this->pvWidgetFor(productId)) {
            // A PV with a diagram of its own: it becomes the current one, and its path (kept
            // with it, exactly as cut) comes to the map it was drawn on (#1028).
            this->selectPvRow(productId);
        } else if (this->restoreProductOrigin(product.origin)) {
            const QString where = visivo::describeOrigin(product.origin);
            if (!where.isEmpty())
                this->statusBar()->showMessage(
                        u"Showing %1%2"_s.arg(where, this->m_originRestoreNote), 6000);
        }
        // Reopening a product must put back everything producing it put up, not
        // just the pane. A region analysis shows a spectrum AND its statistics —
        // the statistics live in Provenance here rather than in a floating
        // window, and registration reveals that tab (§4.1.4), so reopening has
        // to as well or the numbers are simply missing the second time (user
        // report). Only on explicit activation: passive selection must not yank
        // the Inspector off the Analysis list.
        if (this->m_workspaceChrome && !product.params.isEmpty())
            this->m_workspaceChrome->revealParametersTab();
    }

    PaneView target;
    if (viewTag == u"view3d"_s)
        target = { ViewId::View3D, {} };
    else if (viewTag == u"slice2d"_s)
        target = { ViewId::Slice2D, {} };
    else if (!productId.isEmpty() && isPaneRenderableProduct(productId))
        // Only a pane-RENDERABLE product — an image in m_products2d (moment/…), a spectrum in
        // m_products1d (#5), or the PV diagram — can be mounted. Baseline / noise rows open
        // their OWN windows: a single-click drives Provenance, double-click raises the window.
        target = { ViewId::Product, productId };
    else
        return;

    // Asking for the 2D Slice means the channels: a map worn as background goes.
    if (target.kind == ViewId::Slice2D && !m_sliceBackdropProductId.isEmpty())
        setSliceBackdrop(QString());

    // Already on a visible pane → just make it active (tree-select = pane-select).
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].frame && m_slots[i].frame->isVisible() && m_slots[i].view == target) {
            setActivePane(i);
            return;
        }

    // A spectrum that is not on a pane opens in the spectrum row (#843), not in a pane (a pane's
    // view menu still puts one there on purpose).
    if (target.kind == ViewId::Product && m_products1d.contains(target.productId)
        && this->addSpectrumToRow(target.productId)) {
        this->selectSpectrumInRow(target.productId);
        return;
    }

    // Not shown → mount it in the active pane (fall back to pane 0 if that's hidden).
    int slot = (m_activePane >= 0 && m_activePane < 4 && m_slots[m_activePane].frame
                && m_slots[m_activePane].frame->isVisible())
                       ? m_activePane
                       : 0;
    m_slots[slot].view = target;
    clearViewFromOtherSlots(slot);
    mountView(slot);
    syncPick3d2d();
    refreshPaneChrome();
    layout2dPane(true);
    setActivePane(slot);
}

void vtkWindowCube::showSessionRowContextMenu(const QString &viewTag, const QString &productId,
                                              const QPoint &globalPos)
{
    using namespace Qt::StringLiterals;
    // What the row stands for. An intrinsic view (3D Volume / 2D Slice) is as
    // mountable as a product and used to be the one row with no menu at all.
    PaneView target;
    if (viewTag == u"view3d"_s)
        target = PaneView{ ViewId::View3D, {} };
    else if (viewTag == u"slice2d"_s)
        target = PaneView{ ViewId::Slice2D, {} };
    else if (!productId.isEmpty() && isPaneRenderableProduct(productId))
        target = PaneView{ ViewId::Product, productId };

    QMenu menu;
    menu.setToolTipsVisible(true);
    if (target.isNone()) {
        // A product that has no pane renderer (baseline, noise, channel maps, …)
        // lives in its own window. Say so, and offer the one thing that applies,
        // rather than showing nothing at all on right-click.
        const AnalysisProduct p = ProductRegistry::instance().product(productId);
        // A product stored as a FITS on the backend (a baseline-subtracted cube,
        // a mask, a sub-cube) is reopenable for as long as that file exists —
        // which outlives the tool window by far. Without this the row died with
        // its dialog: nothing to click, double-click inert, and a 1.5 GB result
        // sitting in the backend's temp directory that the UI could not reach
        // (user report).
        const QString fitsPath = p.params.value(u"Output path"_s).toString();
        if (!fitsPath.isEmpty()) {
            QAction *open = menu.addAction(u"Open"_s);
            open->setToolTip(u"Open this cube in a new cube window (Enter on the row does "
                             u"the same)."_s);
            QObject::connect(open, &QAction::triggered, this,
                             [this, productId]() { this->openResultCube(productId); });
            // Keeping it. The file is in the backend's TEMP directory, so the
            // honest answer to "how do I hold on to this?" used to be "run
            // Export Sub-Cube as FITS" — a crop dialog, to copy a whole cube
            // (user report). One click, straight into Workspace Exports.
            const QString backendId = p.params.value(u"New dataset ID"_s).toString();
            const bool temporary = p.params.value(u"Storage"_s).toString().contains(
                    u"temporary"_s, Qt::CaseInsensitive);
            if (!backendId.isEmpty() && temporary) {
                QAction *keep = menu.addAction(u"Save a Permanent Copy (Workspace Exports)"_s);
                keep->setToolTip(u"Copy this cube out of the backend's temporary "
                                 u"directory into Workspace Exports, where it survives "
                                 u"the session and the system will not delete it."_s);
                QObject::connect(keep, &QAction::triggered, this,
                                 [this, backendId, label = p.label, fitsPath]() {
                                     this->saveProductCopyToWorkspace(backendId, label, fitsPath);
                                 });
            }
            QAction *where = menu.addAction(u"Copy File Path"_s);
            QObject::connect(where, &QAction::triggered, this, [fitsPath]() {
                QGuiApplication::clipboard()->setText(fitsPath);
            });
            menu.addSeparator();
        }
        // A MEASUREMENT (no renderer, no file, no window) still has something to
        // open: the numbers it recorded. Double-click does it too, but a
        // double-click nobody guesses is the same as no action at all, which is
        // how this row felt (user report).
        const bool inRow = m_resultTabs.owns(productId);
        const bool isMeasurement = fitsPath.isEmpty() && !p.window && !inRow && !p.params.isEmpty();
        if (isMeasurement) {
            QObject::connect(menu.addAction(u"Show the Numbers Again"_s), &QAction::triggered,
                             this, [this, pid = p.productId]() {
                                 const AnalysisProduct prod =
                                         ProductRegistry::instance().product(pid);
                                 if (this->restoreProductOrigin(prod.origin)) {
                                     if (auto *win = this->active2dWin())
                                         win->Render();
                                     if (!this->m_originRestoreNote.isEmpty())
                                         this->statusBar()->showMessage(
                                                 u"Showing %1%2"_s.arg(
                                                         visivo::describeOrigin(prod.origin),
                                                         this->m_originRestoreNote),
                                                 6000);
                                 }
                                 this->showRecordedResult(prod);
                             });
            menu.addSeparator();
        }
        QAction *note = menu.addAction(
                !fitsPath.isEmpty()  ? (p.params.value(u"Storage"_s).toString().contains(
                                                u"Workspace Exports"_s)
                                                ? u"Saved in Workspace Exports"_s
                                                : u"Stored on the backend"_s)
                : isMeasurement      ? u"A measurement: its numbers are in Provenance"_s
                : inRow              ? u"Opens in the Results row"_s
                                     : u"Opens in its own window"_s);
        note->setEnabled(false);
        if (inRow) {
            QObject::connect(menu.addAction(u"Show"_s), &QAction::triggered, this,
                             [this, productId]() { m_resultTabs.show(productId); });
        }
        if (p.window) {
            QObject::connect(menu.addAction(u"Show"_s), &QAction::triggered,
                             this, [win = QPointer<QWidget>(p.window)]() {
                                 if (win) {
                                     win->show();
                                     win->raise();
                                     win->activateWindow();
                                 }
                             });
        }
        this->appendSessionRemoveAction(menu, productId);
        menu.exec(globalPos);
        return;
    }

    QMenu *showIn = menu.addMenu(u"Show in"_s);
    // A spectrum has its own row under the grid (#843); the panes below are the deliberate way.
    if (target.kind == ViewId::Product && m_products1d.contains(target.productId)) {
        const bool inRow = this->spectrumInRow(target.productId);
        QAction *a = showIn->addAction(inRow ? u"Spectrum row  \u2713"_s : u"Spectrum row"_s);
        a->setEnabled(!inRow);
        const QString id = target.productId;
        QObject::connect(a, &QAction::triggered, this, [this, id]() {
            if (this->addSpectrumToRow(id))
                this->selectSpectrumInRow(id);
        });
        showIn->addSeparator();
        this->appendSpectrumSaveActions(menu, target.productId);
    }
    // One entry per VISIBLE pane (numbered), marking where it already shows.
    for (int i = 0; i < 4; ++i) {
        if (!m_slots[i].frame || !m_slots[i].frame->isVisible())
            continue;
        const bool here = (m_slots[i].view == target);
        QString label = QStringLiteral("Pane %1").arg(i + 1);
        if (here)
            label += u"  ✓"_s;
        else if (!m_slots[i].view.isNone())
            label += u"  (replaces %1)"_s.arg(viewTitle(m_slots[i].view));
        QAction *a = showIn->addAction(label);
        a->setEnabled(!here);
        const int slot = i;
        QObject::connect(a, &QAction::triggered, this,
                         [this, target, slot]() { showViewInPane(target, slot); });
    }
    if (m_paneCount < 4) {
        showIn->addSeparator();
        QObject::connect(showIn->addAction(u"New pane"_s), &QAction::triggered, this,
                         [this, target]() { showViewInPane(target, -1); });
    }
    // The PV row: the path is drawn only where it was made; this puts a thin line on the other
    // sky maps too (#1001). Per diagram, off by default.
    if (target.kind == ViewId::Product && pvWidgetFor(target.productId)) {
        menu.addSeparator();
        QAction *onAll = menu.addAction(u"Show path on all maps"_s);
        onAll->setCheckable(true);
        onAll->setChecked(pvPathOnAllMaps(target.productId));
        onAll->setToolTip(u"A thin line on the sky maps, kept even when this PV is not selected"_s);
        const QString pvId = target.productId;
        QObject::connect(onAll, &QAction::toggled, this,
                         [this, pvId](bool on) { this->setPvPathOnAllMaps(pvId, on); });
    }
    this->appendSessionRemoveAction(menu, productId);
    menu.exec(globalPos);
}

void vtkWindowCube::showProductInPane(const QString &productId, int slot)
{
    if (!isPaneRenderableProduct(productId))
        return;
    showViewInPane(PaneView{ ViewId::Product, productId }, slot);
}

void vtkWindowCube::showViewInPane(const PaneView &target, int slot)
{
    if (target.isNone())
        return;
    if (slot < 0) {
        // New pane: grow the grid, then take a slot that TRANSITIONED hidden→visible (assignViews
        // seeds the grown slot with a default like Slice2D, so a plain "None" search would find
        // nothing and must NOT fall back to the active pane — that would replace the user's
        // content).
        std::array<bool, 4> wasVisible{};
        for (int i = 0; i < 4; ++i)
            wasVisible[i] = m_slots[i].frame && m_slots[i].frame->isVisible();
        if (m_paneCount == 1)
            applyPaneLayout(2);
        else if (m_paneCount == 2)
            applyPaneLayout(4);
        slot = -1;
        for (int i = 0; i < 4; ++i)
            if (!wasVisible[i] && m_slots[i].frame && m_slots[i].frame->isVisible()) {
                slot = i;   // the newly-revealed cell
                break;
            }
        if (slot < 0)   // already full / nothing newly visible → first free None, else give up
            for (int i = 0; i < 4; ++i)
                if (m_slots[i].frame && m_slots[i].frame->isVisible()
                    && m_slots[i].view.isNone()) {
                    slot = i;
                    break;
                }
        if (slot < 0)
            return;   // don't steal an occupied pane
    }
    // A stale explicit target (menu left open across a layout change) must not mount into a
    // now-hidden slot.
    if (slot < 0 || slot > 3 || !m_slots[slot].frame || !m_slots[slot].frame->isVisible())
        return;
    m_slots[slot].view = target;
    clearViewFromOtherSlots(slot);   // no-op for a Product (viewWidget==null) → duplication OK
    mountView(slot);
    syncPick3d2d();
    refreshPaneChrome();
    layout2dPane(true);
    setActivePane(slot);
}

void vtkWindowCube::pushProductPaneBadges()
{
    // (#4) Tell the Session tree which VISIBLE pane(s) show each product → pane-number
    // badges. A product duplicated in two panes lists both; one not on screen lists none.
    if (!m_workspaceChrome)
        return;
    QHash<QString, QList<int>> assignments;
    for (int i = 0; i < 4; ++i) {
        if (!m_slots[i].frame || !m_slots[i].frame->isVisible())
            continue;
        if (m_slots[i].view.kind == ViewId::Product && !m_slots[i].view.productId.isEmpty())
            assignments[m_slots[i].view.productId] << (i + 1);   // pane numbers are 1-based
    }
    m_workspaceChrome->setSessionProductPaneAssignments(assignments);
}

void vtkWindowCube::selectSessionSpectrum(const QString &productId)
{
    if (m_workspaceChrome)
        m_workspaceChrome->selectSessionRowForView(QString(), productId);
}

bool vtkWindowCube::activePaneRow(QString *viewTag, QString *productId) const
{
    viewTag->clear();
    productId->clear();
    // While the spectrum row is the selected pane (#843) there is no pane to follow: selecting
    // the row put the tree on the plot's spectrum (selectSpectrumRow), and whatever the user
    // clicked since (a dataset root, say) is theirs.
    if (m_rowSelected && spectrumRowOpen())
        return false;
    if (m_activePane < 0 || m_activePane > 3)
        return false;
    const PaneView &v = m_slots[m_activePane].view;
    if (v.kind == ViewId::View3D)
        *viewTag = u"view3d"_s;
    else if (v.kind == ViewId::Slice2D && !m_sliceBackdropProductId.isEmpty())
        *productId = m_sliceBackdropProductId;   // the slice wearing a map IS that map to the user
    else if (v.kind == ViewId::Slice2D)
        *viewTag = u"slice2d"_s;
    else if (v.kind == ViewId::Product)
        *productId = v.productId;
    return true;
}

void vtkWindowCube::holdSessionRow()
{
    QString tag, pid;
    if (this->activePaneRow(&tag, &pid))
        m_rowFollow.seen(m_activePane, tag, pid);
}

void vtkWindowCube::syncSessionTreeToActivePane()
{
    // Highlight the Session-tree row matching what the active pane now shows. Called both on
    // activePaneChanged AND from refreshPaneChrome, since a view swap mutates the slot without
    // changing the index; only a change of what the pane in front shows moves the highlight.
    QString tag, pid;
    if (!m_workspaceChrome || !this->activePaneRow(&tag, &pid)
        || !m_rowFollow.moved(m_activePane, tag, pid))
        return;
    // None / Spectrum have no tree row: the highlight stays. A row not in the tree yet is
    // looked for again at the next refresh.
    if ((tag.isEmpty() && pid.isEmpty()) || m_workspaceChrome->selectSessionRowForView(tag, pid))
        m_rowFollow.seen(m_activePane, tag, pid);
    else
        m_rowFollow.forget();
}

void vtkWindowCube::refreshPaneInteractors()
{
    // §5.1: the "idle pane takes no input" rule is enforced by the event filter, which
    // swallows every mouse event on a NON-active pane (see eventFilter). We do NOT flip
    // the VTK interactor's Enabled flag — QVTKOpenGLNativeWidget drives its render loop
    // through the interactor, so disabling it paints the pane black. This hook stays so
    // the activation slot has one place to notify the (currently no-op) views.
    for (int i = 0; i < 4; ++i)
        if (m_paneViews[i])
            m_paneViews[i]->setInteractive(i == m_activePane || paneIsArmedTarget(i));
    // §5.1b: the remote 3D widget renders a server stream through its OWN QWidget mouse
    // handlers, so the VTK/Qt-level swallow can't reach it — gate it explicitly. Interactive
    // only when the pane showing the 3D view is the active pane (there is one 3D view).
    // isHidden(), not isVisible(): before the window is first shown every widget
    // reports isVisible() false, and a refresh run then left the 3D view
    // non-interactive until the next focus or layout change.
    if (m_remoteRenderWidget) {
        bool active3d = false;
        for (int i = 0; i < 4; ++i)
            if (m_slots[i].view.kind == ViewId::View3D && m_slots[i].frame
                && !m_slots[i].frame->isHidden()) {
                active3d = (i == m_activePane) || paneIsArmedTarget(i);
                break;
            }
        m_remoteRenderWidget->setInteractive(active3d);
    }
}

void vtkWindowCube::refreshPaneActiveStyles()
{
    // Called on every focus and layout change, which is exactly when the one
    // export entry has to say something else.
    updateExportSelectedAction();
    // §3.2: the active-pane distinction must be VISIBLE, not documented (PaneGrid::styleSlot).
    // While an interaction tool is armed, the pane it LISTENS TO wears a thicker
    // amber border. Every one of these tools installs its observer on a single
    // view and silently ignores clicks in any other, which is unreadable without
    // a mark saying where it is listening — it was previously marked for the 3-D
    // picker only, so the six 2-D tools armed invisibly.
    // Set here rather than alongside each toggle because this function rewrites
    // every pane frame and would otherwise paint over it.
    const bool armed3d = anyTool3dArmed();
    const bool armed2d = anyTool2dArmed();
    // Esc is the way out of an armed tool ("how do I deselect this?"). The
    // shortcut is otherwise the maximized-pane restore, and stays disabled while
    // neither applies so an idle Esc never steals the key from a focused child.
    if (m_escRestoreShortcut)
        m_escRestoreShortcut->setEnabled(armed2d || armed3d || lassoSuspended()
                                         || m_maximizedPane >= 0 || m_paneGrid->rowMaximised());
    for (int i = 0; i < 4; ++i) {
        const bool active = (m_activePane == i) && !m_rowSelected;
        const bool armedHere = (armed3d && m_slots[i].view.kind == ViewId::View3D)
                || (armed2d && m_slots[i].view.kind == ViewId::Slice2D)
                || (m_slots[i].view.kind == ViewId::Product && paneIsArmedTarget(i));
        m_paneGrid->styleSlot(i, active, armedHere);   // border, dot and header wash
    }
    m_paneGrid->styleRow(m_rowSelected && spectrumRowOpen());
    refreshToolHints();
    refreshPaneCursors();
    refreshPaneInteractors();   // §5.1: keep the live interactor in step with the active pane
}

void vtkWindowCube::placeToolHints()
{
    for (ViewHintLabel *hint : m_toolHints)
        if (hint && hint->isVisible())
            hint->place();
}

void vtkWindowCube::refreshToolHints()
{
    // The armed tool that listens to the 3-D view, or to the slice and the maps. One at a time
    // (the pointer group), so the first checked one is it.
    const auto armedTool = [this](bool in3d, visivo::CubePointerTool *out) {
        for (const visivo::CubePointerTool tool : visivo::kCubePointerTools) {
            const QAction *a = this->pointerActionFor(tool);
            if (a && a->isChecked() && visivo::cubePointerToolActsIn3d(tool) == in3d) {
                *out = tool;
                return true;
            }
        }
        return false;
    };
    for (int i = 0; i < 4; ++i) {
        QWidget *host = nullptr;
        QString prompt, brief;   // the prompt, and its short form for a small view
        std::function<QMargins()> plot;   // where the view's plot is, clear of axes and bars
        const bool shown = m_slots[i].frame && m_slots[i].frame->isVisible();
        const ViewId kind = m_slots[i].view.kind;
        visivo::CubePointerTool tool{};
        // The 2-D rules: what the tool wants, and "Esc cancels" when Esc leaves it.
        const auto promptFor = [this, &tool, &brief]() {
            const bool esc = visivo::cubePointerToolCancelsOnEsc(tool);
            brief = visivo::pointerToolPrompt(
                    visivo::cubePointerToolShortHint(tool, this->pvEditing()), esc);
            // The PV tool draws a new path, or edits the one of a diagram: the hint says which.
            return visivo::pointerToolPrompt(visivo::cubePointerToolHint(tool, this->pvEditing()),
                                             esc);
        };
        if (shown && kind == ViewId::View3D) {
            host = m_renderHost;
            // The lasso asks for its click until it has a source; then the border says it is on.
            if (armedTool(true, &tool) && !(tool == visivo::CubePointerTool::KinematicLasso
                                           && m_lassoHasSeed))
                prompt = promptFor();
        } else if (shown && kind == ViewId::Slice2D) {
            host = ui->vtkImage;
            plot = [this]() {
                const double dpr = this->dprFor(/*slice=*/true);
                const auto gutter = this->gutter2dFor(/*slice=*/true);
                if (this->sliceOverlayXAxis && this->sliceOverlayXAxis->GetVisibility()
                    && this->sliceOverlayYAxis && this->sliceWin)
                    return CubeWcs::axisMargins(this->sliceOverlayXAxis, this->sliceOverlayYAxis,
                                                this->sliceWin->GetSize(), gutter.right, dpr);
                return QMargins(int(gutter.left / dpr), int(gutter.top / dpr),
                                int(gutter.right / dpr), 0);
            };
            if (armedTool(false, &tool))
                prompt = promptFor();
            else if (m_lassoEditActive) {
                prompt = visivo::pointerToolPrompt(visivo::cubeLassoRefineHint());
                brief = visivo::pointerToolPrompt(visivo::cubeLassoRefineShortHint());
            }
        } else if (shown && kind == ViewId::Product && m_paneViews[i] && paneIsArmedTarget(i)) {
            host = m_paneViews[i]->widget();
            plot = [view = QPointer<Pane2DView>(m_paneViews[i])]() {
                return view ? view->plotMargins() : QMargins();
            };
            if (armedTool(false, &tool))
                prompt = promptFor();
        }
        if (host && !prompt.isEmpty()) {
            if (!m_toolHints[i])
                m_toolHints[i] = new ViewHintLabel(host);
            m_toolHints[i]->showOn(host, prompt, std::move(plot), brief);
        } else if (m_toolHints[i]) {
            m_toolHints[i]->clearHint();
        }
    }
}

void vtkWindowCube::syncPick3d2d()
{
    // The toolbar 3D/2D toggle only exists at 1 pane; when the header dropdown moves
    // slot 0 to a 2D-family view keep the toggle in step (View3D → 3D, else → 2D).
    if (m_paneCount != 1 || !m_pick3d2d)
        return;
    QSignalBlocker b(m_pick3d2d);
    m_pick3d2d->setCurrentIndex(m_slots[0].view.kind == ViewId::View3D ? 0 : 1);
}

void vtkWindowCube::refreshPaneCursors()
{
    // A 2D pane that is not active still renders, but interactive tools (probe /
    // region / PV) act only on the active pane. Signal that with the cursor: the
    // active 2D data area gets a crosshair, every non-active 2D area keeps the plain
    // arrow — so hovering a secondary pane never *looks* like it will take a tool (§3.2).
    for (int i = 0; i < 4; ++i) {
        const ViewId k = m_slots[i].view.kind;
        if (k == ViewId::Slice2D) {
            // …and an ARMED slice pane keeps the crosshair even when the focus is
            // elsewhere, because it still takes the tool's input.
            if (QWidget *w = viewWidget(m_slots[i].view))
                w->setCursor((m_activePane == i || paneIsArmedTarget(i)) ? Qt::CrossCursor
                                                                        : Qt::ArrowCursor);
        } else if (k == ViewId::Product && m_paneViews[i] && m_paneViews[i]->widget()) {
            // The plain arrow, but for a sky map with a region tool armed: regions
            // are drawn there too (#355). Probe and PV still act on the 2-D Slice.
            m_paneViews[i]->widget()->setCursor(paneIsArmedTarget(i) ? Qt::CrossCursor
                                                                     : Qt::ArrowCursor);
        }
    }
}

void vtkWindowCube::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    // Whether an image viewer is open gates "Send Slice to Image Viewer", and this
    // window is not told when another window appears or closes. Activation is the
    // moment before the user can reach for the tool, so it is a sufficient — and
    // cheap — place to recheck. (Ditto for the cross-window link peers, which the
    // registry already refreshes, but a re-run costs nothing.)
    if (event && event->type() == QEvent::ActivationChange) {
        if (!this->isActiveWindow()) {
            // A press that moved the slice tool cannot be finished by a release in another window.
            m_retargetFrom = nullptr;
            m_retargetTo = nullptr;
            m_retargetReleased = false;
        } else {
            this->applyMomentToolGate();
        }
    }
}

bool vtkWindowCube::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type et = event->type();
    // Cmd+Z / Shift+Cmd+Z on a 2-D view undo the region list while it has a
    // change to undo. The window-wide copilot undo holds the same key, so the
    // view claims it (ShortcutOverride) and handles the key press itself.
    const auto isMapPaneWidget = [this](QObject *w) {
        for (int i = 0; i < 4; ++i)
            if (m_paneViews[i] && w == m_paneViews[i]->widget() && isRegionMapPane(i))
                return true;
        return false;
    };
    if ((et == QEvent::ShortcutOverride || et == QEvent::KeyPress)
        && (watched == ui->vtkImage || (m_vtkMoment && watched == m_vtkMoment.data())
            || isMapPaneWidget(watched))) {
        auto *key = static_cast<QKeyEvent *>(event);
        const bool free = !this->regionDragRunning();
        const bool undo = free && key->matches(QKeySequence::Undo) && m_regions.canUndo();
        const bool redo = free && key->matches(QKeySequence::Redo) && m_regions.canRedo();
        if (undo || redo) {
            event->accept();
            if (et == QEvent::KeyPress) {
                if (undo)
                    this->undoRegionEdit();
                else
                    this->redoRegionEdit();
            }
            return true;
        }
    }
    // The Remote 3-D view has no VTK interactor for "r" (cubeCharCallback): the same key,
    // taken here (issue #1055).
    if (et == QEvent::KeyPress && this->m_remoteRenderWidget
        && watched == this->m_remoteRenderWidget) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (visivo::remote::isCameraResetKeyPress(key->text(), key->modifiers())) {
            this->resetCubeViewKeepingAngle();
            return true;
        }
    }
    // The spectrum row (#843): a press on one of its plots makes the row the selected pane, and a
    // resize of the grid keeps the row at its remembered share of the height.
    if (m_gridSplitter && watched == m_gridSplitter.data() && et == QEvent::Resize) {
        QTimer::singleShot(0, this, [this]() { this->applyRowHeight(); });
    } else if (et == QEvent::MouseButtonPress && !m_rowPlots.isEmpty()) {
        if (const auto *w = qobject_cast<QWidget *>(watched)) {
            for (int i = 0; i < m_rowPlots.size(); ++i) {
                const QPointer<ProfileWidget> &view = m_rowPlots[i].view;
                if (view && (w == view.data() || view->isAncestorOf(w))) {
                    this->selectSpectrumRow(i);
                    break;   // the press goes on to the plot: a click still picks the channel
                }
            }
        }
    }
    // The wheel over a plot zooms it; with Shift held it scrolls the row instead, when its plots
    // overflow (the scroll bar is the other way). macOS turns Shift+wheel into a horizontal delta.
    if (et == QEvent::Wheel && m_rowScroll && !m_rowPlots.isEmpty()) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        QScrollBar *bar = m_rowScroll->verticalScrollBar();
        const auto *w = qobject_cast<QWidget *>(watched);
        const bool inRow = w && (w == m_rowScroll.data() || m_rowScroll->isAncestorOf(w));
        if (inRow && (wheel->modifiers() & Qt::ShiftModifier) && bar && bar->maximum() > 0) {
            const QPoint d = wheel->angleDelta();
            bar->setValue(bar->value() - (d.y() != 0 ? d.y() : d.x()));
            return true;
        }
        // Not Shift: the wheel is for the plots, never for the scroll area. One that reaches a
        // plot's widget (its margin) or the area (a gap) rather than the plot itself zooms the plot
        // under it, or the nearest.
        const bool onPlotWidget = [&] {
            for (const RowPlot &p : std::as_const(m_rowPlots))
                if (p.view && watched == p.view.data())
                    return true;
            return false;
        }();
        if (onPlotWidget || watched == m_rowScroll.data() || watched == m_rowScroll->viewport()) {
            this->zoomRowPlotUnder(wheel);
            return true;
        }
    }
    // Header presses, a double-click on a header (pop-out) and the close of a pop-out window
    // are the PaneGrid's: it emits headerPressed / docks the pane itself.
    // §5.1: ONE activation + idle-input rule for every render pane (2D Slice, local 3D,
    // and each Product Pane2DView). The VTK interactor stays enabled — QVTKOpenGLNativeWidget
    // drives its render through it, so we must NOT disable it. Instead the container
    // swallows the mouse events of an IDLE pane here. The first press on a non-active pane
    // activates it and is swallowed (so it doesn't also begin a drag / window-level); the
    // rest of that gesture is swallowed too; the next gesture on the now-active pane passes
    // through. Hover / wheel on an idle pane do nothing.
    QWidget *rw = qobject_cast<QWidget *>(watched);
    int renderSlot = -1;
    if (rw)
        for (int i = 0; i < 4; ++i) {
            const ViewId k = m_slots[i].view.kind;
            QWidget *paneW = nullptr;
            if (k == ViewId::Slice2D)
                paneW = ui->vtkImage;
            else if (k == ViewId::View3D)
                paneW = ui->vtkCube;
            else if (k == ViewId::Product) {
                // A Product slot renders through its Pane2DView (image), its ProfileWidget
                // (spectrum, #5), or the shared PvDiagramWidget (PV) — match whichever it uses.
                if (m_products1d.contains(m_slots[i].view.productId) && m_paneSpectra[i] && rw
                    && (rw == m_paneSpectra[i] || m_paneSpectra[i]->isAncestorOf(rw)))
                    paneW = rw;   // click landed on the spectrum widget or its child QCustomPlot
                else if (PvDiagramWidget *pvw = pvWidgetFor(m_slots[i].view.productId);
                         pvw && rw && (rw == pvw || pvw->isAncestorOf(rw)))
                    paneW = rw;   // click landed on the PV widget or one of its children
                else if (m_paneViews[i])
                    paneW = m_paneViews[i]->widget();
            }
            // §5.1b: the 3D view's render surface is EITHER the local VTK widget (ui->vtkCube)
            // or the remote widget (server stream) depending on render mode — activation +
            // swallow must recognise both.
            const bool is3dRemote = (k == ViewId::View3D && m_remoteRenderWidget
                                     && rw == m_remoteRenderWidget);
            if (((paneW && paneW == rw) || is3dRemote) && m_slots[i].frame
                && m_slots[i].frame->isVisible()) {
                renderSlot = i;
                break;
            }
        }
    // The tail of a press that moved the tool: moves and the release are the slice's (it got the
    // press). The old widget may keep the mouse grab although it left the screen, or Qt may hand
    // the grab to the slice: either way the release ends the gesture.
    const auto endRetargetGesture = [this]() {
        m_retargetFrom = nullptr;
        m_retargetTo = nullptr;
        m_retargetReleased = false;
    };
    if (m_retargetTo && rw == m_retargetTo && et == QEvent::MouseButtonRelease)
        endRetargetGesture();   // the slice got the release itself
    if (rw && rw == m_retargetFrom
        && (et == QEvent::MouseButtonRelease || et == QEvent::MouseMove
            || et == QEvent::MouseButtonDblClick)) {
        const auto *me = static_cast<QMouseEvent *>(event);
        const bool held = me->buttons().testFlag(Qt::LeftButton);
        if (QWidget *target = m_retargetTo; target && et != QEvent::MouseButtonDblClick
            && (held || et == QEvent::MouseButtonRelease)) {
            QMouseEvent forwarded(et, target->mapFromGlobal(me->globalPosition().toPoint()),
                                  me->globalPosition(), me->button(), me->buttons(),
                                  me->modifiers());
            QCoreApplication::sendEvent(target, &forwarded);
        }
        if (et == QEvent::MouseButtonRelease) {
            // Before the timer ran there is no slice yet: it sends the release itself.
            const bool early = !m_retargetTo;
            endRetargetGesture();
            m_retargetReleased = early;
        } else if (et == QEvent::MouseMove && !held) {
            endRetargetGesture();   // no button down: the gesture is over whatever happened
        }
        return true;
    }
    if (renderSlot >= 0) {
        // A pane showing the view an armed tool listens to keeps its input even
        // when the focus is elsewhere. Without this, selecting another pane — to
        // reach its controls in the Inspector, say — made the armed tool inert
        // with no sign of it: the amber border still said "listening here" while
        // every hover and click was being swallowed.
        // The spectrum row being the selected pane makes this one idle too: a press here takes the
        // focus back from it (m_activePane alone would not change).
        bool nonActive = (m_activePane != renderSlot || m_rowSelected) && !paneIsArmedTarget(renderSlot);
        // A CONTROL inside a pane (the PV diagram's Save as FITS…, its width box, a
        // spectrum's buttons) works on the first click: it activates the pane and the
        // click goes through. Swallowing it made every button need two clicks.
        const bool onControl = qobject_cast<QAbstractButton *>(rw) || qobject_cast<QAbstractSpinBox *>(rw)
                || qobject_cast<QComboBox *>(rw) || qobject_cast<QLineEdit *>(rw)
                || (rw && rw->parentWidget()
                    && (qobject_cast<QAbstractSpinBox *>(rw->parentWidget())
                        || qobject_cast<QComboBox *>(rw->parentWidget())));
        if (onControl) {
            // Activate AFTER the click (on the release, deferred): done during the
            // press, the pane change re-lays the chrome out and the button loses
            // the mouse before its release — it then never emits clicked().
            if (et == QEvent::MouseButtonPress && nonActive)
                m_pendingControlActivation = renderSlot;
            if (et == QEvent::MouseButtonRelease && m_pendingControlActivation == renderSlot) {
                const int slot = renderSlot;
                m_pendingControlActivation = -1;
                QTimer::singleShot(0, this, [this, slot]() { setActivePane(slot); });
            }
            m_paneActivationGesture = nullptr;
            nonActive = false;
        }
        if (et == QEvent::MouseButtonPress) {
            // A slice tool armed, and the press is on the channels or on a moment the tool is not
            // drawing on: the tool moves there, and the same press starts the path (#1001).
            // Done after this event, once the widget is no longer in the middle of it.
            if (!onControl && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton
                && visivo::slicetool::retargetFor(armedToolFamily(), slicePaneFacts(renderSlot))
                        != visivo::slicetool::Retarget::None) {
                const auto *me = static_cast<QMouseEvent *>(event);
                m_retargetFrom = rw;
                m_retargetTo = nullptr;
                m_retargetReleased = false;
                const QPointF global = me->globalPosition();
                const Qt::MouseButtons buttons = me->buttons();
                const Qt::KeyboardModifiers mods = me->modifiers();
                QTimer::singleShot(0, this, [this, renderSlot, global, buttons, mods]() {
                    const int sliceSlot = retargetSliceToolTo(renderSlot);
                    QWidget *target = sliceSlot >= 0 ? ui->vtkImage : nullptr;
                    if (!target) {
                        // The move did not happen (the layout is whole: the swap either ran or
                        // not). The click still does what it did before: take the focus.
                        m_retargetFrom = nullptr;
                        m_retargetReleased = false;
                        setActivePane(renderSlot);
                        this->statusBar()->showMessage(
                                u"The tool could not move to that pane."_s, 4000);
                        return;
                    }
                    // The slice is mounted in its pane now: settle the layout and its fit, so the
                    // press maps onto the pixels the user sees.
                    if (m_slots[sliceSlot].frame && m_slots[sliceSlot].frame->layout())
                        m_slots[sliceSlot].frame->layout()->activate();
                    layout2dPane(true);
                    const QPoint local = target->mapFromGlobal(global.toPoint());
                    // Set before the press: the slice's own filter ends the gesture on a release.
                    m_retargetTo = target;
                    QMouseEvent press(QEvent::MouseButtonPress, local, global, Qt::LeftButton,
                                      buttons, mods);
                    QCoreApplication::sendEvent(target, &press);
                    if (m_retargetReleased) {
                        // The button came up before this ran: finish the click here.
                        QMouseEvent release(QEvent::MouseButtonRelease, local, global,
                                            Qt::LeftButton, Qt::NoButton, mods);
                        QCoreApplication::sendEvent(target, &release);
                        m_retargetFrom = nullptr;
                        m_retargetTo = nullptr;
                        m_retargetReleased = false;
                    }
                    // Otherwise the old widget (or the slice) gets the release, and ends it.
                });
                return true;
            }
            if (nonActive) {
                setActivePane(renderSlot);
                m_paneActivationGesture = rw;   // swallow the rest of this gesture
                return true;
            }
            m_paneActivationGesture = nullptr;  // fresh gesture on the active pane
            // A pane an armed tool listens to is never idle, so the press above passes through to
            // it: it still takes the focus back from the spectrum row.
            if (m_rowSelected && !onControl)
                setActivePane(renderSlot);
        } else if (et == QEvent::MouseMove) {
            if (nonActive)
                return true;                    // no hover interaction on an idle pane
        } else if (et == QEvent::MouseButtonRelease || et == QEvent::MouseButtonDblClick) {
            if (nonActive || m_paneActivationGesture == rw)
                return true;                    // idle input, or tail of the activating gesture
        } else if (et == QEvent::Wheel) {
            if (nonActive)
                return true;                    // no wheel-zoom on an idle pane
        }
    }

    // The Local 3-D view's wheel: VTK's Qt adapter gives one step per whole notch (120) and
    // none for less, the other 3-D views a zoom proportional to the delta (issue #1066).
    if (et == QEvent::Wheel && watched == ui->vtkCube) {
        const double delta = static_cast<QWheelEvent *>(event)->angleDelta().y();
        if (delta != 0.0)
            this->setLocalViewCamera(
                    visivo::dollyCamera(this->localViewCamera(),
                                        visivo::framing::wheelZoomFactor(delta)),
                    /*userMove=*/true);
        return true;
    }

    // Deferred re-fit on resize (the render window hasn't adopted the new size yet).
    if (et == QEvent::Resize) {
        if (watched == ui->vtkCube) {
            // The 3-D camera keeps a vertical view angle: a tall pane cuts the box at the sides
            // and a wide one leaves it small. Reframe by the change of shape, from the size the
            // event carries (the render window has not adopted it yet); the widget's own
            // handler renders right after.
            const QSize size = static_cast<QResizeEvent *>(event)->size();
            if (auto *win = ui->vtkCube->renderWindow())
                if (CubeGeom::reframeForPaneShape(win->GetRenderers()->GetFirstRenderer(),
                                                  m_cube3dShape, size.width(), size.height(),
                                                  cube3dBottomInset()))
                    m_linkCameraTracker.refit(cubeCameraPose());   // our refit, not the user's move
        } else if (watched == ui->vtkImage || watched == m_vtkMoment) {
            const bool slice = (watched == ui->vtkImage);
            QTimer::singleShot(0, this, [this, slice]() { this->layout2dPaneFor(slice, false); });
        } else {
            for (int i = 0; i < 4; ++i)
                if (m_paneViews[i] && watched == m_paneViews[i]->widget()) {
                    QTimer::singleShot(0, this, [this, i]() {
                        if (m_paneViews[i])
                            m_paneViews[i]->fit(false);
                    });
                    break;
                }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

QWidget *vtkWindowCube::viewWidget(const PaneView &v) const
{
    switch (v.kind) {
    case ViewId::View3D:   return m_renderHost;
    case ViewId::Slice2D:  return ui->vtkImage;
    case ViewId::Spectrum: return probePlotWidget;   // ProfileWidget (null until first probe)
    // §3.2 B3: a Product has NO shared singleton widget — each pane owns a Pane2DView
    // (see ensureSlotProductView / mountView). Returning null here means the dedup +
    // collision checks that key on "same render widget" never fire for products, so two
    // panes CAN show two moments (or the same moment) at once.
    case ViewId::Product:  return nullptr;
    default:               return nullptr;
    }
}

ProfileWidget *vtkWindowCube::ensureSlotSpectrumView(int slot, const QString &xLabel,
                                                     const QString &yLabel)
{
    // #5: a per-slot, display-only ProfileWidget for a 1-D spectrum product (independent of
    // the shared probePlotWidget, which the live probe / region owns). Instantiated lazily,
    // one per slot; setupSpectrumPlot runs ONCE here (it insertRow(0)s a title element, so
    // re-running it per mount would accumulate rows).
    if (slot < 0 || slot > 3)
        return nullptr;
    if (!m_paneSpectra[slot])
        m_paneSpectra[slot] = this->createSpectrumView(xLabel, yLabel);
    return m_paneSpectra[slot];
}

ProfileWidget *vtkWindowCube::createSpectrumView(const QString &xLabel, const QString &yLabel)
{
    // The one way a spectrum plot is built for this window: a pane's (ensureSlotSpectrumView) and
    // each plot of the spectrum row (#843) come from here, so they behave alike.
    {
        auto *sp = new ProfileWidget(m_viewParkingLot);
        // The ProfileWidget ctor sets Qt::Window + WA_DeleteOnClose (standalone dialog). For
        // an EMBEDDED pane widget clear both, so it never pops a transient top-level window
        // and a stray close can't delete the cached pointer.
        sp->setWindowFlags(Qt::Widget);
        sp->setAttribute(Qt::WA_DeleteOnClose, false);
        sp->setUsageMode(ProfileWidget::UsageMode::RegionStatic);   // static, non-live display
        sp->setupSpectrumPlot(xLabel, yLabel);
        sp->installEventFilter(this);   // click-to-activate (§5.1)
        // Qt event filters are NOT recursive: a click lands on the child QCustomPlot, so filter
        // the descendants too or a non-active spectrum pane's body won't click-to-activate — then
        // the spectrum tools would target the wrong pane. Built by
        // setupSpectrumPlot above, so the children exist now.
        const auto spKids = sp->findChildren<QWidget *>();
        for (QWidget *kid : spKids)
            kid->installEventFilter(this);
        // The plot keeps its own controls (smoothing, fit, lines, compare, save), as in the image
        // window; it needs the backend for its Gaussian fit.
        sp->setBackend(this->remoteBackendUrl, this->remoteBackendToken);
        // NOT the axis context here: this slot's FIRST product may be on another
        // axis (a channel-axis stack), and pushing the cube's CTYPE / unit /
        // RESTFRQ unconditionally left "Load Lines…" converting to velocity and
        // drawing the numbers as channel indices. mountView decides,
        // both ways, on every mount.
        // The line fit follows the plot it is aimed at when its spectrum changes.
        QObject::connect(sp, &ProfileWidget::spectrumChanged, this, [this, sp]() {
            if (m_spectrumTarget == sp)
                updateSpectrumTarget();
        });
        return sp;
    }
}

Pane2DView *vtkWindowCube::ensureSlotProductView(int slot)
{
    if (slot < 0 || slot > 3)
        return nullptr;
    if (!m_paneViews[slot]) {
        auto *pv = new Pane2DView(this);
        // Shift+left-drag pans a pane only with no tool armed on it (#855).
        pv->setShiftPanAllowed([this]() { return this->mapPointerFree(); });
        // Decoupled WCS: hand the view the dataset-level conversion closures (all const,
        // channel-independent). The per-axis form is the fallback; on the sky the
        // paired one below goes through the file's projection (issue #741).
        Pane2DView::WcsContext ctx;
        ctx.voxelToWcs = [this](int axis, double v, bool *ok) {
            return this->remoteVoxelToWcs(axis, v, ok);
        };
        ctx.hasCelestial = [this]() { return this->remoteHasCelestialAxes(); };
        ctx.axisTitle = [this](int axis) { return this->remoteOverlayAxisTitle(axis); };
        ctx.formatCoord = [this](int axis, double value, double axisSpan) {
            return this->formatRemoteOverlayCoordinate(axis, value, axisSpan);
        };
        // The same paired frame conversion as the 2D Slice's ticks: without it the
        // pane printed native RA/Dec under a "Galactic" title.
        ctx.voxelToFrame = [this](double vx, double vy, double &fx, double &fy) {
            if (!this->remoteFrameSkyAt(vx, vy, fx, fy)) {
                // Off the projection: no coordinate, rather than the linear
                // plane's (formatRemoteOverlayCoordinate leaves it blank).
                fx = fy = std::numeric_limits<double>::quiet_NaN();
            }
            return true;
        };
        pv->setWcsContext(std::move(ctx));
        pv->setWcsAxesVisible(this->showWcsAxes);
        pv->setColourBarShown(this->m_colourBarsShown);
        if (pv->widget())
            pv->widget()->installEventFilter(this);   // click-to-activate + resize-fit
        // §5.2: a window/level DRAG on the pane writes its LUT range and emits this —
        // mirror it into the dock Range fields (drag + dock are one state), and propagate
        // to Linked same-product panes. Only for the ACTIVE pane, and never re-entrantly.
        QObject::connect(pv, &Pane2DView::rangeChanged, this, [this, slot](double lo, double hi) {
            // The fields added to this pane are drawn through its table: the picture follows it.
            if (m_paneViews[slot] && m_paneViews[slot]->hasComposite())
                this->queuePaneComposite(slot);
            this->syncSliceHistogram(/*resample=*/false);   // its markers follow this range
            if (m_applyingPaneDisplay)
                return;
            // A drag (the dock and the buttons say so themselves): the user's range.
            m_paneRange[slot].chosen();
            if (m_activePane == slot && m_paneRangeMin && m_paneRangeMax) {
                QSignalBlocker a(m_paneRangeMin), b(m_paneRangeMax);
                visivo::valuetext::setRange(m_paneRangeMin, m_paneRangeMax, lo, hi);
            }
            propagatePaneRangeWithinWindow(slot);   // range-only: cheap on a live drag
        });
        QObject::connect(pv, &Pane2DView::tableChanged, this,
                         [this, pv]() { this->rebindPaneLutEditors(pv); });
        QObject::connect(pv, &Pane2DView::lutChanged, this, [this, slot]() {
            if (m_paneViews[slot] && m_paneViews[slot]->hasComposite())
                this->queuePaneComposite(slot);
            refreshPaneLutStrip(slot);            // §5.4: keep this pane's header strip current
            this->syncSliceHistogram(/*resample=*/false);   // a stretch moves the range
            if (m_activePane == slot)
                this->showClipFields(/*leaveFocused=*/false);   // a stretch moves the range
            // The product keeps the stretch last chosen on any pane showing it, so
            // its next mount (another pane, a layout change, Session Data) and a
            // recompute come back on it. Before the guard: a linked pane adopting
            // a stretch has chosen it too.
            if (m_paneViews[slot] && m_slots[slot].view.kind == ViewId::Product) {
                auto it = m_products2d.find(m_slots[slot].view.productId);
                if (it != m_products2d.end()) {
                    it->scaleMode = m_paneViews[slot]->scale();
                    it->gamma = m_paneViews[slot]->gamma();
                }
            }
            if (m_applyingPaneDisplay)
                return;
            propagatePaneLutWithinWindow(slot);   // colormap/scale/invert → same-product panes
        });
        // A refused log stretch has to say so: the pane keeps its current scale,
        // and without this the control would simply snap back with no explanation.
        QObject::connect(pv, &Pane2DView::logScaleUnavailable, this, [this, slot]() {
            this->statusBar()->showMessage(
                    u"Log scale needs positive values, and this image has none."_s, 4000);
            refreshPaneLutStrip(slot);
            // And put the DISPLAY section back on the scale still in force.
            // refreshPaneLutStrip() only touches the header strip's colormap
            // button; without this the segmented control sits on Log while the
            // LUT is still linear, which is the one state the control must never
            // show.
            if (slot == m_activePane)
                updateDisplaySectionForActivePane();
        });
        // Linked 2D: a pan/zoom on this pane syncs the same-WCS image panes.
        QObject::connect(pv, &Pane2DView::cameraChanged, this,
                         [this, slot]() { propagate2DCamera(slot); });
        // STEP6-P2: after a fit() re-letterboxes this pane, re-adopt the shared Linked-2D camera
        // (if any) so range/LUT/resize doesn't break the shared zoom.
        QObject::connect(pv, &Pane2DView::fitted, this,
                         [this, slot]() { reassertLinked2DCamera(slot); });
        QObject::connect(pv, &Pane2DView::axesLaidOut, this,
                         [this]() { this->placeToolHints(); }, Qt::QueuedConnection);
        m_paneViews[slot] = pv;
    }
    return m_paneViews[slot];
}

QString vtkWindowCube::viewTitle(const PaneView &v) const
{
    switch (v.kind) {
    case ViewId::View3D:   return paneVariablesAvailable() ? u"3D View \u00b7 %1"_s.arg(mainVariableTitle())
                                                           : u"3D View"_s;
    case ViewId::Slice2D:  return paneVariablesAvailable() ? u"2D Slice \u00b7 %1"_s.arg(mainVariableTitle())
                                                           : u"2D Slice"_s;
    case ViewId::Spectrum: return u"Spectrum"_s;
    case ViewId::Product: {
        if (const QString variable = variableOfRow(v.productId); !variable.isEmpty())
            return variableTitle(variable);
        // The label is IDENTICAL to the Session Data tree row (§3.2 corollary 3):
        // registry → cache → derive "Moment N" from the id (an uncomputed seed slot
        // reads "Moment 0", never a meaningless "Product"). Only a truly unassigned
        // slot (kind None) says "Pick a view".
        const AnalysisProduct p = ProductRegistry::instance().product(v.productId);
        if (!p.label.isEmpty())
            return p.label;
        auto it = m_products2d.constFind(v.productId);
        if (it != m_products2d.constEnd())
            return it->label;
        auto it1 = m_products1d.constFind(v.productId);
        if (it1 != m_products1d.constEnd())
            return it1->label;
        const int at = v.productId.indexOf(u'@');
        if (v.productId.startsWith(u"moment"_s) && at > 6)
            return u"Moment "_s + v.productId.mid(6, at - 6);
        return u"Pick a view"_s;
    }
    default:               return u"Pick a view"_s;
    }
}

QList<vtkWindowCube::PaneView> vtkWindowCube::availableViews() const
{
    // The header dropdown offers the fixed views + every RENDERABLE product
    // (renderer != "") in GENERATION order (registry insertion order), so "the one I
    // just computed" is predictably last — same source + label as the Session Data
    // tree (§3.2: one list, three consumers).
    QList<PaneView> out;
    out << PaneView{ ViewId::View3D, {} } << PaneView{ ViewId::Slice2D, {} };
    // The output's variables (#798): offered before they are read; a pane reads one when it
    // first shows it.
    out << variableViews();
    const auto products = ProductRegistry::instance().productsFor(this->datasetPersistKey());
    for (const AnalysisProduct &p : products)
        // Renderable AND actually cached in THIS window (image in m_products2d, spectrum in
        // m_products1d, or the PV diagram). The registry is session-wide, so a same-dataset
        // sibling window could register a product this window never cached — offering it would
        // mount a blank pane. isPaneRenderableProduct() is the same predicate
        // mountView/activateSessionView use.
        if (!p.renderer.isEmpty() && !isVariableRow(p.productId) && isPaneRenderableProduct(p.productId))
            out << PaneView{ ViewId::Product, p.productId };
    // NO fixed "Spectrum" entry. It was a placeholder for a RESULT, not a view of
    // the dataset: selectable at any time, empty until some tool happened to fill
    // it, and duplicating the SPEC products that already appear above the moment a
    // spectrum exists. A spectrum now shows up the way every other result does —
    // as a product, placed in a pane by the tool that computed it (user request).
    return out;
}

bool vtkWindowCube::paneStacked() const
{
    // Explicit user override wins over the width heuristic (§3.1).
    if (m_paneDirection == PaneDirection::Rows)
        return true;
    if (m_paneDirection == PaneDirection::Cols)
        return false;
    // Auto: measured on the pane CONTAINER (excludes the docks), in logical px.
    const int w = m_paneSplitter ? m_paneSplitter->width() : 0;
    return w > 0 ? (w < 900) : (this->width() < 1100);   // fallback before first layout
}

bool vtkWindowCube::viewHasData(const PaneView &v) const
{
    switch (v.kind) {
    case ViewId::View3D:   return true;   // the window exists only once a cube is open
    case ViewId::Slice2D:  return true;   // the slice pipeline is always present
    case ViewId::Spectrum: return this->probePlotWidget != nullptr;    // probed?
    case ViewId::Product:  return m_products2d.contains(v.productId)
                                || m_products1d.contains(v.productId)   // image OR spectrum
                                || pvWidgetFor(v.productId) != nullptr;   // OR a PV diagram
    default:               return false;
    }
}

bool vtkWindowCube::isPaneRenderableProduct(const QString &productId) const
{
    return m_products2d.contains(productId) || m_products1d.contains(productId)
            || pvWidgetFor(productId) != nullptr
            || isVariableRow(productId);   // read when a pane first shows it (#798)
}

QString vtkWindowCube::productRenderer(const QString &productId) const
{
    if (m_products1d.contains(productId))
        return u"spectrum1d"_s;
    if (m_products2d.contains(productId) || isVariableRow(productId))
        return u"image2d"_s;
    if (pvWidgetFor(productId))
        return u"pvdiagram"_s;
    return QString();
}

QString vtkWindowCube::addImageProduct(const QString &kind, const QString &stableKey,
                                       const QString &label, vtkImageData *img,
                                       const QString &unit, const QVariantMap &params,
                                       const QString &lutName, bool symmetricRange,
                                       const QList<ReplayStep> &replay)
{
    if (!img)
        return QString();
    const QString productId = this->scopedProductId(stableKey);
    const bool recompute = m_products2d.contains(productId);

    Product2D cached;
    cached.imageData = img;
    // NaN-safe display range (generator maps have masked pixels) — reuse the stats helper.
    const MapStats st = computeMapStats(img);
    if (st.valid)
        cached.imageRange = { st.min, st.max };
    else {
        double range[2] = { 0., 1. };
        img->GetScalarRange(range);
        cached.imageRange = { range[0], range[1] };
    }
    if (symmetricRange) {
        double a = std::max(std::abs(cached.imageRange[0]), std::abs(cached.imageRange[1]));
        if (!(a > 0.0))
            a = 1.0;   // an all-zero signed map: zero still sits on the neutral colour
        cached.imageRange = { -a, a };
    }
    // A constant / degenerate map gives lo==hi → a broken LUT range; widen it.
    if (!(cached.imageRange[1] > cached.imageRange[0]))
        cached.imageRange[1] = cached.imageRange[0] + 1.0;
    cached.stats = st;
    cached.statsComputed = true;
    cached.lutName = lutName.isEmpty() ? u"Inferno"_s : lutName;
    cached.scaleMode = LutScale::Mode::Linear;
    cached.gamma = this->m_sliceScaleGamma;
    // What Reset brings back, also once the stretch in force is the one chosen before.
    cached.defaultScaleMode = cached.scaleMode;
    cached.defaultGamma = cached.gamma;
    if (recompute) {
        // A re-run keeps the stretch chosen for the product (issue #404).
        const Product2D &before = m_products2d[productId];
        cached.scaleMode = before.scaleMode;
        cached.gamma = before.gamma;
    }
    cached.label = label;
    cached.unit = unit;
    m_products2d.insert(productId, cached);   // replaces on recompute (statsComputed resets)
    if (productId == this->m_sliceBackdropProductId && cached.imageData) {
        this->showBackdropPixels(cached);   // the slice shows this map as its background
    }
    this->registerAnalysisProduct(kind, label, params, this, productId, u"image2d"_s,
                                  /*origin=*/{},
                                  /*selectInSession=*/true, replay);

    auto visible = [&](int i) { return m_slots[i].frame && m_slots[i].frame->isVisible(); };
    int target = -1;
    if (recompute) {
        // Refresh EVERY visible pane already showing it (duplicated copies), keeping each
        // pane's own LUT (mountView's same-product path).
        for (int i = 0; i < 4; ++i)
            if (visible(i) && m_slots[i].view == PaneView{ ViewId::Product, productId }) {
                mountView(i);
                if (target < 0)
                    target = i;
            }
    }
    if (target < 0)   // first run (or no visible copy): drop into the first free pane, no-steal
        for (int i = 0; i < 4; ++i)
            if (visible(i) && m_slots[i].view.isNone()) {
                m_slots[i].view = PaneView{ ViewId::Product, productId };
                mountView(i);
                target = i;
                break;
            }
    if (target >= 0)
        setActivePane(target);
    refreshPaneChrome();
    this->statusBar()->showMessage(QStringLiteral("%1 ready.").arg(label), 4000);
    return productId;
}

QString vtkWindowCube::keptProbeSpectrum() const
{
    if (m_lastProbeValues.isEmpty())
        return {};
    for (auto it = m_products1d.cbegin(); it != m_products1d.cend(); ++it) {
        if (it.key() == m_spectrumLiveId)
            continue;   // the live preview is the curve itself, not a kept copy
        const Spectrum1D &s = it.value();
        if (visivo::spectrumrow::isKeptCopy(m_lastProbeVoxel[0], m_lastProbeVoxel[1],
                                            m_lastProbeValues, s.pixelX, s.pixelY, s.values))
            return it.key();
    }
    return {};
}

QString vtkWindowCube::keptProbeSpectrumLabel() const
{
    const QString id = this->keptProbeSpectrum();
    return id.isEmpty() ? QString() : m_products1d.value(id).label;
}

void vtkWindowCube::pinCurrentSpectrum()
{
    // #5: promote the current probe spectrum to a first-class 1-D product — it appears in the
    // Session tree (SPEC), is offered in every pane dropdown, is duplicable, and joins the
    // spectrum row. Keep (+) is the one way in, and no path may keep the same curve twice.
    if (m_lastProbeValues.isEmpty()) {
        this->statusBar()->showMessage(
                u"Keep: probe a pixel in the 2D view first."_s, 3000);
        return;
    }
    if (this->probeCurveKept()) {
        this->statusBar()->showMessage(
                u"This spectrum is already kept as %1. Click another pixel to keep a different one."_s
                        .arg(this->keptProbeSpectrumLabel()),
                4000);
        return;
    }
    const int n = ++m_pinnedSpectrumCount;
    const QString productId = this->scopedProductId(QStringLiteral("spectrum%1").arg(n));
    const QString label = QStringLiteral("Spectrum %1").arg(n);
    Spectrum1D s;
    s.key = m_lastProbeKey;
    s.values = m_lastProbeValues;
    s.xLabel = m_lastProbeXLabel;
    s.yLabel = m_lastProbeYLabel;
    s.label = label;
    s.pixelX = m_lastProbeVoxel[0];
    s.pixelY = m_lastProbeVoxel[1];
    s.position = m_lastProbeContext;
    m_products1d.insert(productId, s);

    QVariantMap params;
    if (!m_lastProbeContext.isEmpty())
        params.insert(u"Position"_s, m_lastProbeContext);
    params.insert(u"Channels"_s, QString::number(m_lastProbeKey.size()));
    // The pixel it was probed at travels with it: "which line of sight is this?"
    // is the first thing asked of a pinned spectrum, and the Position string
    // alone cannot put the crosshair back on the slice.
    const QVariantMap origin = visivo::encodeProbeOrigin(m_lastProbeVoxel);
    params.insert(u"Measured on"_s, visivo::describeOrigin(origin));
    this->registerAnalysisProduct(u"spectrum"_s, label, params, this, productId,
                                  u"spectrum1d"_s, origin);

    // A kept spectrum is PERMANENT: it joins the spectrum row (#843), beside the live spectrum if that
    // is still there, and never takes or adds a pane.
    const bool inRow = this->addSpectrumToRow(productId);
    if (inRow)
        this->selectSpectrumInRow(productId);   // its fit / export controls are one click away
    refreshPaneChrome();
    this->syncRowChrome();   // Keep (+) is off for this curve now
    // Where it went, always.
    this->statusBar()->showMessage(
            inRow ? QStringLiteral("Kept %1 in the spectrum row.").arg(label)
                  : QStringLiteral("Kept %1 - pick it from a pane's \u25BE menu or from "
                                   "Session Data.").arg(label),
            6000);
}

QString vtkWindowCube::addSpectrumProduct(const QString &kind, const QString &stableKey,
                                          const QString &label, const QVector<double> &key,
                                          const QVector<double> &values, const QString &xLabel,
                                          const QString &yLabel, const QVariantMap &params)
{
    // #5: the spectrum1d twin of addImageProduct — promote a 1-D generator result (Stack, …)
    // to a first-class SPEC product: cache it in m_products1d, register it (renderer
    // "spectrum1d"), and mount it in a free pane (no-steal), or refresh every visible copy on
    // a recompute of the same stableKey. Reuse this for any tool that yields a 1-D spectrum.
    if (values.isEmpty())
        return QString();
    const QString productId = this->scopedProductId(stableKey);
    const bool recompute = m_products1d.contains(productId);

    Spectrum1D s;
    s.key = key;
    s.values = values;
    s.xLabel = xLabel;
    s.yLabel = yLabel;
    s.label = label;
    s.source = params.value(u"Source"_s).toString();
    m_products1d.insert(productId, s);   // replaces on recompute
    this->registerAnalysisProduct(kind, label, params, this, productId, u"spectrum1d"_s);

    auto visible = [&](int i) { return m_slots[i].frame && m_slots[i].frame->isVisible(); };
    int target = -1;
    if (recompute) {
        // Refresh EVERY visible pane already showing it (spectra re-load on every mount), and the
        // spectrum row when it holds it.
        for (int i = 0; i < 4; ++i)
            if (visible(i) && m_slots[i].view == PaneView{ ViewId::Product, productId }) {
                mountView(i);
                if (target < 0)
                    target = i;
            }
        if (spectrumInRow(productId))
            this->rebuildSpectrumRow();
    }
    // First run (or no copy on screen): into the spectrum row (#843), never a new pane of the grid.
    const bool inRow = this->spectrumInRow(productId) || (target < 0 && this->addSpectrumToRow(productId));
    if (target >= 0)
        setActivePane(target);
    else if (inRow)
        this->selectSpectrumInRow(productId);
    refreshPaneChrome();
    this->statusBar()->showMessage(QStringLiteral("%1 ready.").arg(label), 4000);
    return productId;
}

bool vtkWindowCube::viewAssigned(ViewId kind) const
{
    // Assigned to a slot, visible or not. Only used to tell "hidden by a maximize"
    // apart from "not in the layout at all": a parked view (a 4→1 collapse keeps
    // the other slots' views) must NOT count as showable, or maximizing any pane
    // would let a tool arm against a view nobody can see.
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == kind)
            return true;
    return false;
}

bool vtkWindowCube::slice2dVisible() const
{
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Slice2D && m_slots[i].frame
            && m_slots[i].frame->isVisible())
            return true;
    return false;
}

bool vtkWindowCube::view3dVisible() const
{
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::View3D && m_slots[i].frame
            && m_slots[i].frame->isVisible())
            return true;
    return false;
}

bool vtkWindowCube::anyTool2dArmed() const
{
    const auto armed = [](const QAction *a) { return a && a->isChecked(); };
    return armed(ui->actionExtractSpectrum) || armed(actionExtractPvDiagram.data())
            || armed(actionBoxRegion.data()) || armed(actionCircleRegion.data())
            || armed(actionPolygonRegion.data()) || armed(actionAnnulusRegion.data())
            || armed(actionPolylineRegion.data())
            || m_lassoEditActive;   // the lasso's refine takes the slice pointer too (#968)
}

bool vtkWindowCube::lassoSuspended() const
{
    return !m_lassoActive && m_lassoHasSeed;
}

bool vtkWindowCube::anyTool3dArmed() const
{
    const auto armed = [](const QAction *a) { return a && a->isChecked(); };
    return armed(m_actKinematicLasso.data()) || armed(actionPickSpectrum3d.data());
}

bool vtkWindowCube::paneIsArmedTarget(int slot) const
{
    if (slot < 0 || slot > 3)
        return false;
    const ViewId k = m_slots[slot].view.kind;
    if (k == ViewId::Slice2D)
        return anyTool2dArmed();
    if (k == ViewId::View3D)
        return anyTool3dArmed();
    // A map of the sky plane takes the region tools (#355): they draw there
    // too, so it keeps its input while one is armed, as the slice does. Extract Spectrum and
    // the PV path also listen to the channels and to a moment the slice could wear (#1001).
    if (k == ViewId::Product)
        return visivo::slicetool::isArmedTarget(armedToolFamily(), slicePaneFacts(slot));
    return false;
}

visivo::slicetool::ToolFamily vtkWindowCube::armedToolFamily() const
{
    using visivo::slicetool::ToolFamily;
    const auto armed = [](const QAction *a) { return a && a->isChecked(); };
    if (armed(ui->actionExtractSpectrum) || armed(actionExtractPvDiagram.data()))
        return ToolFamily::SliceOnly;
    return anyRegionToolArmed() ? ToolFamily::Region : ToolFamily::None;
}

visivo::slicetool::PaneFacts vtkWindowCube::slicePaneFacts(int slot) const
{
    visivo::slicetool::PaneFacts f;
    if (slot < 0 || slot > 3)
        return f;
    const PaneView &v = m_slots[slot].view;
    f.sliceView = v.kind == ViewId::Slice2D;
    if (v.kind != ViewId::Product || !m_paneViews[slot] || !m_slots[slot].frame
        || !m_slots[slot].frame->isVisible() || m_paneProductId[slot] != v.productId)
        return f;   // not a map on screen
    f.channelMirror = v.productId == channelMirrorId();
    f.backdropCandidate = !f.channelMirror && isSliceBackdropCandidate(v.productId);
    // The region lookup builds a placement: only when a region tool asks.
    f.regionMap = anyRegionToolArmed() && isRegionMapPane(slot);
    return f;
}

int vtkWindowCube::retargetSliceToolTo(int slot)
{
    using visivo::slicetool::Retarget;
    const Retarget how = visivo::slicetool::retargetFor(armedToolFamily(), slicePaneFacts(slot));
    if (how == Retarget::None)
        return -1;
    // A path or region half drawn belongs to the surface it started on: it is dropped, and the
    // status line says so. Finished ones are products of their own and stay.
    bool cancelled = false;
    if (this->pvModeActive && this->pvDragging) {
        this->pvPolylineVertices.clear();
        this->pvDragging = false;
        this->pvValid = false;
        this->pvCursorValid = false;
        this->refreshPvOverlay();
        cancelled = true;
    }
    QString where;
    if (how == Retarget::ToChannels) {
        // The same swap the pane menu's 2D Slice entry does: the slice comes back here, the
        // moment pane shows its map again.
        setSliceBackdrop(QString());
        where = u"the 2D Slice"_s;
    } else {
        // The same swap arming does, with the pressed map as the one to draw on.
        const QString id = m_slots[slot].view.productId;
        where = m_products2d.value(id).label;
        setActivePane(slot);
        if (!ensureSliceForTools())
            return -1;
    }
    int sliceSlot = -1;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Slice2D && m_slots[i].frame
            && m_slots[i].frame->isVisible()) {
            sliceSlot = i;
            break;
        }
    if (sliceSlot < 0)
        return -1;
    setActivePane(sliceSlot);
    this->refreshPvOverlay();
    this->statusBar()->showMessage(
            cancelled ? u"The tool moved to %1: the path being drawn was cancelled."_s.arg(where)
                      : u"The tool now draws on %1."_s.arg(where),
            6000);
    return sliceSlot;
}

QAction *vtkWindowCube::pointerActionFor(visivo::CubePointerTool tool) const
{
    using visivo::CubePointerTool;
    switch (tool) {
    case CubePointerTool::BoxRegion:       return actionBoxRegion.data();
    case CubePointerTool::CircleRegion:    return actionCircleRegion.data();
    case CubePointerTool::PolygonRegion:   return actionPolygonRegion.data();
    case CubePointerTool::AnnulusRegion:   return actionAnnulusRegion.data();
    case CubePointerTool::PolylineRegion:  return actionPolylineRegion.data();
    case CubePointerTool::ExtractSpectrum: return ui->actionExtractSpectrum;
    case CubePointerTool::PvPath:          return actionExtractPvDiagram.data();
    case CubePointerTool::KinematicLasso:  return m_actKinematicLasso.data();
    case CubePointerTool::Pick3dSpectrum:  return actionPickSpectrum3d.data();
    }
    return nullptr;
}

bool vtkWindowCube::disarmArmedTools()
{
    // The lasso's refine is inside the lasso: Esc leaves it first, the next Esc the lasso.
    if (m_lassoEditActive) {
        this->endLassoEdit();
        this->statusBar()->showMessage(u"Tool disarmed."_s, 2000);
        return true;
    }
    bool any = false;
    // The group holds every tool that takes the pointer (#968): one list, not a copy of it.
    for (QAction *a : m_pointerGroup ? m_pointerGroup->actions() : QList<QAction *>()) {
        if (a && a->isChecked()) {
            a->setChecked(false);   // its own toggled() handler tears the tool down
            any = true;
        }
    }
    // A lasso that another tool displaced keeps its selection and its controls, and has no lit
    // button to click off: with nothing armed, Esc closes it. After the armed tools, before
    // the pane restore (#968).
    if (!any && lassoSuspended()) {
        this->clearKinematicLassoSelection();
        any = true;
    }
    if (any)
        this->statusBar()->showMessage(u"Tool disarmed."_s, 2000);
    return any;
}

int vtkWindowCube::acquirePaneForProduct(const QString &productId, bool mayBorrow,
                                         bool avoidActivePane)
{
    // A result the user asked for has to become VISIBLE. Placing it only "if a pane
    // happens to be free" meant that in a full layout the tool answered with a row
    // in Session Data and a status line, which reads as the tool doing nothing.
    if (productId.isEmpty())
        return -1;
    auto visible = [this](int i) { return m_slots[i].frame && m_slots[i].frame->isVisible(); };
    for (int i = 0; i < 4; ++i)
        if (visible(i) && m_slots[i].view.kind == ViewId::Product
            && m_slots[i].view.productId == productId)
            return i;   // already on screen
    // For a live preview, not the active pane: that is the slice being hovered.
    // For a finished product the exclusion is wrong — the pane the tool just
    // vacated is usually the active one, and skipping it sent the kept spectrum
    // into Session Data with an empty pane sitting right there.
    auto firstFree = [&]() {
        for (int i = 0; i < 4; ++i)
            if ((!avoidActivePane || i != m_activePane) && visible(i)
                && m_slots[i].view.isNone())
                return i;
        return -1;
    };
    int slot = firstFree();
    // Grow before taking anything: 1 → 2 → 4. assignViews() auto-fills only the
    // cube's intrinsic views (3-D, 2-D slice) and only when they are not already on
    // screen, so a grown pane normally comes up free; when it does not (the slice
    // lands in it), grow once more.
    while (slot < 0 && m_paneCount < 4) {
        applyPaneLayout(m_paneCount == 1 ? 2 : 4);
        slot = firstFree();
    }
    if (slot < 0 && mayBorrow)
        slot = borrowPaneSlot(productId);
    if (slot < 0)
        return -1;
    m_slots[slot].view = PaneView{ ViewId::Product, productId };
    mountView(slot);
    return slot;
}

visivo::panes::MapPane vtkWindowCube::mapPaneKind(int slot, const QString &productId) const
{
    using visivo::panes::MapPane;
    if (slot < 0 || slot > 3 || !m_slots[slot].frame || !m_slots[slot].frame->isVisible()
        || paneIsLent(slot))
        return MapPane::Other;
    const PaneView &pv = m_slots[slot].view;
    if (!productId.isEmpty()
        && (pv == PaneView{ ViewId::Product, productId }
            || (pv.kind == ViewId::Slice2D && productId == m_sliceBackdropProductId)))
        return MapPane::Shows;
    if (pv.isNone()
        || (pv.kind == ViewId::Product && !viewHasData(pv) && !isVariableRow(pv.productId)))
        return MapPane::Free;   // nothing in it, or an empty "No moment map" pane
    // What is on screen, not the pane's name: while the slice wears a map it is a map
    // pane, and the "Channels" pane beside it is where the slice went.
    if (pv.kind == ViewId::Slice2D)
        return m_sliceBackdropProductId.isEmpty() ? MapPane::Slice : MapPane::Map;
    if (pv.kind == ViewId::Product && pv.productId == channelMirrorId())
        return MapPane::Slice;
    if (pv.kind == ViewId::Product && m_products2d.contains(pv.productId))
        return MapPane::Map;
    return MapPane::Other;
}

int vtkWindowCube::showComputedMap(const QString &productId)
{
    using visivo::panes::MapPane;
    const PaneView map{ ViewId::Product, productId };
    std::array<MapPane, 4> panes{};
    for (int i = 0; i < 4; ++i)
        panes[i] = this->mapPaneKind(i, productId);
    int slot = visivo::panes::slotForComputedMap(panes, m_activePane);
    if (slot < 0) {
        slot = acquirePaneForProduct(productId, /*mayBorrow=*/false, /*avoidActivePane=*/false);
        if (slot >= 0)
            setActivePane(slot);
    } else {
        // A recompute: every copy on screen gets the new pixels, not only one.
        for (int i = 0; i < 4; ++i)
            if (panes[i] == MapPane::Shows && m_slots[i].view == map)
                mountView(i);
        if (panes[slot] == MapPane::Shows)
            setActivePane(slot);
        else
            showViewInPane(map, slot);
    }
    refreshPaneChrome();   // also refreshes the active map's Inspector stats
    return slot;
}

int vtkWindowCube::borrowPaneSlot(const QString &productId)
{
    auto visible = [this](int i) { return m_slots[i].frame && m_slots[i].frame->isVisible(); };
    auto duplicateOnScreen = [&](int i) {
        for (int j = 0; j < 4; ++j)
            if (j != i && visible(j) && m_slots[j].view == m_slots[i].view)
                return true;
        return false;
    };
    int best = -1, bestScore = 0;
    for (int i = 0; i < 4; ++i) {
        if (!visible(i) || i == m_activePane)
            continue;
        if (m_slots[i].view.kind == ViewId::Slice2D)
            continue;   // the source of every 2-D tool — taking it breaks the tool
        if (paneIsLent(i))
            continue;   // already lent out to something else
        // Cheapest to displace first: a duplicate of a view that stays on screen
        // anyway, then a derived product (recomputable, still in Session Data),
        // then a primary view like the 3-D render.
        const int score = duplicateOnScreen(i)                    ? 3
                        : (m_slots[i].view.kind == ViewId::Product) ? 2
                                                                    : 1;
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    if (best < 0)
        return -1;
    m_borrowedPanes.insert(productId, m_slots[best].view);
    this->statusBar()->showMessage(
            u"Borrowed pane %1 (was %2) (it comes back when the tool ends)."_s
                    .arg(best + 1)
                    .arg(viewTitle(m_slots[best].view)),
            6000);
    return best;
}

bool vtkWindowCube::paneIsLent(int slot) const
{
    return slot >= 0 && slot <= 3 && m_slots[slot].view.kind == ViewId::Product
            && m_borrowedPanes.contains(m_slots[slot].view.productId);
}

void vtkWindowCube::releaseBorrowedPane(const QString &productId)
{
    const auto it = m_borrowedPanes.constFind(productId);
    if (it == m_borrowedPanes.constEnd())
        return;
    const PaneView displaced = it.value();
    m_borrowedPanes.remove(productId);
    // Find the pane by PRODUCT, not by the slot it was lent from: a 4→1 collapse
    // swaps views between slots.
    for (int slot = 0; slot < 4; ++slot) {
        if (m_slots[slot].view.kind != ViewId::Product
            || m_slots[slot].view.productId != productId)
            continue;
        // Never hand back a view that has meanwhile been mounted elsewhere — the
        // fixed views are singleton widgets, so two slots claiming one leaves the
        // other blank.
        bool elsewhere = false;
        for (int j = 0; j < 4; ++j)
            if (j != slot && !displaced.isNone() && m_slots[j].view == displaced)
                elsewhere = true;
        m_slots[slot].view = elsewhere ? PaneView{} : displaced;
        mountView(slot);
        return;
    }
}

void vtkWindowCube::startLiveSpectrum()
{
    // #5b: the live probe preview is a transitory "Spectrum at the probe (live)" product, shown in the spectrum
    // row (#843) rather than a floating window or a pane of the grid.
    if (!m_spectrumLiveId.isEmpty()) {
        // Already running: a new probe brings the curve back when the row was shut or the curve
        // taken out of it (#1033), unless a pane is showing it.
        bool onPane = false;
        for (int i = 0; i < 4; ++i)
            onPane = onPane
                    || (m_slots[i].frame && m_slots[i].frame->isVisible()
                        && m_slots[i].view == PaneView{ ViewId::Product, m_spectrumLiveId });
        if (!onPane && !(this->spectrumRowOpen() && this->spectrumInRow(m_spectrumLiveId))) {
            this->addSpectrumToRow(m_spectrumLiveId);
            this->updateLiveSpectrumHeader();
        }
        return;
    }
    m_spectrumLiveId = this->scopedProductId(u"spectrumlive"_s);
    Spectrum1D s;
    s.xLabel = this->spectralAxisTitle().isEmpty() ? u"Spectral axis"_s : this->spectralAxisTitle();
    s.yLabel = this->intensityAxisLabel();
    s.label = u"Spectrum at the probe (live)"_s;
    m_products1d.insert(m_spectrumLiveId, s);
    // No Provenance reveal: this product exists because the user just ARMED a tool
    // in Inspector ▸ Analysis, and jumping the panel to an empty Provenance page
    // ("No recorded parameters") took the tool list out from under them.
    this->registerAnalysisProduct(u"spectrum"_s, s.label, QVariantMap{}, this, m_spectrumLiveId,
                                  u"spectrum1d"_s);
    ProductRegistry::instance().setStatus(m_spectrumLiveId, u"live"_s);   // italic/muted in tree

    // The live preview opens in the spectrum row (#843): no pane is taken or added, so the slice
    // being hovered keeps its size. NOT selected — the source pane keeps focus for hover.
    this->addSpectrumToRow(m_spectrumLiveId);
    this->updateLiveSpectrumHeader();
    refreshPaneChrome();
}

void vtkWindowCube::stopLiveSpectrum()
{
    if (m_spectrumLiveId.isEmpty())
        return;
    const QString id = m_spectrumLiveId;
    m_spectrumLiveId.clear();
    // A spectrum the user PICKED (clicked a pixel, so the probe is frozen) is a
    // result and survives the tool: it is promoted to a permanent SPEC product,
    // there in Session Data to come back to. A spectrum that was still tracking
    // the cursor is a preview and goes with the tool — otherwise every arm/disarm
    // would leave a row nobody asked for.
    const bool promote = this->probeFrozen && !m_lastProbeValues.isEmpty()
            && !this->probeCurveKept();
    // Out of the row first, but a row about to take the pinned spectrum in its place stays open at
    // its height instead of closing and opening again.
    this->removeSpectrumFromRow(id, /*closeIfEmpty=*/!promote);
    m_products1d.remove(id);
    ProductRegistry::instance().removeProduct(id);   // drops the transitory tree entry
    // A borrowed pane goes back to what it was showing (this also un-mounts the
    // live product from it).
    releaseBorrowedPane(id);
    // Any pane still showing the live spectrum (i.e. not a borrowed one) returns
    // to "Pick a view" — the product is gone.
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product && m_slots[i].view.productId == id) {
            m_slots[i].view = {};
            mountView(i);
        }
    // AFTER the live product is gone, so the pane it just vacated is the free one
    // the promoted product lands in (pinCurrentSpectrum registers it from
    // m_lastProbe*, with the pixel in its Provenance, and places it).
    if (promote)
        this->pinCurrentSpectrum();
    this->closeSpectrumRowIfEmpty();
    refreshPaneChrome();
}

void vtkWindowCube::updateLiveSpectrumPane(const QVector<double> &key,
                                           const QVector<double> &values,
                                           const QString &pixelLabel,
                                           bool evenIfFrozen)
{
    // #5b: push the current probe spectrum into the live product + its pane (real-time on
    // hover), unless frozen. The pane header's qualifier shows the current pixel.
    if (m_spectrumLiveId.isEmpty() || (this->probeFrozen && !evenIfFrozen))
        return;
    Spectrum1D &s = m_products1d[m_spectrumLiveId];
    s.key = key;
    s.values = values;
    const bool labelsChanged = s.xLabel != m_lastProbeXLabel || s.yLabel != m_lastProbeYLabel;
    s.xLabel = m_lastProbeXLabel;
    s.yLabel = m_lastProbeYLabel;
    s.pixelX = m_lastProbeVoxel[0];
    s.pixelY = m_lastProbeVoxel[1];
    s.position = m_lastProbeContext;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product && m_slots[i].view.productId == m_spectrumLiveId
            && m_paneSpectra[i]) {
            if (labelsChanged)
                m_paneSpectra[i]->setSpectrumAxisLabels(s.xLabel, s.yLabel);
            m_paneSpectra[i]->updateSpectrumPlot(key, values, u"Spectrum at the probe (live)"_s, /*live=*/true);
            m_paneSpectra[i]->setSpectrumContext(s.source.isEmpty() ? this->filepath : s.source, s.pixelX,
                                                 s.pixelY, s.position);
        }
    this->refreshSpectrumRowCurve(m_spectrumLiveId);   // …and the row, when it draws it
    Q_UNUSED(pixelLabel);   // the pane header owns the pixel line (updateLiveSpectrumHeader)
    this->updateLiveSpectrumHeader();
}

QString vtkWindowCube::liveSpectrumQualifier() const
{
    // The pixel and the state of the live spectrum, for the header of whatever shows it: a pane's
    // qualifier and the spectrum row's. Three states, each with its own next step.
    namespace sr = visivo::spectrumrow;
    const sr::ProbeState state = !this->probeFrozen ? sr::ProbeState::Live
            : this->probeCurveKept() ? sr::ProbeState::Kept : sr::ProbeState::Held;
    return sr::probeStateText(state, this->probeVoxel[0], this->probeVoxel[1],
                              this->keptProbeSpectrumLabel());
}

void vtkWindowCube::updateLiveSpectrumHeader()
{
    if (m_spectrumLiveId.isEmpty())
        return;
    this->syncRowChrome();   // the row's qualifier carries the same state
    const QString px = u"pixel (%1, %2)"_s.arg(this->probeVoxel[0]).arg(this->probeVoxel[1]);
    QStringList parts{ u"Spectrum at the probe (live)"_s, px };
    if (!m_lastProbeContext.isEmpty())
        parts << m_lastProbeContext;
    // A plot's ProfileWidget runs in RegionStatic mode (its Live/Pinned pill and click-to-pin
    // hint are suppressed by design), so the tool's state and the ways OUT of it go in the meta
    // line: otherwise the whole interaction is undiscoverable (hover tracks, a click holds the
    // spectrum at its pixel, another click moves it, and nothing on screen said any of that, so
    // the tool read as "never finishes"). Three states, each with its own next step; "already
    // saved" is the one that stops ending the tool from reading as losing the spectrum.
    const QString hint = !this->probeFrozen
            ? u"\U0001F7E2 Live - hover the slice to track, click a pixel to hold its spectrum"_s
            : this->probeCurveKept()
            ? u"\U0001F4BE Saved as \u201C%1\u201D in Session Data  ·  click the slice "
              u"to resume tracking"_s.arg(this->keptProbeSpectrumLabel())
            : u"\U0001F512 Held at this pixel - click the slice to resume tracking  ·  "
              u"Keep (+) keeps it in Session Data  ·  "
              u"ending the tool (Extract Spectrum / Esc) keeps it too"_s;
    const QString meta = parts.join(u"  \u00B7  "_s);
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product
            && m_slots[i].view.productId == m_spectrumLiveId && m_paneSpectra[i]) {
            m_paneSpectra[i]->setSpectrumMeta(meta, hint);
            if (m_slots[i].qualifier)
                m_slots[i].qualifier->setText(this->liveSpectrumQualifier());
        }
    // …and the plot of the spectrum row that draws it.
    for (const RowPlot &p : std::as_const(m_rowPlots))
        if (p.view && p.primary == m_spectrumLiveId)
            p.view->setSpectrumMeta(meta, hint);
}

QWidget *vtkWindowCube::emptyStateWidget(const PaneView &v)
{
    // A pane with no data shows WHAT is missing and the action that fills it (§3.1) —
    // never a degenerate render (fake axes / repeated ticks) that reads as a bug.
    QPointer<QWidget> *slot = (v.kind == ViewId::Product)  ? &m_momentEmptyState
                             : (v.kind == ViewId::Spectrum) ? &m_spectrumEmptyState
                                                            : nullptr;
    if (!slot)
        return nullptr;   // View3D / Slice2D always have data
    if (*slot)
        return *slot;

    const QLatin1StringView ink(VisivoTheme::kOnSurfaceVariant());
    auto *w = new QWidget(m_viewParkingLot);
    w->setStyleSheet(u"background:#000004;"_s);   // matches the viewport
    auto *outer = new QVBoxLayout(w);
    outer->addStretch(1);
    auto *title = new QLabel(w);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:13px;").arg(ink));
    outer->addWidget(title);
    auto *sub = new QLabel(w);
    sub->setAlignment(Qt::AlignCenter);
    sub->setWordWrap(true);
    sub->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;").arg(ink));
    outer->addWidget(sub);
    if (v.kind == ViewId::Product) {
        title->setText(u"No moment map"_s);
        sub->setText(u"Compute one from Analysis ▸ Moment maps"_s);
        auto *btn = new QPushButton(u"Compute Moment 0"_s, w);
        btn->setCursor(Qt::PointingHandCursor);
        auto *row = new QHBoxLayout();
        row->addStretch(1);
        row->addWidget(btn);
        row->addStretch(1);
        outer->addSpacing(8);
        outer->addLayout(row);
        // setMomentOrder() is the same entry the Analysis ▸ Moment maps action uses:
        // it carries the busy guard, the Computing card state and the failure path
        // (startComputation() alone bypasses them).
        QObject::connect(btn, &QPushButton::clicked, this,
                         [this]() { this->setMomentOrder(0); });
    } else {   // Spectrum
        title->setText(u"No spectrum"_s);
        sub->setText(u"Click a pixel in the 2D view to trace its spectrum"_s);
        // Parity with the moment empty state (§3.2): a first-class action, not just a
        // hint. Arms the same Extract-Spectrum probe mode as Analysis ▸ Extract Spectrum.
        auto *btn = new QPushButton(u"Extract Spectrum…"_s, w);
        btn->setCursor(Qt::PointingHandCursor);
        auto *row = new QHBoxLayout();
        row->addStretch(1);
        row->addWidget(btn);
        row->addStretch(1);
        outer->addSpacing(8);
        outer->addLayout(row);
        QObject::connect(btn, &QPushButton::clicked, this, [this]() {
            if (ui->actionExtractSpectrum && !ui->actionExtractSpectrum->isChecked())
                ui->actionExtractSpectrum->trigger();   // enter probe mode → click a pixel
        });
    }
    outer->addStretch(1);
    *slot = w;
    return w;
}

QWidget *vtkWindowCube::noProductStateWidget(int slot)
{
    // Neutral placeholder for a None pane (e.g. the 3rd/4th pane at 4-up before any
    // product exists). Per-slot cached: several panes can be None simultaneously, and a
    // widget can only live in one host. No compute button — products are added from
    // Analysis and auto-placed here, or activated from Session Data (user request).
    if (slot < 0 || slot > 3)
        return nullptr;
    if (m_noProductState[slot])
        return m_noProductState[slot];
    const QLatin1StringView ink(VisivoTheme::kOnSurfaceVariant());
    auto *w = new QWidget(m_viewParkingLot);
    w->setStyleSheet(u"background:#000004;"_s);   // matches the viewport
    auto *outer = new QVBoxLayout(w);
    outer->addStretch(1);
    auto *title = new QLabel(u"No product available"_s, w);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:13px;").arg(ink));
    outer->addWidget(title);
    auto *sub = new QLabel(u"Compute a product, or pick a view from the pane header ▾"_s, w);
    sub->setAlignment(Qt::AlignCenter);
    sub->setWordWrap(true);
    sub->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;").arg(ink));
    outer->addWidget(sub);
    outer->addStretch(1);
    m_noProductState[slot] = w;
    return w;
}

void vtkWindowCube::clearViewFromOtherSlots(int keepSlot)
{
    // One slot per RENDER WIDGET. In B2 all products share the single moment pipeline
    // (m_vtkMoment), so two product panes would fight over one widget → deduplicate by
    // widget identity, which also keeps 3D (one GL context) and the 2D slice single.
    // In B3 each product gets its own Pane2DView widget, so distinct products no longer
    // collide here and true duplication (Moment 0 ∥ Moment 1) becomes possible.
    if (keepSlot < 0 || keepSlot > 3)
        return;
    const PaneView keep = m_slots[keepSlot].view;
    // A PV diagram is ONE widget per cut (unlike per-slot images/spectra), so it cannot
    // live in two panes — dedup it by product id, treating it like a singular view.
    if (keep.kind == ViewId::Product && pvWidgetFor(keep.productId)) {
        for (int j = 0; j < 4; ++j)
            if (j != keepSlot && m_slots[j].view == keep) {
                m_slots[j].view = {};
                // Unlike the per-slot image/spectrum dedup (widget stays put), the SINGLE PV
                // widget will be reparented to keepSlot, so this slot's host would be left
                // blank — remount it now to show its None placeholder.
                mountView(j);
            }
        return;
    }
    QWidget *w = viewWidget(keep);
    if (!w)
        return;   // None / not-yet-created Spectrum: nothing to deduplicate
    for (int j = 0; j < 4; ++j)
        if (j != keepSlot && viewWidget(m_slots[j].view) == w) {
            m_slots[j].view = {};
            // The singular widget is about to be reparented into keepSlot, so
            // this slot's host is left empty — remount it to show its "Pick a
            // view" placeholder. Harmless before "Show in ▸" learned to move a
            // fixed view (only products reached here, and they return above),
            // and a blank pane the moment it did.
            mountView(j);
        }
}

// The default display range of a signed field (a velocity moment): centred on the median,
// 4 robust sigmas wide but never wider than the pixels themselves (MomentDisplayRange.h).
// Returns false on degenerate data so the caller keeps the true min/max (§3.2).
static bool robustSymmetricMomentRange(vtkImageData *img, double &lo, double &hi)
{
    vtkDataArray *sc = img ? img->GetPointData()->GetScalars() : nullptr;
    if (!sc)
        return false;
    std::vector<double> v;
    const vtkIdType n = sc->GetNumberOfTuples();
    v.reserve(static_cast<size_t>(n));
    for (vtkIdType i = 0; i < n; ++i)
        v.push_back(sc->GetComponent(i, 0));
    return visivo::momentrange::robustSymmetricRange(std::move(v), lo, hi);
}

void vtkWindowCube::loadProductIntoMomentPipeline(const QString &productId, bool force)
{
    // B2: the single moment pipeline (m_vtkMoment) shows one product at a time; make it
    // hold THIS product's cached image before a Product pane mounts the shared widget.
    // Data + camera + overlay-cache only — the CALLER fits + renders (layout2dPane /
    // layout2dPaneFor), so this stays safe to call from inside mountView() before the
    // widget is on screen and never double-renders during a layout pass. `force` re-loads
    // even when the id is unchanged (a same-order recompute produced a NEW image).
    if (!force && m_momentPipelineProductId == productId)
        return;   // already showing it — avoid redundant reload in the mount loops
    auto it = m_products2d.constFind(productId);
    if (it == m_products2d.constEnd() || !it->imageData)
        return;
    m_momentPipelineProductId = productId;
    this->momentDisplaySource->SetOutput(it->imageData);
    this->momentColors->SetInputData(it->imageData);
    // Colormap + range come from the product (by kind): a velocity moment gets a
    // diverging map and a robust range, intensity keeps its sequential map + min/max.
    this->m_activeMomentLutName = it->lutName;
    LutScale::build(this->lutMoment, it->lutName.toStdString(), it->scaleMode,
                    it->imageRange[0], it->imageRange[1], it->gamma);
    // Velocity: sparse noise-spike pixels fall OUTSIDE the robust range → paint them
    // transparent (like NaN) so they don't dominate; intensity leaves this off so a
    // bright peak above the range is never hidden.
    if (it->clampOutliers) {
        this->lutMoment->SetUseAboveRangeColor(1);
        this->lutMoment->SetAboveRangeColor(0., 0., 0., 0.);
        this->lutMoment->SetUseBelowRangeColor(1);
        this->lutMoment->SetBelowRangeColor(0., 0., 0., 0.);
    } else {
        this->lutMoment->SetUseAboveRangeColor(0);
        this->lutMoment->SetUseBelowRangeColor(0);
    }
    this->lutMoment->Build();   // append the special (above/below/NaN) colors into the table
    this->lutMoment->Modified();
    if (auto *r = this->momentWin->GetRenderers()->GetFirstRenderer()) {
        r->ResetCamera();
        r->ResetCameraClippingRange();
    }
    this->m_moment2dFitted.forget();   // another map is framed whole
    // Force the overlay to recompute against the new image on the next render.
    this->lastMomentOverlayVisibleBounds = { std::numeric_limits<double>::quiet_NaN(),
                                             std::numeric_limits<double>::quiet_NaN(),
                                             std::numeric_limits<double>::quiet_NaN(),
                                             std::numeric_limits<double>::quiet_NaN() };
    this->lastMomentOverlayViewportSize = { -1, -1 };
}

int vtkWindowCube::firstVisibleSlot() const
{
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].frame && m_slots[i].frame->isVisible())
            return i;
    return 0;
}

void vtkWindowCube::buildPaneSlots()
{
    const QLatin1StringView fg(VisivoTheme::kOnSurface());
    const QLatin1StringView fgMuted(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView pri(VisivoTheme::kPrimary());

    m_viewParkingLot = new QWidget(this);
    m_viewParkingLot->setObjectName(u"viewParkingLot"_s);
    m_viewParkingLot->hide();
    new QVBoxLayout(m_viewParkingLot);   // a layout so parked views can be re-parented cleanly

    // The slots' chrome (frame, header, title, controls, maximise and pop-out buttons) and
    // the two columns are the shared PaneGrid's; the window keeps what is cube-specific.
    m_paneGrid = new PaneGrid(m_paneSplitter, this, this);
    m_paneGrid->setTitleProvider([this](int slot) { return viewTitle(m_slots[slot].view); });
    m_paneGrid->build(/*installColumns=*/false);   // the splitter still holds the raw views
    connect(m_paneGrid, &PaneGrid::headerPressed, this, [this](int slot) { setActivePane(slot); });
    connect(m_paneGrid, &PaneGrid::maximiseToggled, this, [this](int slot) {
        // ⤢ toggles in-workspace maximize (§3.2): first click maximizes THIS pane,
        // clicking the ⤡ on the maximized pane (or Esc) restores the layout.
        if (m_maximizedPane < 0)
            this->maximizePane(slot);
        else
            this->restorePaneMaximize();
    });
    connect(m_paneGrid, &PaneGrid::paneDetached, this, [this](int slot) {
        setActivePane(slot);   // the detached pane becomes the single app-wide active pane
        refreshPaneChrome();
        QTimer::singleShot(0, this, [this, slot]() { refitDetachablePane(slot); });
    });
    connect(m_paneGrid, &PaneGrid::paneDocked, this, [this](int slot) {
        refreshPaneChrome();
        QTimer::singleShot(0, this, [this, slot]() { refitDetachablePane(slot); });
    });
    for (int i = 0; i < 4; ++i) {
        const PaneGrid::Slot &g = m_paneGrid->slot(i);
        m_slots[i].frame = g.frame;
        m_slots[i].header = g.header;
        m_slots[i].dot = g.dot;
        m_slots[i].titleBtn = g.titleBtn;
        m_slots[i].qualifier = g.qualifier;
        m_slots[i].viewHost = g.viewHost;
        m_slots[i].viewHostLayout = g.viewHostLayout;
        m_slots[i].controls = g.controls;
        m_slots[i].maxBtn = g.maxBtn;
        m_slots[i].view = {};

        // §5.4: the LUT strip is a real button — a 30×9 swatch of THIS pane's colormap.
        // Click activates the pane and opens the colormap popover (list + Edit/Invert/Reset).
        // Shown only on 2-D LUT panes (Product / Slice); hidden for 3D / Spectrum / None.
        auto *lutBtn = new QToolButton();
        lutBtn->setCursor(Qt::PointingHandCursor);
        lutBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
        lutBtn->setIconSize(QSize(30, 9));
        lutBtn->setToolTip(u"Colour map - click to change"_s);
        lutBtn->setStyleSheet(u"QToolButton{background:transparent;border:1px solid #2A3238;"
                              u"border-radius:2px;padding:1px;}QToolButton:hover{border-color:%1;}"_s
                                      .arg(pri));
        lutBtn->setVisible(false);
        QObject::connect(lutBtn, &QToolButton::clicked, this,
                         [this, i]() { this->showPaneLutStripPopover(i); });
        m_paneGrid->addHeaderWidget(i, lutBtn);
        m_slots[i].lutBtn = lutBtn;
    }

    // Esc restores the layout when a pane is maximized (§3.2). Enabled ONLY while
    // maximized, so an idle Esc never steals the key from a focused child / dialog.
    m_escRestoreShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    m_escRestoreShortcut->setEnabled(false);
    QObject::connect(m_escRestoreShortcut, &QShortcut::activated, this, [this]() {
        // An armed tool first: it is the more recent, more modal state, and the
        // amber border it paints is the thing the user is trying to get rid of.
        if (disarmArmedTools())
            return;
        if (m_maximizedPane >= 0)
            restorePaneMaximize();
        else if (m_paneGrid->rowMaximised()) {
            this->setSpectrumRowMaximised(false);
            refreshPaneActiveStyles();   // an idle Esc is free again
        }
    });

    // Park the raw views FIRST — setupWorkspaceDocks() put m_renderStack + ui->vtkImage
    // straight into m_paneSplitter; parking (reparent) removes them so the splitter is
    // empty before the columns go in (otherwise the stretch factors below land on the
    // wrong indices). applyPaneLayout() mounts the visible ones back.
    if (!m_vtkMoment)
        m_vtkMoment = new QVTKOpenGLNativeWidget();
    for (QWidget *w : { static_cast<QWidget *>(ui->vtkImage), static_cast<QWidget *>(m_vtkMoment) })
        if (w)
            w->installEventFilter(this);   // either 2-D host can drive layout2dPane
    visivo::addResetKeyView(ui->vtkImage, /*main=*/false);
    visivo::addResetKeyView(m_vtkMoment, /*main=*/false);
    // §5.1: the local 3-D viewport body must also click-to-activate (its interactor is
    // gated in refreshPaneInteractors), so a body click re-activates 3D — not just the
    // header. ClickFocus so no hover focus.
    if (ui->vtkCube) {
        ui->vtkCube->installEventFilter(this);
        ui->vtkCube->setFocusPolicy(Qt::ClickFocus);
    }
    auto park = [this](QWidget *w) {
        if (!w)
            return;
        w->setParent(m_viewParkingLot);
        if (auto *l = m_viewParkingLot->layout())
            l->addWidget(w);
        w->hide();
    };
    park(m_renderHost);
    park(ui->vtkImage);
    park(m_vtkMoment);

    // The columns (left = slot0/slot2, right = slot1/slot3, spec §3.2) go into
    // m_paneSplitter, which is empty now that the raw views are parked, so they land at
    // indices 0 and 1.
    m_paneGrid->installColumns();
    m_leftColumn = m_paneGrid->leftColumn();
    m_rightColumn = m_paneGrid->rightColumn();
}

void vtkWindowCube::loadSpectrumView(ProfileWidget *sp, const QString &productId)
{
    // Everything a spectrum plot needs to show @p productId, whoever hosts it: a pane (mountView)
    // or a plot of the spectrum row (#843). The curve, its axes, the spectral-axis context, the
    // provenance of the CSV export and the export gate of the live region spectrum.
    const auto it = m_products1d.constFind(productId);
    if (!sp || it == m_products1d.constEnd())
        return;
    const Spectrum1D &s = *it;
    // A slot's ProfileWidget is created ONCE (with the first product's axes/header). When it
    // is reused for a DIFFERENT product, refresh the axis titles + header so a channel-axis
    // stack after a velocity-axis pin doesn't keep stale labels / "Region spectrum".
    sp->setSpectrumAxisLabels(s.xLabel, s.yLabel);
    // The spectral-axis context follows the PRODUCT's axis, and is set both
    // ways on every mount: supplied for a product on the cube's own axis
    // (probe / region / live spectrum), explicitly cleared for one on another
    // axis (a channel-axis stack), so a line list is refused there instead of
    // being placed with the cube's velocity numbers. Setting it only one way
    // left a re-mount of the same channel product carrying stale context
    // (setSpectrumAxisLabels sees no label change, so it clears nothing).
    if (s.xLabel.isEmpty() || s.xLabel == spectralAxisTitle())
        pushSpectralAxisContext(sp);
    else
        sp->setSpectralAxisContext(QString(), QString(), 0.0);
    sp->setSpectrumMeta(s.label.isEmpty() ? QString() : s.label);
    // What the CSV export writes as provenance: the dataset, and the line of
    // sight when there is one (a region or a stack has none).
    sp->setSpectrumContext(s.source.isEmpty() ? this->filepath : s.source, s.pixelX, s.pixelY,
                           s.position);
    // Call unconditionally: an EMPTY live product clears the plot (so a slot reused from a
    // previous spectrum doesn't show stale data until the first hover).
    sp->updateSpectrumPlot(s.key, s.values, s.label, /*live=*/false);
    // The overlay of the live region spectrum belongs to that product only:
    // a slot reused for another spectrum must not keep the curves.
    const bool isLiveRegion = !m_regionLiveId.isEmpty() && productId == m_regionLiveId;
    // Exporting the live spectrum keeps it first, at full resolution (#521).
    if (isLiveRegion)
        sp->setExportGate([this](std::function<void()> proceed) {
            this->keepLiveRegionForExport(std::move(proceed));
        });
    else
        sp->setExportGate({});
    if (!isLiveRegion && sp->overlaySpectrumCount() > 0)
        sp->setOverlaySpectra({});
}

void vtkWindowCube::mountView(int slot)
{
    if (slot < 0 || slot > 3 || !m_slots[slot].viewHostLayout || !m_viewParkingLot)
        return;
    // First empty this host — park whatever is currently in it (a previous view, or
    // a stale occupant after a swap) so a slot never holds two views.
    auto *vhl = m_slots[slot].viewHostLayout;
    this->rememberVariableLook(slot);   // a variable's look follows it to the next pane (#798)
    while (vhl->count()) {
        QLayoutItem *it = vhl->takeAt(0);
        if (QWidget *old = it ? it->widget() : nullptr) {
            old->setParent(m_viewParkingLot);
            if (auto *pl = m_viewParkingLot->layout())
                pl->addWidget(old);
            old->hide();
        }
        delete it;
    }
    const PaneView v = m_slots[slot].view;
    // The active pane may have just been given another view without the focus
    // moving (activePaneChanged then never fires): its DISPLAY title and status
    // summary follow it on every way out of here, early returns included.
    const auto followActive = qScopeGuard([this, slot]() {
        // The pane the histogram reads need not be the active one (#1105).
        this->syncSliceHistogram(/*resample=*/false);
        if (slot != m_activePane)
            return;
        updateActiveProductSummary();
        updateDisplaySectionForActivePane();
    });
    // §3.2 B3: a Product pane renders into its OWN Pane2DView (display-only), configured
    // from the shared per-product cache — so two panes can show two different moments,
    // or the same moment, without a shared-pipeline collision.
    Pane2DView *pv = nullptr;
    QWidget *w = nullptr;
    if (v.kind == ViewId::Product && viewHasData(v) && m_products1d.contains(v.productId)) {
        // #5: a 1-D spectrum product renders into the slot's OWN ProfileWidget (like a moment
        // uses its own Pane2DView) — so two panes can show two different spectra, or the same
        // one, independently. Spectra are small → just re-load on every mount.
        const Spectrum1D &s = m_products1d[v.productId];
        ProfileWidget *sp = ensureSlotSpectrumView(slot, s.xLabel, s.yLabel);
        this->loadSpectrumView(sp, v.productId);
        // The live product's header carries the tool's state and the ways out of it (below);
        // the live region's overlay belongs to that product only (loadSpectrumView clears it
        // from any other).
        const bool isLiveProduct = !m_spectrumLiveId.isEmpty() && v.productId == m_spectrumLiveId;
        const bool isLiveRegion = !m_regionLiveId.isEmpty() && v.productId == m_regionLiveId;
        m_paneProductId[slot] = v.productId;
        w = sp;
        if (isLiveRegion) {
            QMetaObject::invokeMethod(this, [this]() {
                this->updateLiveRegionHeader();
                this->pushLiveRegionOverlay();
            }, Qt::QueuedConnection);
        }
        if (isLiveProduct) {
            // After the assignment below, so the header helper finds this slot
            // mounted; deferred because mountView() is mid-flight.
            QMetaObject::invokeMethod(this, [this]() { this->updateLiveSpectrumHeader(); },
                                      Qt::QueuedConnection);
        }
    } else if (v.kind == ViewId::Product && pvWidgetFor(v.productId)) {
        // #5: the PV diagram is hosted IN the pane (one widget per cut — PV is not
        // duplicable, matching its former single-window model). It carries its own
        // position/velocity axes + header, so we embed it wholesale (like spectrum1d embeds
        // ProfileWidget). Embed flags are cleared in the fetch handler; nothing to re-load here
        // — setPvData already filled it.
        m_paneProductId[slot] = v.productId;
        w = pvWidgetFor(v.productId);
    } else if (v.kind == ViewId::Product && viewHasData(v)) {
        pv = ensureSlotProductView(slot);
        const Product2D &p = m_products2d[v.productId];
        // Seed the by-kind default on a FIRST mount OR when this slot is reused for a
        // DIFFERENT product; keep the pane's own LUT/range only on a same-product recompute
        // (lutInitialized alone can't tell those apart — it's per-slot, not per-product).
        const bool sameProduct = pv->lutInitialized() && (m_paneProductId[slot] == v.productId);
        // A same-product remount keeps THIS pane's own range only when the user chose it:
        // a pane still on the range its product seeded takes the new map's default, or a
        // recompute over a narrower channel range would stay on the first clip (#752).
        if (!sameProduct || !m_paneRange[slot].userSet) {
            // Its own stretch on a recompute (another pane may have changed the product's).
            pv->setImageData(p.imageData, p.imageRange[0], p.imageRange[1],
                             sameProduct ? pv->scale() : p.scaleMode);
            if (!sameProduct) {
                pv->setColorMap(p.lutName, p.scaleMode, p.gamma, p.clampOutliers);
                pv->forgetFittedView();   // another map is framed whole
            }
            m_paneProductId[slot] = v.productId;
            m_paneRange[slot].seeded();
        } else {
            // Recompute of the SAME product: keep THIS pane's own LUT + range, swap only the
            // pixels (§5.3 / acceptance #7 — two panes on the same product may differ).
            pv->setImageData(p.imageData, pv->rangeMin(), pv->rangeMax());
        }
        this->finishVariableMount(slot, pv, v.productId, !sameProduct);
        w = pv->widget();
    } else if (v.kind == ViewId::Product && this->isVariableRow(v.productId)) {
        // A variable of the output that is not read yet (#798): the pane says so, and the read
        // starts. The plane arrives through applyVariablePlane, which mounts again.
        this->wantVariable(this->variableOfRow(v.productId));
        w = this->variableStateWidget(slot, v);
        // A plane already read (kept by the combined view) is built at once: mount it, after
        // this mount has finished.
        if (m_products2d.contains(v.productId))
            QTimer::singleShot(0, this, [this, slot, v]() {
                if (m_slots[slot].view == v)
                    this->mountView(slot);
            });
    } else {
        // No data yet → the empty state (what's missing + the action); fixed views →
        // their singleton widget (§3.1).
        w = viewHasData(v) ? viewWidget(v) : emptyStateWidget(v);
    }
    if (!w && v.isNone())
        w = noProductStateWidget(slot);   // neutral "No product available" placeholder
    if (!w)
        return;   // truly nothing to show — leave the host empty
    if (auto *p = w->parentWidget())
        if (auto *l = p->layout())
            l->removeWidget(w);
    w->setParent(m_slots[slot].viewHost);
    vhl->addWidget(w, 1);
    w->show();
    // Fit the Pane2DView against its now-visible host (letterbox + colorbar + overlay).
    // Only once the frame is actually visible, so a layout pass that mounts before
    // showing frames doesn't fit into a stale size (applyPaneLayout re-fits after).
    if (pv && m_slots[slot].frame && m_slots[slot].frame->isVisible())
        pv->fit(true);
    // A map pane mounted while a PV path is up shows it too (and a reused pane
    // drops a path that does not belong to its product).
    if (pv)
        this->refreshPvOverlay();
    // …and the region list, when the map is of the cube's sky plane (#355).
    if (pv) {
        this->refreshPaneRegionOverlays();
        // A sky map on screen enables the region tools. Queued: a layout pass
        // mounts before it shows the frames, and a gate run now would see no
        // map and no slice and un-arm a tool for good.
        QTimer::singleShot(0, this, [this]() { this->applyMomentToolGate(); });
    }
    // The PV diagram on screen is a source of contours (its mount is not a map's,
    // so it asks for the tools to be gated again on its own).
    if (!pv && w && qobject_cast<PvDiagramWidget *>(w))
        QTimer::singleShot(0, this, [this]() { this->applyMomentToolGate(); });
    // The contours of a map follow it: a pane given to another view or map must
    // not keep drawing the lines of the one it had.
    this->syncProductContours();
    // …and refit once the move has settled: the pane's own resize refit runs a tick
    // later, when VTK may still report the OLD size, and the view then keeps a camera
    // for the old pane (an image shrunk into a corner after a swap or a relayout).
    this->scheduleSettledRefit(slot);
}

unsigned long vtkWindowCube::paneCameraMTime(int slot) const
{
    if (slot < 0 || slot > 3)
        return 0;
    vtkRenderer *ren = nullptr;
    if (m_slots[slot].view.kind == ViewId::Product && m_paneViews[slot])
        ren = m_paneViews[slot]->renderer();
    else if (m_slots[slot].view.kind == ViewId::Slice2D && this->sliceWin)
        ren = this->sliceWin->GetRenderers()->GetFirstRenderer();
    return (ren && ren->GetActiveCamera()) ? ren->GetActiveCamera()->GetMTime() : 0;
}

void vtkWindowCube::scheduleSettledRefit(int slot)
{
    if (slot < 0 || slot > 3)
        return;
    const int generation = ++m_refitGeneration[slot];
    const PaneView view = m_slots[slot].view;
    const unsigned long camera = paneCameraMTime(slot);
    QTimer::singleShot(120, this, [this, slot, generation, view, camera]() {
        if (generation != m_refitGeneration[slot] || m_slots[slot].view != view)
            return;   // a newer mount or relayout owns this pane now
        if (!m_slots[slot].frame || !m_slots[slot].frame->isVisible())
            return;
        if (paneCameraMTime(slot) != camera)
            return;   // panned / zoomed (or already refit) since: leave that view alone
        if (view.kind == ViewId::Product && m_paneViews[slot])
            m_paneViews[slot]->fit(true);
        else if (view.kind == ViewId::Slice2D)
            this->layout2dPaneFor(/*slice=*/true, /*force=*/true);
    });
}

void vtkWindowCube::parkView(int slot)
{
    if (slot < 0 || slot > 3 || !m_viewParkingLot)
        return;
    // Product panes have no shared singleton (viewWidget → null); their widget is the slot's
    // own Pane2DView (image) OR ProfileWidget (spectrum, #5). Park whichever is in the host.
    QWidget *w = viewWidget(m_slots[slot].view);
    if (!w && m_slots[slot].view.kind == ViewId::Product) {
        QWidget *spectrumW = m_paneSpectra[slot];   // ProfileWidget IS-A QWidget (upcast)
        if (spectrumW && spectrumW->parentWidget() == m_slots[slot].viewHost)
            w = spectrumW;
        else if (m_paneViews[slot])
            w = m_paneViews[slot]->widget();
    }
    if (!w || !m_slots[slot].viewHost)
        return;
    // Only park a view that actually lives in THIS slot's host — never steal one
    // that a visible slot currently owns (its parent is the source of truth).
    if (w->parentWidget() != m_slots[slot].viewHost)
        return;
    if (auto *l = m_slots[slot].viewHost->layout())
        l->removeWidget(w);
    w->setParent(m_viewParkingLot);
    if (auto *l = m_viewParkingLot->layout())
        l->addWidget(w);
    w->hide();
}

void vtkWindowCube::assignViews(const std::array<bool, 4> &visible)
{
    // Fills the empty VISIBLE slots (not slots 0..panes-1 — stacked 2-pane is {0,2}).
    auto onScreen = [&](const PaneView &id) {
        for (int j = 0; j < 4; ++j)
            if (visible[j] && m_slots[j].view == id)
                return true;
        return false;
    };
    if (visible[0] && m_slots[0].view.isNone())
        m_slots[0].view = { ViewId::View3D, {} };
    // Auto-fill only the cube's INTRINSIC views (3D on slot 0, the 2D Slice next). Moment /
    // Spectrum are PRODUCTS — never pre-seed them: an empty pane at 4-up shows the neutral
    // "No product available" state, and a computed product fills the first free pane (or
    // waits in Session Data for manual activation). This avoids a wall of "compute me"
    // placeholders the user didn't ask for (user request).
    const std::array<PaneView, 1> order{ PaneView{ ViewId::Slice2D, {} } };
    for (int i = 0; i < 4; ++i) {
        if (!visible[i] || !m_slots[i].view.isNone())
            continue;
        for (const PaneView &cand : order) {
            if (!onScreen(cand)) {
                m_slots[i].view = cand;
                break;
            }
        }
        // Nothing left → the pane stays None → "No product available" empty state.
    }
    // A view must live in exactly one slot: clear any duplicate a hidden slot still
    // holds before mounting (else parkView could later steal a visible slot's widget).
    for (int i = 0; i < 4; ++i)
        if (visible[i] && !m_slots[i].view.isNone())
            clearViewFromOtherSlots(i);
    for (int i = 0; i < 4; ++i)
        if (visible[i])
            mountView(i);
}

void vtkWindowCube::choosePaneView(int slot, const PaneView &cand)
{
    const bool backdropHere =
            m_slots[slot].view.kind == ViewId::Slice2D && !m_sliceBackdropProductId.isEmpty();
    // Already this map (drawn on through the slice): nothing to change.
    if (backdropHere && cand.kind == ViewId::Product
        && cand.productId == m_sliceBackdropProductId) {
        refreshPaneChrome();
        return;
    }
    // Asking for the 2D Slice while the slice wears a map means "stop drawing on the map":
    // the panes go back as they were.
    if (!m_sliceBackdropProductId.isEmpty() && cand.kind == ViewId::Slice2D) {
        setSliceBackdrop(QString());
        return;
    }
    // Any other choice on the map's pane: the background goes first.
    if (backdropHere)
        setSliceBackdrop(QString());
    // A FIXED view (single shared widget) already shown elsewhere RELOCATES via a swap, so
    // neither pane goes blank. A Product has a per-slot Pane2DView (viewWidget → null), so it
    // can DUPLICATE — fall through to the set path and give this pane its own copy (§3.2 B3).
    if (viewWidget(cand)) {
        for (int j = 0; j < 4; ++j) {
            if (j != slot && m_slots[j].view == cand) {
                std::swap(m_slots[slot].view, m_slots[j].view);
                swapPaneFields(slot, j);
                mountView(slot);
                mountView(j);
                syncPick3d2d();
                refreshPaneChrome();
                layout2dPane(true);
                return;
            }
        }
    }
    m_slots[slot].view = cand;
    clearViewFromOtherSlots(slot);
    mountView(slot);
    syncPick3d2d();
    refreshPaneChrome();
    layout2dPane(true);
}

void vtkWindowCube::showSliceFromRowClick(const QString &viewTag)
{
    if (viewTag != u"slice2d"_s)
        return;
    std::array<visivo::panes::MapPane, 4> panes{};
    for (int i = 0; i < 4; ++i)
        panes[i] = this->mapPaneKind(i);
    if (!visivo::panes::clickedSliceTakesPane(panes, m_activePane))
        return;   // on screen (the press went to it), or the active pane is not a 2-D one
    this->choosePaneView(m_activePane, PaneView{ ViewId::Slice2D, {} });
    // Taking a map off the slice may put the channels back in another pane: go to them.
    this->focusSessionViewIfVisible(u"slice2d"_s, QString());
}

void vtkWindowCube::refreshPaneChrome()
{
    // A pane given another view may have taken a PV's diagram in or out of the active pane.
    this->refreshPvViewState();
    // The 2-D channel bar lives on the slice, or on the Channels pane while the
    // slice wears a map. A Channels pane switched to something else gives it back.
    if (this->channelOverlay2d && this->channelOverlay2d->parentWidget() != ui->vtkImage
        && channelMirrorSlot() < 0) {
        attachChannelBar2d(ui->vtkImage);
        this->channelOverlay2d->setVisible(m_sliceBackdropProductId.isEmpty());
        this->layout2dPaneFor(/*slice=*/true, /*force=*/false);   // room for the bar again
    }
    // The slice wears a map only in the pane it was put there for: any view change
    // that took the slice out of that pane (menu, toggle, swap) means channels.
    // A pane merely hidden by the layout keeps its view, and the background.
    if (!m_sliceBackdropProductId.isEmpty()
        && (m_sliceBackdropSlot < 0 || m_sliceBackdropSlot > 3
            || m_slots[m_sliceBackdropSlot].view.kind != ViewId::Slice2D)) {
        setSliceBackdrop(QString());   // then this refresh carries on with the slice
    }
    // Re-gate the slice tools. setActivePane() emits activePaneChanged only when
    // the pane INDEX changes, so replacing the content of the pane already in
    // focus — 3-D swapped for the slice, say — left the tools at whatever the
    // previous view had set: disabled with a stale reason, or enabled on a view
    // that cannot take them.
    applyMomentToolGate();
    // Same reason for the DISPLAY title and the status summary: they name the
    // view in the active pane, which may have changed under the same index.
    updateDisplaySectionForActivePane();
    updateActiveProductSummary();

    // Move the per-view controls into whichever slot currently shows that view.
    auto detach = [](QWidget *w) {
        if (!w)
            return;
        if (w->parentWidget() && w->parentWidget()->layout())
            w->parentWidget()->layout()->removeWidget(w);
        // Hide it too: with the dropdown available at 1 pane a view may have no header
        // control, and a merely-removed (not hidden) widget lingers at stale geometry.
        // The rehost branches below call show() on whichever control they re-add.
        w->hide();
    };
    // §3.2: the Slice/Moment segmented toggle is retired — the header dropdown is the
    // single 2D view selector (a computed moment is just another product in the list).
    // Keep it detached + hidden so its stale wiring never surfaces in a header.
    if (SegmentedToggle *combo2d = m_uiAssembler ? m_uiAssembler->combo2dMode() : nullptr)
        detach(combo2d);
    detach(m_renderModeSlot);
    if (m_renderHint)
        m_renderHint->unhost(this);   // hosted again below, in the 3-D pane's header
    const QList<PaneView> choices = availableViews();
    for (int i = 0; i < 4; ++i) {
        auto &s = m_slots[i];
        const bool shown = s.frame && s.frame->isVisible();
        // Title is a dropdown at EVERY pane count (§3.2): the most direct gesture is to
        // act on the pane you want to change. The " ▾" chevron makes it read as a menu;
        // it lists the fixed views + every renderable product; picking a view shown
        // elsewhere swaps the two slots, otherwise it moves the view here.
        if (s.titleBtn) {
            s.titleBtn->setPopupMode(QToolButton::InstantPopup);
            // A slice wearing a map as background (setSliceBackdrop) IS that map to the
            // user: same title, and the map's entry is the checked one below.
            const bool backdropHere = s.view.kind == ViewId::Slice2D
                    && !m_sliceBackdropProductId.isEmpty();
            // The pane that keeps the channels while a tool draws on the map is the 2D Slice to
            // the user: same title, same menu entry, same Session Data row (#1001).
            const bool mirrorHere = s.view.kind == ViewId::Product
                    && s.view.productId == channelMirrorId();
            const PaneView shownAs = backdropHere
                    ? PaneView{ ViewId::Product, m_sliceBackdropProductId }
                    : (mirrorHere ? PaneView{ ViewId::Slice2D, {} } : s.view);
            s.titleBtn->setText(viewTitle(shownAs) + u"  ▾"_s);
            s.titleBtn->setToolTip(
                    mirrorHere ? u"The cube's channel; while a tool draws on the moment map it "
                                 u"follows the channel bar"_s
                               : QString());
            QMenu *menu = new QMenu(s.titleBtn);
            menu->setToolTipsVisible(true);
            for (const PaneView &cand : choices) {
                // A choice already on screen is checked and carries the pane number that
                // shows it (§3.2) — the dropdown answers "where is this?" at a glance.
                int atPane = -1;
                for (int p = 0; p < 4; ++p)
                    if (m_slots[p].frame && m_slots[p].frame->isVisible()
                        && m_slots[p].view == cand) {
                        atPane = p;
                        break;
                    }
                // Collision (§3.2): a DIFFERENT view already using cand's render widget on
                // a visible pane, while THIS pane doesn't own that widget. In B2 all moment
                // products share the single pipeline, so a second pane can't show another
                // moment — picking it would EVICT the on-screen one (a masked loss, not a
                // swap). Disable + explain, rather than silently steal. Fixed views have
                // distinct widgets so they never collide; relocating the SAME product
                // (exact match, handled by the swap below) stays allowed. B3 gives each
                // product its own Pane2DView widget → no collision → these re-enable.
                QWidget *wCand = viewWidget(cand);
                int collideJ = -1;
                if (wCand && viewWidget(s.view) != wCand)
                    for (int j = 0; j < 4; ++j)
                        if (j != i && m_slots[j].frame && m_slots[j].frame->isVisible()
                            && viewWidget(m_slots[j].view) == wCand
                            && m_slots[j].view != cand) {
                            collideJ = j;
                            break;
                        }
                QString label = viewTitle(cand);
                // The slice worn as a map by THIS pane is shown here as the map; its
                // "2D Slice" entry is the way back to the channels, not "already here".
                if (backdropHere && cand.kind == ViewId::Slice2D && atPane == i)
                    atPane = -1;
                if (mirrorHere && cand.kind == ViewId::Slice2D)
                    atPane = i;   // this pane IS the 2D Slice for now
                if (backdropHere && cand.kind == ViewId::Product
                    && cand.productId == m_sliceBackdropProductId)
                    atPane = i;
                if (atPane >= 0)
                    label += QStringLiteral("   ·  P%1").arg(atPane + 1);
                else if (collideJ >= 0)
                    label += QStringLiteral("   ·  P%1").arg(collideJ + 1);  // the blocking pane
                // Duplication hint: a product shown in ANOTHER pane is NOT checked here
                // (this pane doesn't show it) and reads "· P1" — clicking it DUPLICATES it
                // into this pane (each Product gets its own Pane2DView, §3.2 B3). Only the
                // view THIS pane currently shows is checked.
                // Image and spectrum products duplicate (each pane has its own view);
                // the PV diagram is a single widget that MOVES.
                if (atPane >= 0 && atPane != i && cand.kind == ViewId::Product
                    && !pvWidgetFor(cand.productId))
                    label += u"  (duplicate here)"_s;
                QAction *a = menu->addAction(label);
                a->setCheckable(true);
                a->setChecked(cand == shownAs);
                if (collideJ >= 0) {
                    // Disabled + the pane number reads as "can't - a moment is in P3"
                    // without needing the tooltip (which stays as the full explanation).
                    a->setEnabled(false);
                    a->setToolTip(QStringLiteral("%1 is already shown in P%2, one moment map "
                                                 "at a time")
                                          .arg(viewTitle(m_slots[collideJ].view))
                                          .arg(collideJ + 1));
                    continue;
                }
                QObject::connect(a, &QAction::triggered, this,
                                 [this, i, cand]() { this->choosePaneView(i, cand); });
            }
            QMenu *old = s.titleBtn->menu();
            s.titleBtn->setMenu(menu);
            if (old)
                old->deleteLater();
        }
        // Qualifier: the 3D view carries one ("volume"), and the live spectrum its
        // probe state — written back below, since this loop clears every other one.
        if (s.qualifier)
            s.qualifier->setText(s.view.kind == ViewId::View3D ? u"volume"_s : QString());
        // Per-view controls: only the 3D view has one now (Auto/Local/Remote).
        // Placed by layout, not by isVisible(): a refresh before the window is
        // on screen saw no pane as visible, and a single-pane window never got
        // the control until the layout changed.
        const bool laidOut = s.frame && !s.frame->isHidden();
        if (laidOut && s.controls && s.view.kind == ViewId::View3D && m_renderModeSlot) {
            // The rendering chip sits left of the switch it belongs to (hidden
            // unless it has something to say).
            if (m_renderHint)
                m_renderHint->hostIn(s.controls);
            m_renderModeSlot->setParent(s.controls->parentWidget());
            s.controls->addWidget(m_renderModeSlot);
            m_renderModeSlot->show();
        }
    }
    this->refreshVariableQualifiers();   // a variable's pane says which plane it shows (#798)
    // What the panes show decides which variables are read and which let go: after this change
    // has settled, so a layout in transit does not free what the next state shows.
    this->queueVariableReconcile();
    refreshPaneActiveStyles();
    updateDisplaySectionForActivePane();   // §5.2: view of the active pane may have changed
    syncSessionTreeToActivePane();         // reverse sync when the active pane's view changed
    for (int i = 0; i < 4; ++i)
        refreshPaneLutStrip(i);            // §5.4: keep each header strip on its pane's LUT
    m_linkNoReceiverHintShown = false;     // §5.5: pane composition changed → re-arm the hint
    updateActiveMapStats();          // active pane view may have changed → refresh 2D stats
    updateSpectrumTarget();   // Spectrum panel follows the active pane's product
    pushProductPaneBadges();         // (#4) tree pane-number badges follow the pane layout
    // The live spectrum's "pixel (x, y) · pinned" state, cleared by the qualifier
    // reset above. Nothing else rewrites it while the probe is frozen — no hover
    // comes — so pinning a spectrum used to blank the live pane's status.
    updateLiveSpectrumHeader();
    refreshExternalContours();       // (#584) added maps' contours follow what the panes show
    // The PV path follows its diagram: a pane that stops showing the diagram takes the path
    // with it, one that starts showing it brings it back (#1001).
    const bool pathWasShown = this->slicePvActor->GetVisibility();
    this->refreshPvOverlay();
    if (pathWasShown != bool(this->slicePvActor->GetVisibility()) && this->sliceWin)
        this->sliceWin->Render();
}

void vtkWindowCube::setupPaneChrome()
{
    if (!m_paneSplitter)
        return;
    const QLatin1StringView fgMuted(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView pri(VisivoTheme::kPrimary());

    buildPaneSlots();

    // Auto / Local / Remote segmented (spec #11a) — built once, re-hosted into the
    // View3D slot by refreshPaneChrome().
    m_renderModeSeg = new SegmentedToggle();
    m_renderModeSeg->addItem(u"Auto"_s, u"Choose local or remote rendering automatically."_s);
    m_renderModeSeg->addItem(u"Local"_s, u"Render on this machine."_s);
    m_renderModeSeg->addItem(u"Remote"_s, u"Render on the backend GPU and stream it."_s);
    const auto currentIdx = [this]() -> int {
        if (m_actionRenderLocal && m_actionRenderLocal->isChecked()) return 1;
        if (m_actionRenderRemote && m_actionRenderRemote->isChecked()) return 2;
        return 0;
    };
    m_renderModeSeg->setCurrentIndex(currentIdx());
    // In a narrow pane header it folds to a drop-down (PaneGrid) rather than cut "Remote".
    m_renderModeSlot = PaneGrid::foldable(m_renderModeSeg);
    QObject::connect(m_renderModeSeg, &SegmentedToggle::currentIndexChanged, this, [this](int i) {
        QAction *a = (i == 1) ? m_actionRenderLocal : (i == 2) ? m_actionRenderRemote
                                                               : m_actionRenderAuto;
        if (a && !a->isChecked())
            a->trigger();
    });
    {
        SegmentedToggle *seg = m_renderModeSeg;
        const auto syncIdx = [seg, currentIdx]() {
            QSignalBlocker b(seg);
            seg->setCurrentIndex(currentIdx());
        };
        for (QAction *a : { m_actionRenderAuto, m_actionRenderLocal, m_actionRenderRemote })
            if (a) QObject::connect(a, &QAction::toggled, seg, [syncIdx](bool) { syncIdx(); });
    }
    if (m_renderModeBadge) {   // retire the status-bar badge (superseded)
        this->statusBar()->removeWidget(m_renderModeBadge);
        m_renderModeBadge->hide();
    }

    // ── Centre toolbar (h30): 1/2/4 · 3D/2D · Linked · cursor readout ─────────
    // The strip itself is PaneToolbar, shared with the particle window.
    auto *toolbar = new PaneToolbar();
    m_paneToolbar = toolbar;
    m_paneCountToggle = toolbar->paneCountToggle();
    // The "2" glyph follows the width rule while 1 or 4 panes are shown (#991).
    toolbar->setStackedSource([this]() { return this->paneStacked(); });
    QObject::connect(toolbar, &PaneToolbar::paneCountRequested, this,
                     [this](int panes) { this->applyPaneLayout(panes); });
    // Second click on the "2" glyph flips the split direction (explicit override,
    // persisted). The heuristic is the default, not a cage (§3.1).
    QObject::connect(toolbar, &PaneToolbar::splitFlipRequested, this, [this]() {
        // Flip what is on screen: in Auto the width rule may have moved since it was applied.
        m_paneDirection = m_paneAppliedStacked ? PaneDirection::Cols : PaneDirection::Rows;
        applyPaneLayout(2);
    });
    // The same switch is in the View menu, added where that menu is regrouped (the regroup
    // rebuilds it from an explicit list, so an action inserted here would be dropped).

    // No 3D / 2D toggle here: the pane title's view dropdown and the Session Data rows
    // (3D Volume / 2D Slice) already pick the view, and the image window keeps this place
    // for its Mode strip.

    m_paneLinkedBtn = toolbar->linkedButton();
    // The same words as Tools > Link Views: they are one state (issue #753).
    m_paneLinkedBtn->setToolTip(
            u"Link Views: synchronise camera, velocity channel and colour map across the cube "
            u"windows in the group. Turning it on brings the other open cube windows in; "
            u"turning it off leaves the group. Same as Tools > Views > Link Views."_s);
    QObject::connect(m_paneLinkedBtn, &QToolButton::toggled, this,
                     [this](bool on) { this->setLinkViews(on); });
    // §5.5: "channel · LUT" is REAL state now — two per-facet toggles. Each gates one
    // propagation kind; both grey out (disabled) when the Linked master is off, so the
    // control reads its own state instead of being a decorative caption.
    // STEP6-P5: a "camera" facet — camera sync used to be always-on when Linked; now it's a
    // toggle (gates BOTH 2D-pane and 3D camera, intra- and cross-window).
    m_linkCameraChip = toolbar->addChip(
            { u"camera"_s, u"Linked: sync pan / zoom / rotation across panes and windows"_s, true,
              [this](bool on) {
                  m_linkCamera = on;
                  if (!on) {
                      // The crosshair this window received, and the one it drew in its peers:
                      // neither follows any more.
                      this->hideLinkedCursor();
                      for (const auto &img : vtkWindowImage::linkedPeers())
                          if (img)
                              img->hideLinkedCursor();
                      for (const auto &peer : vtkWindowCube::linkedPeers())
                          if (peer && peer != this)
                              peer->hideLinkedCursor();
                  }
                  if (!on)
                      m_linked2DValid = false;   // STEP6-P2: drop the shared 2-D camera so re-enabling
                                                  // camera sync doesn't snap panes back to a stale zoom
              } });
    m_linkChannelChip = toolbar->addChip(
            { u"channel"_s, u"Linked: sync the channel / slice index across panes"_s, true,
              [this](bool on) { m_linkChannel = on; } });
    m_linkLutChip = toolbar->addChip(
            { u"LUT"_s, u"Linked: propagate colour map / range to panes on the same product"_s, true,
              [this](bool on) { m_linkLut = on; } });
    m_linkRenderChip = toolbar->addChip(
            { u"render"_s,
              u"Linked: sync the 3-D representation (Volume ↔ Isosurface) across windows"_s, true,
              [this](bool on) { m_linkRender = on; } });
    m_linkBlendChip = toolbar->addChip(
            { u"blend"_s, u"Linked: sync the volume blend mode (Composite / MIP / MinIP)"_s, true,
              [this](bool on) { m_linkBlend = on; } });
    refreshLinkedFacetChips();

    if (this->hoverReadoutLabel) {
        this->statusBar()->removeWidget(this->hoverReadoutLabel);
        toolbar->setReadoutWidget(this->hoverReadoutLabel);
    }

    // ── Central column: [toolbar] above [pane splitter] ──────────────────────
    auto *centralLayout = qobject_cast<QHBoxLayout *>(ui->centralwidget->layout());
    if (centralLayout)
        centralLayout->removeWidget(m_paneSplitter);
    auto *centreCol = new QWidget(ui->centralwidget);
    auto *cv = new QVBoxLayout(centreCol);
    cv->setContentsMargins(0, 0, 0, 0);
    cv->setSpacing(8);
    cv->addWidget(toolbar);
    // The pane splitter and, under it, the spectrum row (#843): a vertical splitter so the row's
    // height is the user's, and opening or closing it never touches the panes' own splitters.
    auto *gridSplitter = new QSplitter(Qt::Vertical, centreCol);
    gridSplitter->setObjectName(u"gridSplitter"_s);
    gridSplitter->setChildrenCollapsible(false);
    gridSplitter->addWidget(m_paneSplitter);
    gridSplitter->setStretchFactor(0, 1);
    this->buildSpectrumRow(gridSplitter);
    // …and under both, the row of results (#948): tabs of the tools' numbers, hidden until one opens.
    auto *resultSplitter = new QSplitter(Qt::Vertical, centreCol);
    resultSplitter->setObjectName(u"resultSplitter"_s);
    resultSplitter->setChildrenCollapsible(false);
    resultSplitter->addWidget(gridSplitter);
    resultSplitter->setStretchFactor(0, 1);
    this->buildResultRow(resultSplitter);
    cv->addWidget(resultSplitter, 1);
    if (centralLayout)
        centralLayout->addWidget(centreCol);

    // Spec §3.1 opens at 1 pane (3D). restoreLayoutSettings() may override.
    m_slots[0].view = { ViewId::View3D, {} };
    m_activePane = 0;
    // The default layout is not saved: it would replace the saved one before it is read.
    m_restoringLayout = true;
    applyPaneLayout(1);
    m_restoringLayout = false;
    restoreLayoutSettings();
}

vtkWindowCube::MapStats vtkWindowCube::computeMapStats(vtkImageData *img)
{
    MapStats s;
    vtkDataArray *sc = (img && img->GetPointData()) ? img->GetPointData()->GetScalars() : nullptr;
    if (!sc)
        return s;   // valid = false
    const vtkIdType n = sc->GetNumberOfTuples();
    std::vector<double> vals;
    vals.reserve(static_cast<size_t>(n));
    double vmin = std::numeric_limits<double>::infinity();
    double vmax = -std::numeric_limits<double>::infinity();
    double sum = 0., sumsq = 0.;
    for (vtkIdType i = 0; i < n; ++i) {
        const double v = sc->GetComponent(i, 0);
        if (!std::isfinite(v))
            continue;   // NaN / masked pixels are ABSENT, not zero
        vals.push_back(v);
        vmin = std::min(vmin, v);
        vmax = std::max(vmax, v);
        sum += v;
        sumsq += v * v;
    }
    s.count = static_cast<long>(vals.size());
    if (vals.empty()) {
        // No finite pixels → summary stats UNDEFINED (rendered "-"), not a misleading 0.
        const double nan = std::numeric_limits<double>::quiet_NaN();
        s.min = s.max = s.mean = s.median = s.std = s.rms = nan;
        return s;   // valid = false, count = 0, sum = 0
    }
    s.valid = true;
    const double mean = sum / static_cast<double>(vals.size());
    s.min = vmin;
    s.max = vmax;
    s.mean = mean;
    s.sum = sum;
    s.rms = std::sqrt(sumsq / static_cast<double>(vals.size()));   // sqrt(E[x²]) — no cancellation
    // Population std from a SECOND pass over the deviations (stable for large-offset values).
    double ss = 0.;
    for (double v : vals) {
        const double d = v - mean;
        ss += d * d;
    }
    s.std = std::sqrt(ss / static_cast<double>(vals.size()));
    const size_t mid = vals.size() / 2;
    std::nth_element(vals.begin(), vals.begin() + mid, vals.end());
    double median = vals[mid];
    if ((vals.size() & 1u) == 0)   // even count → mean of the two central values
        median = 0.5 * (median + *std::max_element(vals.begin(), vals.begin() + mid));
    s.median = median;
    return s;
}

void vtkWindowCube::ensureMomentStats(Product2D &p)
{
    if (p.statsComputed || !p.imageData)
        return;
    p.statsComputed = true;   // compute once; imageData is immutable per product version
    p.stats = computeMapStats(p.imageData);
}

void vtkWindowCube::updateSliceStatsCaption()
{
    // Statistics of a strided channel come from its samples (issue #381): say so beside them.
    auto *caption = this->findChild<QLabel *>(u"labelImgStatsCaption"_s);
    if (!caption)
        return;
    const bool sampled = this->viewingSlice() && this->m_sliceBackdropProductId.isEmpty()
            && this->m_displayedSliceGrid[2] > 1;
    caption->setText(sampled ? u"2D image · sampled every %1 px"_s.arg(this->m_displayedSliceGrid[2])
                             : u"2D image"_s);
}

void vtkWindowCube::updateActiveMapStats()
{
    if (!m_activeMapStatsSection)
        return;
    // Rebuild the block each time the active pane's 2-D data changes.
    if (QLayout *lay = m_activeMapStatsSection->layout())
        while (QLayoutItem *it = lay->takeAt(0)) {
            if (QWidget *w = it->widget()) {
                w->hide();
                w->deleteLater();
            }
            delete it;
        }

    // The block follows the ACTIVE pane and shows ONLY when that pane HAS a 2-D map: a Moment
    // shows its cached whole-map stats; the 2D Slice shows the live slice's stats. A 3D /
    // Spectrum / empty pane has no 2-D map → the block hides (truly pane-aware, per (a)/Q3).
    QString label, unit;
    MapStats stats;
    bool have = false;
    const ViewId kind =
            (m_activePane >= 0 && m_activePane < 4) ? m_slots[m_activePane].view.kind : ViewId::None;
    if (kind == ViewId::Product) {
        auto found = m_products2d.find(m_slots[m_activePane].view.productId);
        if (found != m_products2d.end() && found->imageData) {
            ensureMomentStats(*found);
            stats = found->stats;
            unit = found->unit;
            label = found->label.toUpper();
            have = true;
        }
    } else if (kind == ViewId::Slice2D) {
        vtkImageData *sliceImg =
                this->remoteSliceDisplaySource
                        ? vtkImageData::SafeDownCast(
                                  this->remoteSliceDisplaySource->GetOutputDataObject(0))
                        : nullptr;
        if (sliceImg) {
            stats = computeMapStats(sliceImg);   // recomputed per scrub only while Slice is active
            label = u"2D SLICE"_s;
            if (this->m_sliceBackdropProductId.isEmpty() && this->m_displayedSliceGrid[2] > 1)
                label += u" · SAMPLED EVERY %1 PX"_s.arg(this->m_displayedSliceGrid[2]);
            have = true;   // slice brightness unit not tracked here → left blank
        }
    }
    if (!have) {
        m_activeMapStatsSection->setVisible(false);
        return;
    }

    auto *lay = qobject_cast<QVBoxLayout *>(m_activeMapStatsSection->layout());
    const QString unitSuffix = unit.isEmpty() ? QString() : (u" "_s + unit);
    // Gate on stats.valid so a map with no finite pixels (or no scalar array) renders "-",
    // never a misleading 0 <unit>.
    const bool ok = stats.valid;
    auto num = [&](double v) {
        return (ok && std::isfinite(v)) ? (QString::number(v, 'g', 6) + unitSuffix) : u"-"_s;
    };

    // Sub-caption = the pane name (this IS the "2D image" block, now pane-aware).
    auto *cap = new QLabel(label, m_activeMapStatsSection);
    cap->setStyleSheet(QStringLiteral("QLabel{color:%1; font-family:'Lato'; font-size:10px;"
                                      "font-weight:600; padding:6px 0 1px 0;}")
                               .arg(QLatin1StringView(VisivoTheme::kSecondary())));
    lay->addWidget(cap);

    // The Inspector's own row, so these line up with every other row of the tab.
    auto addRow = [&](const QString &key, const QString &value) {
        lay->addWidget(visivo::dock::makeKeyValueRow(key, value, m_activeMapStatsSection));
    };
    addRow(u"Pixels"_s, QString::number(stats.count));
    addRow(u"Min"_s, num(stats.min));
    addRow(u"Max"_s, num(stats.max));
    addRow(u"Mean"_s, num(stats.mean));
    addRow(u"Median"_s, num(stats.median));
    addRow(u"Std"_s, num(stats.std));
    addRow(u"RMS"_s, num(stats.rms));
    addRow(u"Sum"_s, num(stats.sum));
    m_activeMapStatsSection->setVisible(true);
}

void vtkWindowCube::setupInspector()
{
    if (!this->m_workspaceChrome)
        return;
    InspectorPanel *panel = this->m_workspaceChrome->installInspectorDock();
    if (!panel)
        return;

    // R-22: add the scientific-copilot tab, wired to this window's backend
    // endpoint + dataset. Only meaningful for a remote (server-backed) dataset.
    if (!this->remoteBackendUrl.isEmpty()) {
        AssistantPanel *copilot = this->m_workspaceChrome->installCopilot(
                this->remoteBackendUrl, this->remoteBackendToken, this->remoteDatasetId);
        if (copilot) {
            // Phase 2: register this cube with the session-level router so the
            // copilot can target it by dataset id even from another view's panel.
            CopilotActionRouter::instance()->registerTarget(
                    this->remoteDatasetId, this,
                    [this](const QList<QJsonObject> &acts) { this->applyCopilotActions(acts); },
                    [this]() { this->undoCopilotActions(); });
            copilot->setSuggestions({
                    u"What are the statistics of this cube?"_s,
                    u"What's the noise level and a good threshold?"_s,
                    u"Compute and show the moment-0 map"_s,
                    u"Find the sources"_s });
        }
    }

    // Collapsing/expanding a dock resizes the panes; the gutter fit is size-driven
    // and the QEvent::Resize filter is not reliable when both docks change in the
    // same event-loop turn (§4.1.2).
    connect(this->m_workspaceChrome, &WorkspaceChrome::dockCollapseChanged, this,
            [this]() { QTimer::singleShot(0, this, [this]() { this->layout2dPane(); }); });

    // ── Properties — captioned KV sections (spec #11a: never needs a scrollbar)
    // identity · DATASET · STATISTICS (2D image + 3D cube) · WCS. Rendering
    // controls live in the LEFT dock, not here. The statistics values are the
    // live stat widgets re-hosted from the (parked) info page, so they stay in
    // sync with updateInfoStats().
    panel->clearProperties();
    panel->addPropertyRow(u"Dataset"_s, visivo::datasetDisplayName(this->filepath));
    panel->addPropertyRow(u"Type"_s, QStringLiteral("CUBE · %1×%2×%3")
                                             .arg(this->remoteDatasetWidth)
                                             .arg(this->remoteDatasetHeight)
                                             .arg(this->remoteDatasetDepth));

    panel->addPropertyCaption(u"DATASET"_s);
    {   // Path elided on the LEFT so the filename + extension always show.
        // A received copy says what it is first: the row elides it in the
        // middle, the whole text in the tooltip.
        const QString elided = visivo::isReceivedCopy(this->filepath)
                ? visivo::datasetPathLabel(this->filepath)
                : QFontMetrics(QApplication::font())
                          .elidedText(this->filepath, Qt::ElideLeft, 180);
        panel->addPropertyRow(u"Path"_s, elided);
    }
    panel->addPropertyRow(u"Session"_s, this->remoteSessionId);
    panel->addPropertyRow(u"Backend"_s, this->remoteBackendUrl);
    panel->addPropertyRow(u"Sanity"_s, this->remoteWcsStatus.isEmpty() ? u"-"_s
                                                                       : this->remoteWcsStatus);
    m_unitControl = new DatasetUnitControl();
    m_unitControl->setDataset(this->remoteBackendUrl, this->remoteBackendToken,
                              this->remoteDatasetId);
    m_unitValueLabel = m_unitControl->label();
    panel->addPropertyRow(u"Unit"_s, m_unitControl.data());
    connect(m_unitControl, &DatasetUnitControl::unitChanged, this,
            [this](const QString &unit, const QString &note, const QString &source) {
                m_intensityUnitSource = source;
                // A display scale (mJy for Jy...) belongs to the unit it was made
                // for: back to the unit as it is, the colour range and the
                // thresholds keeping their physical values.
                if (m_brightness && m_brightness->scale() != 1.0) {
                    const double oldScale = m_brightness->reset();
                    this->setIntensityUnit(unit, note);
                    this->reloadForBrightnessUnit(1.0 / oldScale);
                } else {
                    this->setIntensityUnit(unit, note);
                }
            });
    m_beamControl = new DatasetBeamControl();
    m_beamControl->setDataset(this->remoteBackendUrl, this->remoteBackendToken,
                              this->remoteDatasetId);
    panel->addPropertyRow(u"Beam"_s, m_beamControl.data());
    connect(m_beamControl, &DatasetBeamControl::beamChanged, this,
            [this](double majorDeg, double minorDeg, double paDeg, const QString &source) {
                m_beamSource = source;
                this->setBeamInfo(majorDeg, minorDeg, paDeg);
            });
    this->refreshUnitAndBeamRows();

    // Flatten a re-hosted stat widget so it reads as a value, not an input box.
    const QString statCss = visivo::dock::flatValueCss();
    auto statVal = [&](QWidget *w) { if (w) w->setStyleSheet(statCss); return w; };

    panel->addPropertyCaption(u"STATISTICS"_s);
    // (a) ONE authoritative 2-D block that FOLLOWS the active pane (labelled by the pane:
    // "2D SLICE" / "MOMENT 0") with the full stat set — replaces the old static "2D image"
    // rows (which showed the last-computed image, not the active pane) and the separate
    // per-moment block (which duplicated the same numbers). Computed from the active pane's
    // own pixels; the 3-D cube stats below stay live.
    m_activeMapStatsSection = new QWidget();
    auto *statsLay = new QVBoxLayout(m_activeMapStatsSection);
    statsLay->setContentsMargins(0, 0, 0, 0);
    statsLay->setSpacing(0);
    panel->addPropertiesSection(m_activeMapStatsSection);
    updateActiveMapStats();

    panel->addPropertyCaption(u"3D cube"_s, /*sub=*/true);
    panel->addPropertyRow(u"Min"_s,  statVal(ui->lineCubeMin));
    panel->addPropertyRow(u"Max"_s,  statVal(ui->lineCubeMax));
    panel->addPropertyRow(u"Mean"_s, statVal(ui->lineCubeMean));
    // The full 8-row set (Median/Std/Sum added below) is filled from the backend's out-of-core
    // full-res scan — the ui->lineCube* fields show the fast local preview until it lands.
    auto *cubeMedian = new QLabel(u"-"_s);
    auto *cubeStd    = new QLabel(u"-"_s);
    auto *cubeSum    = new QLabel(u"-"_s);
    m_cubeStatMedian = cubeMedian;
    m_cubeStatStd    = cubeStd;
    m_cubeStatSum    = cubeSum;
    panel->addPropertyRow(u"Median"_s, statVal(cubeMedian));
    panel->addPropertyRow(u"Std"_s,    statVal(cubeStd));
    panel->addPropertyRow(u"RMS"_s,    statVal(ui->lineCubeRms));
    panel->addPropertyRow(u"Sum"_s,    statVal(cubeSum));
    this->fetchCubeStatsAsync();   // full-res stats overwrite the 4 preview rows + fill the rest

    panel->addPropertyCaption(u"WCS"_s);
    panel->addPropertyRow(u"Status"_s, this->remoteWcsStatus.isEmpty() ? u"-"_s
                                                                      : this->remoteWcsStatus);
    // Held as a widget: the frame is known only once setSkyFrame() has run (after this
    // page is built) and changes with the Frame menu (issue #751).
    m_wcsFrameValue = new QLabel();
    InspectorPanel::applyValueStyle(m_wcsFrameValue, this->currentWcsFrameLabel());
    panel->addPropertyRow(u"Frame"_s, m_wcsFrameValue.data());
    panel->addPropertyRow(u"Spectral axis"_s, this->spectralAxisTitle());
    // Design #1d: the view/rendering controls (3D + 2D settings) live in the LEFT
    // column's LAYERS block, NOT in the Inspector — that keeps Properties compact
    // and fills the otherwise-empty Session Data column. Only info/stats stays in
    // Properties.
    // Left dock: the FLAT rebuilt controls (DISPLAY—3D / LAYERS / simulation sections /
    // SLICE ANIMATION), re-hosting the wired widgets out of the assembler's cards.
    // The old card pages (m_inspectorPage3d/2d/Info) stay parked in the hidden
    // holder — their remaining widgets are used later (2D pane header, stats KV).
    this->m_workspaceChrome->addSessionLayers(this->buildFlatLeftDockControls());

    // Step-0 instrumentation: report (post-layout) whether Properties fits
    // without scrolling, naming the measured widget.
    panel->logPropertiesFit();
    // Re-home the kept-alive Tools page as a HIDDEN child of the inspector (not a
    // free child of the QMainWindow, where it painted at (0,0) over the left dock).
    if (this->m_orphanToolsPage) {
        this->m_orphanToolsPage->setParent(panel);
        this->m_orphanToolsPage->hide();
    }
    // Same for the contour settings, which the Parameters tab mounts while the
    // contour tool is on (setContoursToolOn).
    if (this->m_contourBlock) {
        this->m_contourBlock->setParent(panel);
        this->m_contourBlock->hide();
    }

    // View → "Inspector Panel" expands/collapses the dock (never setVisible, which
    // would hide the rail to 0 px and bypass the collapse state — §4.1).
    if (this->actionShowSessionPanel) {
        QObject::connect(this->actionShowSessionPanel, &QAction::toggled, this,
                         [this](bool checked) {
                             if (this->m_workspaceChrome)
                                 this->m_workspaceChrome->setSessionCollapsed(!checked);
                         });
    }
    if (this->actionShowControlsSidebar) {
        QObject::connect(this->actionShowControlsSidebar, &QAction::toggled, this,
                         [this](bool checked) {
                             if (this->m_workspaceChrome)
                                 this->m_workspaceChrome->setInspectorCollapsed(!checked);
                         });
        QObject::connect(this->m_workspaceChrome, &WorkspaceChrome::dockCollapseChanged, this,
                         [this]() {
                             if (!this->m_workspaceChrome)
                                 return;
                             if (this->actionShowSessionPanel) {
                                 QSignalBlocker bs(this->actionShowSessionPanel);
                                 this->actionShowSessionPanel->setChecked(
                                         !this->m_workspaceChrome->sessionCollapsed());
                             }
                             QSignalBlocker b(this->actionShowControlsSidebar);
                             this->actionShowControlsSidebar->setChecked(
                                     !this->m_workspaceChrome->inspectorCollapsed());
                         });
        // Seed the checkstate from the (already-applied) collapsed default.
        if (this->actionShowSessionPanel) {
            QSignalBlocker bs(this->actionShowSessionPanel);
            this->actionShowSessionPanel->setChecked(
                    !this->m_workspaceChrome->sessionCollapsed());
        }
        QSignalBlocker b(this->actionShowControlsSidebar);
        this->actionShowControlsSidebar->setChecked(
                !this->m_workspaceChrome->inspectorCollapsed());
    }

    // ── Analysis (tools trigger the existing dialog QActions) ─────────────────
    const auto add = [panel](const QString &grp, const QString &label, QAction *a) {
        if (a) panel->addTool(grp, label, a);
    };
    // Every tool, from the one table. This used to be eleven entries chosen by
    // hand out of thirty-one, so two thirds of the window's tools existed only
    // in the menu.
    for (const CubeTool &t : cubeTools())
        add(t.group, t.action->text().remove(u'&'), t.action);

    // And the menu itself, regrouped from the same table.
    regroupToolsMenu();
    // The new submenus start visible: hide those left empty for this data.
    applyMomentToolGate();
    this->setupLutPanel();   // before the View menu is grouped: it holds its toggle
    regroupViewMenu();
    // Once, now that the panes exist and the action does too. Without this the
    // unified export keeps its placeholder label — and its default ENABLED
    // state — until the first pane change, so a window opened and left alone
    // offers "Export Selected View…" that does not say what it would write.
    updateExportSelectedAction();

    // Armed-pane border: every interaction tool listens to ONE view, and the
    // amber frame says which. Wired here, once, for all of them — by this point
    // every action exists — rather than in each toggle handler (three of which
    // have early-return branches that would silently skip it).
    for (QAction *a : m_pointerGroup ? m_pointerGroup->actions() : QList<QAction *>()) {
        if (a)
            QObject::connect(a, &QAction::toggled, this, [this]() {
                this->refreshPaneActiveStyles();   // amber armed border + Esc availability
                // …and re-gate: disarming a tool can change what may arm next. A
                // tool armed before a pane was maximized keeps its enabled state
                // while it runs (see keepArmedSlice / keepArmed3d), so once it is
                // switched off the gate has to run again or the action stays
                // enabled and can re-arm against the still-hidden view.
                // Re-entrant calls from the gate's own un-arming are suppressed by
                // m_inToolGate, and the outer pass finishes the job.
                this->applyMomentToolGate();
            });
    }

    // (Pane-layout 1/2/4 + Linked now live in the centre toolbar — setupPaneChrome.)
    // Wire the toolbar Linked chip ↔ m_actLinkViews now that the action exists.
    if (this->m_paneLinkedBtn && this->m_actLinkViews) {
        {
            QSignalBlocker b(this->m_paneLinkedBtn);
            this->m_paneLinkedBtn->setChecked(this->m_actLinkViews->isChecked());
        }
        QObject::connect(this->m_actLinkViews, &QAction::toggled, this->m_paneLinkedBtn,
                         [btn = this->m_paneLinkedBtn](bool on) {
                             if (!btn) return;
                             QSignalBlocker b(btn);
                             btn->setChecked(on);
                         });
    }

    // Belt-and-suspenders: park any stray direct-child widget of the window that
    // is not the central widget / a dock / a toolbar / the menu or status bar —
    // such a widget paints at (0,0) over the docks. Reparent it into the hidden
    // holder so it can never paint. (See vtkWindowCube_Setup.cpp bug-class note.)
    this->parkOrphanDirectChildren();
}

void vtkWindowCube::updateSpectrumTarget()
{
    // The plot the window's spectrum tools act on (the line fit, the LTE fit): the spectrum the
    // user is working on, which is the SELECTED pane, or, while a probe tool runs, the live
    // preview that tool is driving. Selection alone lost the target on a click in the 3-D view
    // while the tool was still running; "any spectrum on screen" is wrong the other way, since
    // with the tool closed nothing was pointed at. No spectrum selected and no tool running:
    // no target.
    auto spectrumSlot = [this]() {
        auto isSpectrum = [this](int i) {
            return m_slots[i].view.kind == ViewId::Product
                    && m_products1d.contains(m_slots[i].view.productId) && m_paneSpectra[i]
                    && m_slots[i].frame && m_slots[i].frame->isVisible();
        };
        if (m_activePane >= 0 && m_activePane < 4 && isSpectrum(m_activePane))
            return m_activePane;
        if (!m_spectrumLiveId.isEmpty())   // a probe tool is armed and drawing
            for (int i = 0; i < 4; ++i)
                if (isSpectrum(i) && m_slots[i].view.productId == m_spectrumLiveId)
                    return i;
        // …and so is the selected region's live spectrum, which would otherwise need a click
        // on the plot first.
        if (!m_regionLiveId.isEmpty())
            for (int i = 0; i < 4; ++i)
                if (isSpectrum(i) && m_slots[i].view.productId == m_regionLiveId)
                    return i;
        return -1;
    };
    // The spectrum row (#843) comes first when it is the selected pane, and after the panes when a
    // tool's live spectrum is drawn in it (the slice is the active pane while that tool runs).
    QString pid;
    ProfileWidget *sp = m_rowSelected ? this->rowInspectorTarget(&pid, /*selected=*/true) : nullptr;
    if (!sp) {
        const int slot = spectrumSlot();
        if (slot >= 0) {
            sp = m_paneSpectra[slot];
            pid = m_slots[slot].view.productId;
        }
    }
    if (!sp)
        sp = this->rowInspectorTarget(&pid, /*selected=*/false);
    m_spectrumTarget = sp;
    if (m_actLineFit && m_actLineFit->isChecked())
        this->refreshLineFitTarget();   // …or has nothing to fit now, when there is no plot
    this->syncRowChrome();   // the row header's buttons follow the plot and the tools
}

void vtkWindowCube::refreshCubeStatRows()
{
    // The rows describe the whole cube: the backend's scan once it landed,
    // the loaded grid's own numbers before (CubeStatRows.h, #150).
    // Append the brightness unit (BUNIT, e.g. "Jy/beam") so the 3D-cube stats
    // read with units like the 2D-image block, instead of bare numbers.
    const QString bu = this->m_brightnessUnit.isEmpty() ? QString()
                                                        : (u" "_s + this->m_brightnessUnit);
    const auto fmt = [&bu](double v) { return CubeStats::fmtStat(v) + bu; };
    std::optional<std::array<double, 4>> full;
    if (m_fullCubeStats)
        full = std::array<double, 4>{ m_fullCubeStats->min, m_fullCubeStats->max,
                                      m_fullCubeStats->mean, m_fullCubeStats->rms };
    const visivo::CubeStatTexts t =
            visivo::cubeStatTexts(full, m_cubeGridStats, m_cubeStatsFailed, fmt);
    const std::pair<QLineEdit *, const QString *> rows[] = {
        { ui->lineCubeMin, &t.min }, { ui->lineCubeMax, &t.max },
        { ui->lineCubeMean, &t.mean }, { ui->lineCubeRms, &t.rms } };
    for (const auto &[row, text] : rows) {
        if (!row)
            continue;
        row->setText(*text);
        row->setToolTip(*text == u"-"_s ? t.toolTip : QString());
    }
    if (!m_fullCubeStats)
        return;
    const BackendCubeStatsResult &s = *m_fullCubeStats;
    if (m_cubeStatMedian)
        m_cubeStatMedian->setText(fmt(s.median) + (s.medianExact ? QString() : u"  (approx)"_s));
    if (m_cubeStatStd)
        m_cubeStatStd->setText(fmt(s.std));
    if (m_cubeStatSum)
        m_cubeStatSum->setText(fmt(s.sum));
}

void vtkWindowCube::fetchCubeStatsAsync()
{
    // Ask the backend for FULL-resolution whole-cube stats (out-of-core) and overwrite the
    // local decimated-preview rows when they land + fill Median/Std/Sum. Once per window; a
    // local-only cube (no backend dataset) keeps the client-computed preview stats.
    if (m_cubeStatsRequested || this->remoteDatasetId.isEmpty()
        || this->remoteBackendUrl.isEmpty())
        return;
    m_cubeStatsRequested = true;
    const int generation = ++m_cubeStatsGeneration;
    const QString url = this->remoteBackendUrl;
    const QString token = this->remoteBackendToken;
    const QString session = this->remoteSessionId;
    const QString datasetId = this->remoteDatasetId;
    auto *watcher = new QFutureWatcher<BackendCubeStatsResult>(this);
    QObject::connect(watcher, &QFutureWatcher<BackendCubeStatsResult>::finished, this,
                     [this, watcher, generation]() {
                         const BackendCubeStatsResult s = watcher->result();
                         watcher->deleteLater();
                         if (generation != m_cubeStatsGeneration)
                             return;   // asked before a unit switch: a newer one is on its way
                         if (!s.valid) {
                             // Keep what the loaded grid measured; rows it
                             // cannot fill read "-" with the reason.
                             m_cubeStatsFailed = true;
                             this->refreshCubeStatRows();
                             this->refreshVolumeEditorsForBackend(/*rebuildColours=*/false);
                             return;
                         }
                         m_fullCubeStats = s;
                         this->refreshCubeStatRows();
                         // The volume editor of a view drawn only on the backend plots
                         // these counts: it was waiting for them.
                         this->refreshVolumeEditorsForBackend(/*rebuildColours=*/false);
                     });
    watcher->setFuture(QtConcurrent::run([url, token, session, datasetId]() {
        BackendClient c(url, token);
        c.setSessionId(session);
        return c.fetchCubeStats(datasetId);
    }));
}

void vtkWindowCube::parkOrphanDirectChildren()
{
    if (!this->m_hiddenPageHolder)
        return;
    const auto children = this->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
    for (QWidget *w : children) {
        if (w == this->centralWidget() || w == this->m_hiddenPageHolder
            || w == this->menuBar() || w == this->statusBar()
            || qobject_cast<QDockWidget *>(w) || qobject_cast<QToolBar *>(w)
            || w->isWindow())
            continue;
        qWarning().noquote() << QStringLiteral("[workspace] parking orphan direct child: %1 (%2) %3")
                                        .arg(w->objectName(),
                                             QString::fromLatin1(w->metaObject()->className()),
                                             QString::number(w->isVisible()));
        w->setParent(this->m_hiddenPageHolder);
        w->hide();
    }
}

bool vtkWindowCube::paneDetached(int slot) const
{
    return m_paneGrid && m_paneGrid->isDetached(slot);
}

void vtkWindowCube::refitDetachablePane(int slot)
{
    // Post-reparent (detach/bring-back) render + refit, per view kind — a top-level reparent
    // is an OpenGL-context-sensitive path, so force the paint for every kind, not just the
    // per-slot Pane2DView.
    if (slot < 0 || slot > 3)
        return;
    const ViewId k = m_slots[slot].view.kind;
    if (k == ViewId::Product && m_paneViews[slot])
        m_paneViews[slot]->fit(true);
    else if (k == ViewId::Slice2D) {
        layout2dPaneFor(/*slice=*/true, /*force=*/true);
        if (this->sliceWin)
            this->sliceWin->Render();
    } else if (k == ViewId::View3D && ui->vtkCube && ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

void vtkWindowCube::detachPane(int slot)
{
    if (!m_paneGrid || m_maximizedPane >= 0)
        return;   // maximize + detach don't compose — ignore while maximized
    m_paneGrid->detach(slot);   // PaneGrid::paneDetached then makes it the active pane
}

void vtkWindowCube::bringBackPane(int slot)
{
    if (m_paneGrid)
        m_paneGrid->dock(slot);
}

void vtkWindowCube::maximizePane(int slot)
{
    if (slot < 0 || slot > 3 || !m_slots[slot].frame || !m_leftColumn || !m_rightColumn)
        return;
    if (m_maximizedPane >= 0)
        return;   // already maximized — the ⤡ restores instead
    m_preMaxPaneCount = m_paneCount;
    m_preMaxActive = m_activePane;
    m_maximizedPane = slot;
    m_activePane = slot;
    m_rowSelected = false;   // a pane filling the workspace is the one in focus

    m_paneGrid->showOnly(slot);   // pure visibility toggle: no view is parked or re-rendered
    // One pane is on screen: the toggle reads 1 until the layout is restored or chosen (#993).
    if (m_paneToolbar)
        m_paneToolbar->setMaximised(paneStacked());
    if (m_escRestoreShortcut)
        m_escRestoreShortcut->setEnabled(true);
    refreshPaneChrome();
    const ViewId k = m_slots[slot].view.kind;
    if (k == ViewId::Slice2D)
        layout2dPaneFor(/*slice=*/true, /*force=*/true);
    else if (k == ViewId::Product)
        layout2dPaneFor(/*slice=*/false, /*force=*/true);
}

void vtkWindowCube::restorePaneMaximize()
{
    if (m_maximizedPane < 0)
        return;
    const int wasActive = m_preMaxActive;
    m_paneGrid->resetMaximiseButtons();     // every ⤢ glyph (only one was ⤡)
    m_maximizedPane = -1;
    m_activePane = wasActive;
    m_rowSelected = false;
    if (m_escRestoreShortcut)
        m_escRestoreShortcut->setEnabled(anyTool2dArmed() || anyTool3dArmed() || lassoSuspended());
    applyPaneLayout(m_preMaxPaneCount);     // re-applies frame/column visibility + fits
}

void vtkWindowCube::applyPaneLayout(int panes)
{
    if (!m_leftColumn || !m_rightColumn)
        return;
    // A layout change re-negotiates the grid; a detached pane's placeholder can't survive
    // that, so re-dock any detached panes first (they return to their slots, then the new
    // layout applies).
    for (int i = 0; i < 4; ++i)
        if (paneDetached(i))
            bringBackPane(i);
    // Any explicit layout change (1/2/4 toggle, restore) leaves maximize mode; clear
    // the flag + glyphs so the ⤢ buttons are consistent with the arrangement below.
    if (m_maximizedPane >= 0) {
        m_maximizedPane = -1;
        m_paneGrid->resetMaximiseButtons();
        if (m_escRestoreShortcut)
            m_escRestoreShortcut->setEnabled(false);
    }
    if (m_paneGrid->rowMaximised())
        this->setSpectrumRowMaximised(false);   // a layout change gives the grid back
    panes = visivo::panes::normalisedCount(panes);

    // 4 → 1 survivor rule (spec §3.4): the ACTIVE pane's view moves into slot 0
    // (swap, so slot 0's old view is kept for when panes grow again — no data lost).
    if (panes == 1 && m_paneCount > 1) {
        m_survivorSwap = {};
        if (m_activePane != 0) {
            m_survivorSwap = { m_activePane, m_slots[m_activePane].view, m_slots[0].view };
            std::swap(m_slots[0].view, m_slots[m_activePane].view);
            swapPaneFields(0, m_activePane);
        }
    }
    // 1 → more: the swap above is undone when nothing changed in the two slots meanwhile, so
    // 4 → 1 → 4 gives every view its own pane back (the survivor stays the active one).
    if (panes > 1 && m_paneCount == 1 && m_survivorSwap.slot > 0
        && m_slots[0].view == m_survivorSwap.survivor && m_slots[m_survivorSwap.slot].view == m_survivorSwap.formerFirst) {
        std::swap(m_slots[0].view, m_slots[m_survivorSwap.slot].view);
        swapPaneFields(0, m_survivorSwap.slot);
        m_activePane = m_survivorSwap.slot;
        m_rowSelected = false;
    }
    if (panes > 1)
        m_survivorSwap = {};

    m_paneCount = panes;
    if (panes == 1) {
        m_activePane = 0;
        m_rowSelected = false;
    }

    // 2-pane direction: explicit override or width-derived (paneStacked()).
    const bool stacked = (panes == 2 && paneStacked());
    m_paneAppliedStacked = stacked;
    const std::array<bool, 4> vis = visivo::panes::visibleSlots(panes, stacked);
    assignViews(vis);   // fill + mount the visible slots (handles stacked {0,2})

    for (int i = 0; i < 4; ++i)
        if (!vis[i] && !m_slots[i].view.isNone())
            parkView(i);                       // re-parent off-screen views, keep their state
    m_paneGrid->applyVisibility(vis);
    if (!vis[m_activePane])
        setActivePane(firstVisibleSlot());

    // Start every multi-pane split at EQUAL sizes so the grid opens symmetric (the user
    // can drag the dividers from there). Skipped during a saved-layout restore — the
    // stored splitter state is re-applied right after applyPaneLayout() returns. Equal
    // ratio values suffice; QSplitter scales them to the real pixel extent (user request).
    if (!m_restoringLayout)
        m_paneGrid->equaliseSplits(panes, stacked);

    if (m_pick3d2d) {
        m_pick3d2d->setVisible(panes == 1);
        if (panes == 1) {
            QSignalBlocker b(m_pick3d2d);
            // Any non-3D view (Slice2D / Moment0 / Spectrum) reads as "2D" on the
            // coarse toggle — matches syncPick3d2d() so the dropdown can't desync it.
            m_pick3d2d->setCurrentIndex(m_slots[0].view.kind == ViewId::View3D ? 0 : 1);
        }
    }
    // The master "Linked" button + facet chips' enabled state (pane- AND
    // cross-window-aware) is set centrally in refreshLinkedFacetChips().
    refreshLinkedFacetChips();
    if (m_paneToolbar)
        m_paneToolbar->setLayoutState(panes, paneStacked());   // segment + the remembered direction

    refreshPaneChrome();
    // Fit every visible 2-D view — at 4 panes slice AND moment are both on screen,
    // so fitting only the active one (layout2dPane) would leave the other unfitted.
    bool sliceVis = false, momentVis = false;
    for (int i = 0; i < 4; ++i)
        if (vis[i]) {
            if (m_slots[i].view.kind == ViewId::Slice2D)
                sliceVis = true;
            else if (m_slots[i].view.kind == ViewId::Product)
                momentVis = true;
        }
    if (sliceVis)
        layout2dPaneFor(/*slice=*/true, /*force=*/true);
    if (momentVis)
        layout2dPaneFor(/*slice=*/false, /*force=*/true);
    // The product panes refit on their own resize, one event-loop tick later — when
    // VTK may not have adopted the new size yet, so the fit sees the old one and
    // keeps a camera scaled for the old pane (an image shrunk into a corner after
    // the layout grows). Fit them again once the layout has settled.
    for (int i = 0; i < 4; ++i)
        if (vis[i] && (m_slots[i].view.kind == ViewId::Product
                       || m_slots[i].view.kind == ViewId::Slice2D))
            scheduleSettledRefit(i);
    saveLayoutSettings();
}

vtkWindowCube::PaneLayoutState vtkWindowCube::captureLayout(bool resolveDirection) const
{
    PaneLayoutState st;
    st.valid = true;
    st.paneCount = m_paneCount;
    st.paneDirection = static_cast<int>(m_paneDirection);
    // Auto reads the width of the window: another window (not yet at the size of
    // this one) would choose the other way. A copy of the layout names it.
    if (resolveDirection && m_paneCount == 2 && m_paneDirection == PaneDirection::Auto)
        st.paneDirection = static_cast<int>(m_paneAppliedStacked ? PaneDirection::Rows
                                                                 : PaneDirection::Cols);
    // §3.2: a slot is now (kind, productId). Persist both, parallel per slot. Products
    // are session-scoped (ProductRegistry keeps nothing across restarts), so on restore
    // any Product whose id is gone falls back to the fill order.
    for (const auto &sl : m_slots) {
        st.viewKinds << static_cast<int>(sl.view.kind);
        st.viewProducts << sl.view.productId;
    }
    // A variable is saved by name (#798): another output has other row ids, the same variables.
    st.viewVariables = this->variableTokens();
    st.viewFields = this->paneFieldTokens();   // the fields added to the panes (#825)
    st.viewLooks = this->paneLookTokens();     // and what each of them looks like (#832)
    st.mainFields = this->mainFieldToken();    // the window's own view: its added fields (#837)
    st.mainLooks = this->mainLookToken();      // and the looks of its slice and of those fields
    st.activePane = m_activePane;
    st.spectrumRow = visivo::spectrumrow::encodeState(this->spectrumRowState());
    if (m_paneSplitter)
        st.splitterState = m_paneSplitter->saveState();
    if (m_leftColumn)
        st.leftColumnState = m_leftColumn->saveState();
    if (m_rightColumn)
        st.rightColumnState = m_rightColumn->saveState();
    if (m_workspaceChrome) {
        st.sessionCollapsed = m_workspaceChrome->sessionCollapsed();
        st.inspectorCollapsed = m_workspaceChrome->inspectorCollapsed();
        if (const InspectorPanel *inspector = m_workspaceChrome->inspectorPanel())
            st.inspectorTab = inspector->currentTab();
    }
    return st;
}

void vtkWindowCube::saveLayoutSettings()
{
    if (m_restoringLayout || m_layoutFrozen)
        return;   // don't overwrite the saved splitter states mid-restore, or once the window left
    const PaneLayoutState st = captureLayout();
    // New prefix so no pre-§3.1 install can restore a stale arrangement (§4.3).
    QSettings s;
    // The docks' splitters are global: every window opens with the column widths last used.
    s.beginGroup(u"layout_v2/cube"_s);
    if (m_leftColumn)
        s.setValue(u"leftColumnState"_s, st.leftColumnState);
    if (m_rightColumn)
        s.setValue(u"rightColumnState"_s, st.rightColumnState);
    s.endGroup();
    // The pane arrangement belongs to this dataset: another file opens at the default.
    const QString group = visivo::panes::savedLayoutGroup(this->datasetPersistKey());
    if (group.isEmpty())
        return;
    s.beginGroup(group);
    s.setValue(u"paneCount"_s, st.paneCount);
    s.setValue(u"paneDirection"_s, st.paneDirection);
    s.setValue(u"viewKinds"_s, QVariant::fromValue(st.viewKinds));
    s.setValue(u"viewProducts"_s, st.viewProducts);
    s.setValue(u"viewVariables"_s, st.viewVariables);
    s.setValue(u"viewFields"_s, st.viewFields);
    s.setValue(u"viewLooks"_s, st.viewLooks);
    s.setValue(u"mainFields"_s, st.mainFields);
    s.setValue(u"mainLooks"_s, st.mainLooks);
    s.setValue(u"activePane"_s, st.activePane);
    s.setValue(u"spectrumRow"_s, st.spectrumRow);
    if (m_paneSplitter)
        s.setValue(u"splitterState"_s, st.splitterState);
    s.endGroup();
}

void vtkWindowCube::restoreLayoutSettings()
{
    QSettings s;
    PaneLayoutState st;
    s.beginGroup(u"layout_v2/cube"_s);
    st.leftColumnState = s.value(u"leftColumnState"_s).toByteArray();
    st.rightColumnState = s.value(u"rightColumnState"_s).toByteArray();
    s.endGroup();
    const QString group = visivo::panes::savedLayoutGroup(this->datasetPersistKey());
    if (!group.isEmpty()) {
        s.beginGroup(group);
        if (s.contains(u"paneCount"_s)) {
            st.valid = true;
            st.viewKinds = s.value(u"viewKinds"_s).value<QList<int>>();
            st.viewProducts = s.value(u"viewProducts"_s).toStringList();
            st.viewVariables = s.value(u"viewVariables"_s).toStringList();
            st.viewFields = s.value(u"viewFields"_s).toStringList();
            st.viewLooks = s.value(u"viewLooks"_s).toStringList();   // none in a layout saved before #832
            st.mainFields = s.value(u"mainFields"_s).toString();     // nor the window's own view's,
            st.mainLooks = s.value(u"mainLooks"_s).toString();       // before #837
            st.activePane = s.value(u"activePane"_s, 0).toInt();
            st.spectrumRow = s.value(u"spectrumRow"_s).toString();   // none in a layout saved before #843
            st.paneDirection = s.value(u"paneDirection"_s, 0).toInt();
            st.paneCount = s.value(u"paneCount"_s, 1).toInt();
            st.splitterState = s.value(u"splitterState"_s).toByteArray();
        }
        s.endGroup();
    }
    if (!st.valid) {
        // First time for this file: it opens at the default (1 pane, 3D, §3.1). The columns'
        // splitters are about the docks, not the panes, so they still apply.
        if (m_leftColumn && !st.leftColumnState.isEmpty())
            m_leftColumn->restoreState(st.leftColumnState);
        if (m_rightColumn && !st.rightColumnState.isEmpty())
            m_rightColumn->restoreState(st.rightColumnState);
        return;
    }
    // The docks are not stored: a window opens with its own, as it always did.
    st.sessionCollapsed = m_workspaceChrome ? m_workspaceChrome->sessionCollapsed() : false;
    st.inspectorCollapsed = m_workspaceChrome ? m_workspaceChrome->inspectorCollapsed() : true;
    applyLayoutState(st);
}

void vtkWindowCube::applyLayoutState(const PaneLayoutState &st)
{
    if (!st.valid)
        return;
    for (int i = 0; i < 4 && i < st.viewKinds.size(); ++i) {
        const int k = st.viewKinds[i];
        const ViewId kind = (k >= 0 && k <= int(ViewId::Product)) ? static_cast<ViewId>(k)
                                                                  : ViewId::None;
        PaneView pv{ kind, (i < st.viewProducts.size()) ? st.viewProducts[i] : QString() };
        m_pendingVariablePanes[std::size_t(i)].clear();
        const QString variable = (i < st.viewVariables.size()) ? st.viewVariables[i] : QString();
        // A Product whose image is gone (session-scoped; empty right after open) or a
        // fixed view whose widget doesn't exist falls back to None → the fill order
        // re-seeds the pane rather than leaving it broken (§4.3).
        if (kind == ViewId::Product && !variable.isEmpty()) {
            // A variable of the output (#798): its row in this window, or the pane waits for the
            // run's list (the constructor restores before it is known).
            pv = this->paneViewForVariableToken(variable, i);
        } else if (kind == ViewId::Product) {
            if (!m_products2d.contains(pv.productId))
                pv = {};
        } else if (kind != ViewId::None && !viewWidget(pv)) {
            pv = {};
        }
        m_slots[i].view = pv;
    }
    // The fields added to the panes wait for the run's list as the variables do (#825).
    this->applyPaneFieldTokens(st.viewFields);
    this->applyPaneLookTokens(st.viewLooks, st.viewVariables);
    m_activePane = std::clamp(st.activePane, 0, 3);
    m_rowSelected = false;
    m_paneDirection = static_cast<PaneDirection>(std::clamp(st.paneDirection, 0, 2));
    m_restoringLayout = true;   // applyPaneLayout must not re-save (would clobber states)
    applyPaneLayout(st.paneCount);     // re-mounts, re-fits, re-chromes
    m_restoringLayout = false;
    if (m_paneSplitter && !st.splitterState.isEmpty())
        m_paneSplitter->restoreState(st.splitterState);
    if (m_leftColumn && !st.leftColumnState.isEmpty())
        m_leftColumn->restoreState(st.leftColumnState);
    if (m_rightColumn && !st.rightColumnState.isEmpty())
        m_rightColumn->restoreState(st.rightColumnState);
    applyDockState(st);
    this->applySpectrumRowState(visivo::spectrumrow::decodeState(st.spectrumRow));
    layout2dPane(/*force=*/true);
    // The window's own view: the slice's colours now, its added fields once the run's list is here.
    this->applyMainViewTokens(st.mainFields, st.mainLooks);
    // Those that the list resolves now are read with the panes' variables.
    this->resolvePendingPaneFields();
}

void vtkWindowCube::applyDockState(const PaneLayoutState &st)
{
    if (!st.valid || !m_workspaceChrome)
        return;
    m_workspaceChrome->setSessionCollapsed(st.sessionCollapsed);
    m_workspaceChrome->setInspectorCollapsed(st.inspectorCollapsed);
    // The tab only selects: the dock is expanded or not as it was.
    if (st.inspectorTab >= 0)
        if (InspectorPanel *inspector = m_workspaceChrome->inspectorPanel())
            inspector->showTab(st.inspectorTab);
}

void vtkWindowCube::applyMomentMapResult(const MomentMapApplyResult &result)
{
    if (!result.imageData) {
        return;
    }

    QElapsedTimer totalTimer;
    totalTimer.start();

    // §3.2: order-scoped product id — Moment 0 and Moment 1 are distinct rows that
    // coexist. Cache the image + register the product FIRST (before ANY refreshPaneChrome)
    // so the three consumers — Session Data tree, header dropdowns, cache — all see it at
    // once. renderer="moment2d" marks it showable in a pane. A same-order recompute
    // replaces the cache entry (QHash::insert) and re-registers the id (productUpdated).
    const QString productId =
            this->scopedProductId(QStringLiteral("moment%1").arg(result.order));
    const QString productLabel = QStringLiteral("Moment %1").arg(result.order);

    // Colormap + range default BY KIND, not inherited from the cube (§3.2). A velocity
    // field (Moment 1) reads as a DIVERGING map on a robust symmetric range centred on
    // systemic velocity, with sparse noise spikes clamped transparent; intensity
    // (Moment 0) and the rest keep the sequential map + true min/max.
    const bool velocity = (result.order == 1);
    std::array<double, 2> displayRange = result.imageRange;
    bool clampOutliers = false;
    if (velocity) {
        double lo = 0., hi = 0.;
        if (robustSymmetricMomentRange(result.imageData, lo, hi)) {
            displayRange = { lo, hi };
            clampOutliers = true;
        }
    }
    // Default strictly BY KIND, never inherited (else a prior velocity's CoolWarm would
    // leak onto a later intensity map). A signed velocity field is always shown Linear —
    // a Log/Sqrt stretch floors negatives and would push blueshift below-range (§3.2).
    // §5.4b: mom0 (intensity) → Inferno, mom1 (velocity) → CoolWarm, mom2 (dispersion/width)
    // → Viridis; any higher order falls back to Inferno.
    const QString momentLut = (result.order == 1)   ? u"CoolWarm"_s
                            : (result.order == 2)   ? u"Viridis"_s
                                                    : u"Inferno"_s;
    const LutScale::Mode momentScale = velocity ? LutScale::Mode::Linear : this->m_sliceScaleMode;

    Product2D cached;
    cached.imageData = result.imageData;
    cached.imageRange = displayRange;
    cached.lutName = momentLut;
    cached.scaleMode = momentScale;
    cached.gamma = this->m_sliceScaleGamma;
    // What Reset brings back, also once the stretch in force is the one chosen before.
    cached.defaultScaleMode = cached.scaleMode;
    cached.defaultGamma = cached.gamma;
    if (auto before = this->m_products2d.constFind(productId);
        before != this->m_products2d.constEnd()) {
        // A recompute keeps the stretch chosen for this moment (issue #404).
        cached.scaleMode = before->scaleMode;
        cached.gamma = before->gamma;
    }
    cached.label = productLabel;
    cached.clampOutliers = clampOutliers;
    cached.order = result.order;
    cached.channelStart = result.channelStart;
    cached.channelEnd = result.channelEnd;
    cached.maskEnabled = result.maskEnabled;
    cached.thresholdValue = result.thresholdValue;
    cached.thresholdAuto = result.thresholdAuto;
    // Physical unit for the Inspector stats block — taken from the provenance params just
    // populated for this moment (MomentMapApplyResult itself carries no unit).
    {
        const QString u = this->m_momentProvenanceParams.value(u"Unit"_s).toString();
        cached.unit = (u == u"-"_s) ? QString() : u;
    }
    this->m_products2d.insert(productId, cached);
    if (productId == this->m_sliceBackdropProductId && cached.imageData) {
        this->showBackdropPixels(cached);   // the slice shows this map as its background
    }
    // New pixels under a product id that survives a recompute of the same order:
    // measurements stamped with the previous generation are no longer about this
    // map, and say so when restored. Per product - switching between two cached
    // moments must not mark either of them as recomputed.
    ++this->m_momentProductGeneration[productId];
    this->m_lastComputedMomentProductId = productId;   // for the Slice/Moment toggle + export fallback
    this->registerAnalysisProduct(u"moment"_s, productLabel, this->m_momentProvenanceParams,
                                  this, productId, u"moment2d"_s);

    if (this->showComputedMap(productId) < 0)
        return;   // no room for it: it waits in Session Data

    // Sidebar stats readout — the TRUE data min/max/mean/rms (informational).
    {
        const QSignalBlocker blockMin(ui->lineImgMin);
        const QSignalBlocker blockMax(ui->lineImgMax);
        ui->lineImgMin->setText(fmtStat(result.imageRange[0]));
        ui->lineImgMax->setText(fmtStat(result.imageRange[1]));
        double mean, rms;
        computeImageStats(result.imageData, mean, rms);
        ui->lineImgMean->setText(fmtStat(mean));
        this->updateSliceStatsCaption();
        ui->lineImgRms->setText(fmtStat(rms));
    }
    qDebug().noquote() << QStringLiteral("[perf][moment] apply total: %1 ms").arg(
            totalTimer.elapsed());
}

bool vtkWindowCube::isBusyForPvInteraction() const
{
    const bool pvBusy = this->pvController && this->pvController->isBusy();
    if (!pvBusy || !this->pvModeActive)
        return this->isBusy();
    return this->cubeOpenWatcher.isRunning() || this->remotePreviewWatcher.isRunning()
            || this->remoteHighResCubeWatcher.isRunning()
            || (this->momentController && this->momentController->isBusy())
            || this->activeRemoteSliceRequests > 0
            || this->activeRemoteIsosurfaceRequests > 0 || this->isosurfaceWatcher.isRunning();
}

bool vtkWindowCube::isBusy() const
{
    return this->cubeOpenWatcher.isRunning() || this->remotePreviewWatcher.isRunning()
            || this->remoteHighResCubeWatcher.isRunning()
            || (this->momentController && this->momentController->isBusy())
            || (this->pvController && this->pvController->isBusy())
            || this->activeRemoteSliceRequests > 0
            || this->activeRemoteIsosurfaceRequests > 0 || this->isosurfaceWatcher.isRunning();
}

void vtkWindowCube::setRemoteCubeDisplayState(RemoteCubeDisplayState state)
{
    this->remoteCubeDisplayState = state;
    this->updateDataStatePanel();
    this->updateSanityPanel();
    // The header chip goes by the same state as the status bar: it leaves while a
    // full-resolution load runs or has landed, and returns if that load fails.
    this->refreshRenderHint();

    switch (state) {
    case RemoteCubeDisplayState::Preview:
        this->remoteFullResolutionStateTimer.stop();
        this->setCubeOpenStateLabel(u"Preview"_s);
        break;
    case RemoteCubeDisplayState::LoadingFullResolution:
        this->remoteFullResolutionStateTimer.start(remoteLoadingStateDelayMs);
        break;
    case RemoteCubeDisplayState::FullResolution:
        this->remoteFullResolutionStateTimer.stop();
        this->setCubeOpenStateLabel(u"Full resolution"_s);
        break;
    }
}

void vtkWindowCube::setMomentActionsEnabled(bool enabled)
{
    const bool available = this->hasBackendVisibleDataset();
    const bool finalEnabled = enabled && available;
    const QString tooltip = available ? QString {} : kMomentBackendTooltip;

    // A tool that is on stays reachable (to switch it off) while a run goes on:
    // its block greys Compute itself.
    ui->actionComputeMoment->setEnabled(finalEnabled || ui->actionComputeMoment->isChecked());
    ui->actionComputeMoment->setToolTip(tooltip);
    ui->actionComputeMoment->setStatusTip(tooltip);

    // S-02/03/04 spectral tool actions follow the same availability rule
    const bool spectralEnabled = available && !this->isBusy();
    // A tool that is on stays reachable (to switch it off) whatever the cube is
    // doing: its block refuses a run while the cube loads, and says so.
    ui->actionLinewidthMap->setEnabled(spectralEnabled || ui->actionLinewidthMap->isChecked());
    ui->actionBaselineSubtract->setEnabled(spectralEnabled
                                           || ui->actionBaselineSubtract->isChecked());
    ui->actionStackCubes->setEnabled(available);   // stacking is never "busy"
    // CO Isotopologues also needs two inputs in the session (#885): the gate lists it.
    if (this->m_lteGate) {
        this->m_lteGate->setSession(this->remoteBackendUrl, this->remoteBackendToken,
                                    this->remoteSessionId);
        this->m_lteGate->apply(available);
    }
    // Source finding runs entirely on the backend over this window's cube, so
    // it follows the same rule. (In the Data Hub it was gated on "a dataset was
    // opened at some point", which is not the same question.)
    if (this->m_actSourceFind) {
        this->m_actSourceFind->setEnabled(spectralEnabled);
        this->m_actSourceFind->setToolTip(
                available ? u"Run the SoFiA-2 source finder over this cube, with parameters "
                            u"suggested from the data; needs SoFiA-2 on the backend."_s
                          : kMomentBackendTooltip);
    }
}

bool vtkWindowCube::hasBackendVisibleDataset() const
{
    return !this->remoteDatasetId.isEmpty();
}

void vtkWindowCube::updateBackendDerivedActionsAvailability()
{
    const bool available = this->hasBackendVisibleDataset();
    this->setMomentActionsEnabled(
            !(this->momentController && this->momentController->isBusy()));

    if (this->actionExtractPvDiagram) {
        // Not disabled while a PV computes: the controller queues the latest
        // request, and a live-edited path recomputes continuously.
        const bool pvEnabled = available && !this->cubeOpenWatcher.isRunning()
                && !this->remotePreviewWatcher.isRunning();
        this->actionExtractPvDiagram->setEnabled(pvEnabled);
        this->actionExtractPvDiagram->setToolTip(available ? QString {} : kPvBackendTooltip);
        this->actionExtractPvDiagram->setStatusTip(available ? QString {} : kPvBackendTooltip);
    }

    if (this->actionEstimateNoise) {
        const bool noiseBusy = this->noiseController && this->noiseController->isBusy();
        const bool noiseEnabled = available && !this->cubeOpenWatcher.isRunning()
                && !this->remotePreviewWatcher.isRunning() && !noiseBusy;
        this->actionEstimateNoise->setEnabled(noiseEnabled || this->actionEstimateNoise->isChecked());
        this->actionEstimateNoise->setToolTip(available ? QString {} : kNoiseBackendTooltip);
        this->actionEstimateNoise->setStatusTip(available ? QString {} : kNoiseBackendTooltip);
    }

    const bool isoEnabled = available && !this->cubeOpenWatcher.isRunning()
            && !this->remotePreviewWatcher.isRunning();
    ui->actionIsosurface->setEnabled(isoEnabled);
    ui->actionIsosurface->setToolTip(available ? QString {} : kIsosurfaceBackendTooltip);
    ui->actionIsosurface->setStatusTip(available ? QString {} : kIsosurfaceBackendTooltip);

    // §5.1b: remember PV's backend baseline, then re-assert the moment gate on top.
    this->m_pvBaselineEnabled = this->actionExtractPvDiagram
            ? this->actionExtractPvDiagram->isEnabled() : false;
    this->applyMomentToolGate();
}

void vtkWindowCube::reopenProductFromFile(const QString &productId)
{
    // Double-click on a product whose tool window is gone. If it left a FITS on
    // the backend, that is what "open" means; otherwise say so rather than
    // doing nothing at all, which is what the row did before (user report).
    // A result that is a tab of the Results row (a power spectrum, LTE, channel maps, a fit
    // table): select it, bring it back, or build it again.
    if (m_resultTabs.owns(productId)) {
        m_resultTabs.show(productId);
        return;
    }
    // A component fit: its table, and its ellipses on the maps again.
    if (m_imageFit && m_imageFit->openProduct(productId))
        return;
    const AnalysisProduct p = ProductRegistry::instance().product(productId);
    const QString fitsPath = p.params.value(u"Output path"_s).toString();
    if (!fitsPath.isEmpty()) {
        this->openResultCube(productId);
        return;
    }
    // A MEASUREMENT has no file and no pane to mount: what it has is the numbers
    // it recorded, and "open" means putting them back on screen in the result
    // window they came from. Without this the row was inert — selecting it filled
    // Inspector ▸ Provenance, but double-clicking did nothing at all and the
    // popup the user had closed was unrecoverable (user report).
    if (!p.params.isEmpty()) {
        // The overlay too: a stats-only region clears its own overlay when the
        // analysis ends, so without this the numbers come back with nothing on
        // screen saying which pixels they came from.
        if (this->restoreProductOrigin(p.origin)) {
            if (auto *win = this->active2dWin())
                win->Render();
            if (!this->m_originRestoreNote.isEmpty())
                this->statusBar()->showMessage(
                        u"Showing %1%2"_s.arg(visivo::describeOrigin(p.origin),
                                              this->m_originRestoreNote),
                        6000);
        }
        this->showRecordedResult(p);
        return;
    }
    this->statusBar()->showMessage(
            p.label.isEmpty()
                    ? u"This product recorded nothing to reopen."_s
                    : u"“%1” recorded nothing to reopen."_s.arg(p.label),
            5000);
}

QVariantMap vtkWindowCube::stampRegionSurface(QVariantMap origin) const
{
    using namespace Qt::StringLiterals;
    const bool onSlice = this->viewingSlice();
    // m_displayedSliceIndex, not the spin box: the control is written from a
    // pending request too, so measuring during a fetch would stamp the channel
    // the user asked for rather than the one the statistics came from.
    const int channel = onSlice ? (this->m_displayedSliceIndex >= 0
                                           ? this->m_displayedSliceIndex
                                           : this->clampRemoteSliceIndex(ui->spinSlice->value() - 1))
                                : -1;
    if (onSlice && !this->m_sliceBackdropProductId.isEmpty()) {
        // The slice is showing a map (setSliceBackdrop): that map was measured,
        // not a channel — name it and its version, as for a moment pane.
        origin = visivo::withMeasuredSurface(std::move(origin), u"moment"_s, -1);
        origin.insert(u"momentProduct"_s, this->m_sliceBackdropProductId);
        origin.insert(u"momentGeneration"_s,
                      this->m_momentProductGeneration.value(this->m_sliceBackdropProductId, 0));
        return origin;
    }
    origin = visivo::withMeasuredSurface(std::move(origin), onSlice ? u"slice"_s : u"moment"_s,
                                         channel);
    // "moment" alone does not say WHICH moment map: the pipeline holds one at a
    // time and a recompute replaces it, so name the product too.
    if (!onSlice) {
        if (!this->m_momentPipelineProductId.isEmpty())
            origin.insert(u"momentProduct"_s, this->m_momentPipelineProductId);
        // …and WHICH version of it: the product id survives a recompute of the
        // same order, the pixels do not.
        if (!this->m_momentPipelineProductId.isEmpty())
            origin.insert(u"momentGeneration"_s,
                          this->m_momentProductGeneration.value(this->m_momentPipelineProductId, 0));
    }
    return origin;
}

bool vtkWindowCube::restoreProductOrigin(const QVariantMap &origin)
{
    using namespace Qt::StringLiterals;
    // At entry: the probe and PV branches return early, and a note left from a
    // previous region would be appended to their status line instead.
    m_originRestoreNote.clear();
    const QString kind = visivo::originKind(origin);
    if (kind == u"probe"_s) {
        // A pinned spectrum: put the crosshair back where it was probed, and go
        // to that channel, so the plot and the slice agree about the pixel.
        int v[3] = { 0, 0, 0 };
        if (!visivo::originPoint(origin, u"voxel"_s, v, 3))
            return false;
        this->requestRemoteSlice(this->clampRemoteSliceIndex(v[2]));
        this->probeVoxel = { v[0], v[1], v[2] };
        this->probeValid = true;
        this->refreshProbeOverlay();
        if (auto *win = this->active2dWin())
            win->Render();
        return true;
    }
    if (kind == u"pvpath"_s) {
        const auto verts = visivo::originPathF(origin);
        if (verts.size() < 2)
            return false;
        // A cut with no diagram of its own here: it must not overwrite the working path of the
        // PV that is current (that one keeps its entry).
        if (this->pvDiagramWidget)
            this->detachCurrentPv();
        this->pvPolylineVertices = verts;
        this->m_pvSmooth = false;   // the recorded points ARE the cut that was taken
        this->pvWidthPixels = std::max(1, visivo::originWidth(origin));
        this->pvCurrentVoxel = verts.back();
        this->pvValid = true;
        this->refreshPvOverlay();
        if (auto *win = this->active2dWin())
            win->Render();
        return true;
    }
    if (kind != u"region"_s)
        return false;
    // The measured region goes back into the region list (issue #341) and is
    // selected; a region of the list with the same geometry is selected rather
    // than duplicated, so opening a row twice does not stack two copies.
    std::optional<visivo::regions::Region> restored;
    const QVariantMap listRegion = visivo::originListRegion(origin);
    if (!listRegion.isEmpty()) {
        visivo::regions::Region r;
        if (!visivo::regions::fromCanonical(QJsonObject::fromVariantMap(listRegion), 0.0, &r))
            return false;
        restored = r;
    } else {
        // A product measured before the list: anchor/current (or vertices) in
        // the slice's voxels, which are the cube's full-resolution pixels.
        const QString shape = visivo::originShape(origin);
        std::array<int, 2> anchor{ 0, 0 }, current{ 0, 0 };
        std::vector<std::array<int, 2>> verts;
        if (shape == u"polygon"_s) {
            verts = visivo::originPolygon(origin);
            if (verts.size() < 3)
                return false;
        } else {
            int a[2] = { 0, 0 }, c[2] = { 0, 0 };
            if (!visivo::originPoint(origin, u"anchor"_s, a, 2)
                || !visivo::originPoint(origin, u"current"_s, c, 2))
                return false;   // half a geometry is worse than none
            anchor = { a[0], a[1] };
            current = { c[0], c[1] };
        }
        restored = visivo::regionFromDisplayed(shape, visivo::DisplayGrid{}, anchor, current, verts,
                                               visivo::originInnerRadius(origin));
        if (!restored)
            return false;
    }
    // Back to the surface the numbers came from. Redrawing a channel-10 region
    // over channel 50 puts the overlay in the right pixels of the wrong data.
    const QString surface = visivo::originSurface(origin);
    const int channel = visivo::originChannel(origin);
    if (surface == u"slice"_s && channel >= 0) {
        const int target = this->clampRemoteSliceIndex(channel);
        if (!this->viewingSlice()) {
            m_originRestoreNote = u" - measured on channel %1 of the cube, not on this "
                                  u"moment map"_s.arg(target + 1);
        } else {
            // Restoring supersedes any navigation in progress, even when the
            // right channel happens to be on screen already: a scrub waiting out
            // its debounce, or a fetch in flight for another channel, would
            // otherwise land after us and move the data out from under the
            // overlay we just put back.
            this->remoteSliceDebounceTimer.stop();
            if (this->m_displayedSliceIndex != target
                || this->currentRequestedRemoteSliceIndex != target)
                this->requestRemoteSlice(target);
        }
    } else if (surface == u"moment"_s) {
        const QString measuredOn = origin.value(u"momentProduct"_s).toString();
        // The regions are drawn on every sky map (#355): what matters is
        // whether the map measured is still there, and still the same.
        bool shown = !measuredOn.isEmpty() && measuredOn == this->m_sliceBackdropProductId
                && this->slice2dVisible();
        for (int i = 0; i < 4 && !shown; ++i)
            shown = isRegionMapPane(i) && m_slots[i].view.productId == measuredOn;
        // An old record names no map: nothing more to say about it.
        if (measuredOn.isEmpty())
            m_originRestoreNote.clear();
        else if (this->m_products2d.contains(measuredOn) && !shown)
            m_originRestoreNote = u" - measured on %1, which no pane shows"_s.arg(
                    this->m_products2d.value(measuredOn).label);
        else if (!this->m_products2d.contains(measuredOn))
            m_originRestoreNote = u" - the moment map it was measured on is no longer loaded"_s;
        else if (origin.contains(u"momentGeneration"_s)
                 && origin.value(u"momentGeneration"_s).toInt()
                         != this->m_momentProductGeneration.value(measuredOn, 0))
            // Same product id, different image: the id is stable across a
            // recompute of the same order, so it cannot tell the two apart.
            m_originRestoreNote =
                    u" - the moment map has been recomputed since this was measured"_s;
    }
    int id = -1;
    for (const auto &r : this->m_regions.regions()) {
        if (visivo::regions::sameGeometry(r, *restored)) {
            id = r.id;
            break;
        }
    }
    if (id < 0)
        id = this->m_regions.add(*restored);
    else if (!this->m_regions.find(id)->visible)
        this->m_regions.setVisible(id, true);   // hidden in Session Data: the row puts it back
    this->m_regions.select(id);
    this->onRegionListChanged();
    return true;
}

void vtkWindowCube::showRecordedResult(const AnalysisProduct &product)
{
    using namespace Qt::StringLiterals;
    // Rebuilt from the product's own recorded parameters, so it survives the
    // tool, the dialog and anything else: the registry IS the record.
    // One tab per product, found again by its key: double-clicking the row three times used to
    // stack three identical result windows. A second run of the same tool overwrites the
    // registry entry under this id, so an open tab can be showing the previous numbers next to
    // the newly restored overlay: the row replaces the tab of the same key rather than raising it.
    const QString key = visivo::resultrow::resultKey(product.productId);
    // The tab it replaces is not "closed by the user": a noise estimate's tab clears its preview
    // box when it goes, and the box was just put back with the rest of the measurement.
    // The window that replaces it is named, so what the old one cleared on closing (the
    // noise box) is cleared by the new one.
    auto *dlg = new ToolResultDialog(this);
    if (m_resultRow)
        if (QWidget *old = m_resultRow->plotForKey(key)) {
            old->setProperty("visivoResultReplaced", true);
            old->setProperty("visivoResultSuccessor", QVariant::fromValue(QPointer<QObject>(dlg)));
        }
    m_recordedProducts.insert(product.productId);   // its row keeps a box once the tab is closed

    // The recorded window, replayed. Same record the tool showed, same code
    // path, so the two cannot drift apart.
    if (!product.resultView.isEmpty()) {
        dlg->applyRecord(product.resultView);
        // A region's statistics are named for the region ("Box 1 stats", the product's label),
        // as the tab they were opened in; any other record, by its tool's title.
        const bool regionStats = product.kind == u"region"_s
                && visivo::measure::isRegionAnalysisRecord(product.resultView);
        this->addResultPlot(dlg,
                            regionStats ? product.label
                                        : visivo::resultTabTitle(product.resultView, product.label),
                            key);
        this->refreshProductChecks();
        return;
    }

    // No recipe (an older product, or a tool that never showed a result window):
    // fall back to laying out whatever it recorded in Provenance.
    dlg->setTitle(product.label.isEmpty() ? u"Result"_s : product.label);

    // Keys that describe WHERE/OVER WHAT the measurement was taken read as a
    // subtitle; the rest are the measurement itself. Insertion order is not
    // preserved by QVariantMap, so the context keys are named explicitly and the
    // remainder follows in the map's own (alphabetical) order.
    static const QStringList kContextKeys{ u"Region"_s, u"Channels"_s, u"Position"_s,
                                           u"2D stats from"_s, u"Valid pixels"_s,
                                           u"Storage"_s, u"Status"_s };
    QStringList context;
    for (const QString &key : kContextKeys) {
        const QString v = product.params.value(key).toString();
        if (!v.isEmpty())
            context << u"%1: %2"_s.arg(key, v);
    }
    if (!context.isEmpty())
        dlg->setSubtitle(context.join(u"  ·  "_s));

    QList<QPair<QString, QString>> rows;
    for (auto it = product.params.cbegin(); it != product.params.cend(); ++it) {
        if (kContextKeys.contains(it.key()))
            continue;
        rows.append({ it.key(), it.value().toString() });
    }
    // QVariantMap iterates in KEY order, which lists a statistic as max, mean,
    // median, min — alphabetical, and not how anyone reads it. Group by the
    // quantity (the key up to its last word) and order the summary within a
    // group the way the tools present it.
    static const QStringList kStatOrder{ u"mean"_s, u"median"_s, u"min"_s, u"max"_s };
    std::stable_sort(rows.begin(), rows.end(),
                     [](const QPair<QString, QString> &a, const QPair<QString, QString> &b) {
                         const QString qa = a.first.section(u' ', 0, -2);
                         const QString qb = b.first.section(u' ', 0, -2);
                         if (qa != qb)
                             return qa < qb;
                         const int ia = kStatOrder.indexOf(a.first.section(u' ', -1).toLower());
                         const int ib = kStatOrder.indexOf(b.first.section(u' ', -1).toLower());
                         if (ia < 0 || ib < 0)
                             return a.first < b.first;
                         return ia < ib;
                     });
    if (rows.isEmpty()) {
        // Everything it recorded was context; show that rather than an empty box.
        for (const QString &line : context)
            rows.append({ line.section(u": "_s, 0, 0), line.section(u": "_s, 1) });
    }
    dlg->addSection(u"Recorded"_s, rows);
    this->addResultPlot(dlg, product.label.isEmpty() ? u"Result"_s : product.label, key);
    this->refreshProductChecks();
}

void vtkWindowCube::saveProductCopyToWorkspace(const QString &backendDatasetId,
                                               const QString &label,
                                               const QString &sourcePath)
{
    using namespace Qt::StringLiterals;
    // Basename from the product label, so the file is recognisable in the
    // Workspace Exports list rather than being another hex id.
    QString base = label.simplified().toLower();
    base.replace(QRegularExpression(u"[^a-z0-9]+"_s), u"_"_s);
    base = base.mid(0, 48);
    while (base.endsWith(u'_'))
        base.chop(1);
    if (base.isEmpty())
        base = u"product"_s;

    this->statusBar()->showMessage(u"Copying %1 into Workspace Exports…"_s.arg(label), 0);
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString sessionId = this->remoteSessionId;
    QPointer<vtkWindowCube> self(this);
    auto *watcher = new QFutureWatcher<BackendWorkspaceDeleteResult>(this);
    QObject::connect(watcher, &QFutureWatcher<BackendWorkspaceDeleteResult>::finished, this,
                     [self, watcher, label, sourcePath]() {
                         const auto r = watcher->result();
                         watcher->deleteLater();
                         if (!self) return;
                         self->statusBar()->clearMessage();
                         if (!r.valid) {
                             QMessageBox::warning(self, u"Save a Permanent Copy"_s,
                                     u"Could not copy %1 into Workspace Exports:\n\n%2"_s
                                             .arg(label, r.error));
                             return;
                         }
                         emit self->workspaceExportsChanged();
                         self->statusBar()->showMessage(
                                 u"Saved to Workspace Exports as %1"_s.arg(r.deletedFilename),
                                 8000);
                         QMessageBox::information(self, u"Save a Permanent Copy"_s,
                                 u"%1 is now in Workspace Exports as:\n\n%2\n\n"
                                 u"The temporary original stays where it was (%3) until "
                                 u"the system clears it; open the permanent copy from the "
                                 u"Workspace Exports panel in the Data Hub."_s
                                         .arg(label, r.deletedFilename, sourcePath));
                     });
    watcher->setFuture(QtConcurrent::run(
            [url, token, sessionId, backendDatasetId, base]() {
                BackendClient c(url, token);
                c.setSessionId(sessionId);
                return c.copyDatasetToWorkspace(backendDatasetId, base);
            }));
}

void vtkWindowCube::startFullResolutionLoad()
{
    // The tail of View ▸ Load Full Resolution, without its warning dialog: the
    // recommendation banner offers this on a LOCAL backend, where it has already
    // said what the cost is (GPU memory) and there is no download to warn about.
    this->userForcedFullResolution = true;
    this->statusBar()->showMessage(u"Loading full-resolution cube from backend…"_s, 4000);
    if (!this->requestHighResCube()) {
        this->setRemoteCubeDisplayState(this->usingHighResCube
                                                ? RemoteCubeDisplayState::FullResolution
                                                : RemoteCubeDisplayState::Preview);
        this->clearPersistentStatusMessage();
    }
}

void vtkWindowCube::applyMomentToolGate()
{
    // Availability of every view- or state-dependent tool, from ONE table
    // (CubeToolGate, unit-tested) applied to the QActions the Tools menu and
    // Inspector ▸ Analysis are both built from. A tool that cannot
    // act says why in its tooltip; it never sits enabled and does nothing.
    //
    // Re-entrancy: disabling a checkable tool un-arms it, and those toggled()
    // handlers (setProbeModeActive, setRegionMode, …) drop region / probe state
    // and call back here. One pass is enough — the second would run against
    // half-updated state.
    if (this->m_inToolGate)
        return;
    this->m_inToolGate = true;
    const auto guard = qScopeGuard([this] { this->m_inToolGate = false; });

    // The wording of the view reasons lives with the gate table (CubeToolGate::Reason).
    static const QString reasonNoSlice = CubeToolGate::Reason::noSlice();
    static const QString reasonNoSliceForRegions = CubeToolGate::Reason::noSliceForRegions();
    static const QString reasonNo3d = CubeToolGate::Reason::no3d();
    static const QString reasonSliceAcrossXY =
            u"reads the cube's x and y pixels: set the slice along Z (Inspector, Slice)"_s;
    static const QString reasonNoRegion =
            u"draw or import a region first (Box / Circle / Polygon / Annulus)"_s;
    static const QString reasonNoImageView =
            u"open a 2D image viewer first - the slice overlays there as contours"_s;
    static const QString reasonNoLinkTargets =
            u"nothing to link yet, split into 2 panes or open a second cube viewer"_s;
    static const QString reasonNoMoment =
            u"compute a moment map first (Tools \u25b8 Maps \u25b8 Compute Moment)"_s;
    static const QString reasonNoSelectedRegion =
            u"select a region first (click it on the 2D Slice)"_s;
    static const QString reasonNoHiMap = CommandGate::needHiFluxMap();
    static const QString reasonNoHiBeam = CommandGate::hiMass(true, QString(), true).reason;
    static const QString reasonNoContourView =
            u"contours of the 2D Slice, of a map or of the PV diagram: show one in a pane (the pane's \u25be menu)"_s;
    static const QString reasonNoContoursToExport =
            u"nothing to export: turn Show Contours on, with the contours of a source drawn"_s;
    static const QString reasonIsoRemote =
            u"the server draws this 3D view with one surface: switch the 3D view to local "
            u"rendering for surfaces at several levels"_s;
    // Every reason this function writes, so a tooltip of ours is never mistaken
    // for the tool's own sentence and cached over it.
    static const QSet<QString> ourReasons{ reasonNoSlice,      reasonNo3d, reasonSliceAcrossXY,
                                           reasonNoSliceForRegions,
                                           reasonNoRegion,
                                           reasonNoImageView,  reasonNoLinkTargets,
                                           reasonNoMoment,     reasonNoSelectedRegion,
                                           reasonNoContourView, reasonNoContoursToExport,
                                           reasonIsoRemote, reasonNoHiMap, reasonNoHiBeam };

    // enabled=false with a reason disables + explains; otherwise the action goes
    // back to its own baseline and its own tooltip.
    auto applyGate = [this](QAction *a, bool enabled, const QString &reason) {
        if (!a)
            return;
        // Adopt the real tooltip on EVERY pass where it is not one of ours,
        // rather than caching once: this gate first runs during construction,
        // from setupPaneChrome() -> applyPaneLayout() -> refreshPaneChrome(),
        // which is BEFORE some of these tooltips are assigned — a cache-once
        // would have stored QAction's fallback text and then restored that over
        // the real sentence. Re-adopting also keeps up with anything that
        // legitimately rewrites a tooltip later (PV's backend tip).
        const bool showingOurReason = ourReasons.contains(a->toolTip());
        if (!showingOurReason)
            m_toolBaseTooltips.insert(a, a->toolTip());
        if (!enabled && !reason.isEmpty()) {
            if (a->isCheckable() && a->isChecked()) {
                // This gate un-arms because the tool's VIEW left the layout, not
                // because the user closed the tool — so the lasso must suspend
                // (stop listening for clicks) rather than close, which would throw
                // away a selection the user refined merely for switching panes.
                const bool lasso = (a == m_actKinematicLasso.data());
                if (lasso) m_lassoDisarmIsSuspend = true;
                // Show Contours un-armed by the gate is not a press: it turns the tool off.
                const bool contours = (a == m_actContours.data());
                if (contours) {
                    m_contoursGateUnarm = true;
                    m_contoursOnBeforeGate = true;   // comes back with the view
                }
                a->setChecked(false);   // un-arm a tool whose view left the layout
                if (lasso) m_lassoDisarmIsSuspend = false;
                if (contours) m_contoursGateUnarm = false;
            }
            a->setEnabled(false);
            a->setToolTip(reason);
            a->setStatusTip(reason);
            return;
        }
        a->setEnabled(enabled);
        if (showingOurReason) {
            const QString base = m_toolBaseTooltips.value(a);
            a->setToolTip(base);
            a->setStatusTip(base);
        }
        // The gate only suspends Show Contours: the tool was on when the view
        // left, so it is on again, with the sets it hid, when the view is back.
        if (enabled && a == m_actContours.data() && m_contoursOnBeforeGate) {
            m_contoursOnBeforeGate = false;
            a->setChecked(true);
        }
    };

    CubeToolGate::Inputs in;
    in.slice2dVisible = slice2dVisible();
    in.view3dVisible = view3dVisible();
    in.slicePaneAvailable = momentPaneForSliceTools() >= 0;
    in.regionMapVisible = anyRegionMapPaneVisible();
    in.pvPaneVisible = anyPvPaneVisible();
    // What the data is (issue #83): a VBT field's third axis is Z, not a
    // spectrum, and its axes carry no sky coordinates. Before the header
    // arrives (empty CTYPE3, no WCS yet) every tool stays.
    in.spectralAxis = !CubeToolGate::isSpatialAxisType(this->remoteDatasetCtype[2]);
    in.celestialWcs = this->remoteDatasetCtype[0].trimmed().isEmpty()
            || this->remoteHasCelestialAxes();
    in.sliceAlongZ = this->sliceAlongZ();
    in.render3dLocal = this->m_effectiveRenderMode != RenderMode::Remote;
    const CubeToolGate::Decision d = CubeToolGate::evaluate(in);

    // Hidden rather than greyed: no state would ever make these apply to this
    // cube. A hidden tool that was armed is un-armed first.
    const auto showTools = [](std::initializer_list<QAction *> actions, bool visible) {
        for (QAction *a : actions) {
            if (!a || a->isVisible() == visible)
                continue;
            if (!visible && a->isCheckable() && a->isChecked())
                a->setChecked(false);
            a->setVisible(visible);
        }
    };
    showTools({ ui->actionLinewidthMap, ui->actionBaselineSubtract, ui->actionStackCubes,
                m_actLoadStokesCompanions.data(), m_actPolarisedIntensity.data(),
                m_actRmSynthesis.data(), m_actSourceFind.data(), m_actKinematicModel.data(),
                m_actLteCo.data() },
              d.spectralTools);
    showTools({ actionLoadCatalogueOverlay.data(), actionShowCatalogueOverlay.data(),
                actionShowCatalogueLabels.data(), actionClearCatalogueOverlay.data() },
              d.celestialTools);
    // A Tools submenu left with nothing to show goes too (Polarimetry, Catalogue).
    if (ui->menuTools) {
        for (QAction *entry : ui->menuTools->actions()) {
            if (QMenu *sub = entry ? entry->menu() : nullptr) {
                const auto items = sub->actions();
                entry->setVisible(std::any_of(items.cbegin(), items.cend(),
                                              [](QAction *a) { return a && a->isVisible(); }));
            }
        }
    }
    // Preserving a RUNNING tool is a different question from letting a new one
    // start. While a pane is maximized the other frames are hidden but
    // their views are still assigned, so a tool already armed on one of them
    // survives the zoom untouched — its pane comes back on Esc. Nothing new may
    // arm against a view that cannot be seen.
    // (The spectrum row maximised hides the panes the same way: #843.)
    const bool zoomed = (m_maximizedPane >= 0) || (m_paneGrid && m_paneGrid->rowMaximised());
    const bool keepArmedSlice = !d.slice2dTools && zoomed && viewAssigned(ViewId::Slice2D);
    const bool keepArmed3d = !d.view3dTools && zoomed && viewAssigned(ViewId::View3D);

    // The slice family, and the region tools with it. Import Region belongs
    // with those: it puts the parsed regions in the list and measures the
    // first on the 2-D view, the slice or a sky map in a pane (#355).
    const std::array<QAction *, 8> sliceTools{ ui->actionExtractSpectrum,
                                               actionExtractPvDiagram.data(),
                                               actionBoxRegion.data(),
                                               actionCircleRegion.data(),
                                               actionPolygonRegion.data(),
                                               actionAnnulusRegion.data(),
                                               actionPolylineRegion.data(),
                                               m_actImportCubeRegion.data() };
    for (QAction *a : sliceTools) {
        if (!a)
            continue;
        // PV additionally carries a backend baseline (dataset visible, no run in
        // flight); the rest share the cube-open baseline.
        const bool baseline = (a == actionExtractPvDiagram.data()) ? m_pvBaselineEnabled
                                                                   : m_cubeActionsEnabled;
        // The region tools also draw on the sky maps of the Product panes
        // (#355); Extract Spectrum and PV stay on the slice.
        const bool regionTool = a != ui->actionExtractSpectrum
                && a != actionExtractPvDiagram.data();
        const bool viewShown = regionTool ? d.regionTools : d.slice2dTools;
        // A REASON un-arms; a baseline denial only greys out. PV drops its
        // baseline the moment an extraction starts, and un-arming there runs
        // clearPv() while the controller is still reading the path it was handed
        // — the first extraction then submits an empty polyline.
        if (!viewShown) {
            if (keepArmedSlice && a->isChecked())
                continue;   // running, and its pane is only hidden by the zoom
            applyGate(a, false,
                      !in.sliceAlongZ ? reasonSliceAcrossXY
                                      : regionTool ? reasonNoSliceForRegions : reasonNoSlice);
        } else {
            applyGate(a, baseline, QString());
            // Enabled because a moment pane could become the slice — but a tool
            // ALREADY armed listens on the slice, which has just left the screen:
            // un-arm it (arming again draws on the moment pane). A region tool
            // keeps drawing while a sky map is on screen.
            const bool sliceHiddenByZoom = zoomed && viewAssigned(ViewId::Slice2D);
            const bool stillListening =
                    in.slice2dVisible || (regionTool && in.regionMapVisible);
            if (!stillListening && !sliceHiddenByZoom && a->isCheckable() && a->isChecked())
                a->setChecked(false);
        }
    }
    m_momentToolGated = !d.slice2dTools;
    // Contours need the slice or a map on screen, whichever way the slice is cut.
    applyGate(m_actContours.data(), m_cubeActionsEnabled && d.contours, reasonNoContourView);
    // Export writes the lines drawn: with Show Contours off, or the set in the box hidden, there
    // are none, and the entry says so instead of opening a dialog for nothing.
    const bool contourViewOk = m_cubeActionsEnabled && d.contours;
    applyGate(m_actExportContours.data(), contourViewOk && this->contoursToExport(),
              contourViewOk ? reasonNoContoursToExport : reasonNoContourView);
    // Surfaces at several levels need the 3-D view on screen and drawn locally. The
    // gate un-arms the tool when they go; the surfaces themselves stay drawn.
    applyGate(m_actIsoLevels.data(), m_cubeActionsEnabled && d.isoLevels,
              in.view3dVisible ? reasonIsoRemote : reasonNo3d);

    // The mirror image: the tools that act on the 3-D VIEW. The lasso installs
    // its double-click observer on the 3-D interactor and the spectral picker
    // its own, so with no 3-D pane on screen they wait for a click that cannot
    // come.
    for (QAction *a : { m_actKinematicLasso.data(), actionPickSpectrum3d.data() }) {
        if (!a)
            continue;
        if (!d.view3dTools) {
            if (keepArmed3d && a->isChecked())
                continue;                        // running; only hidden by the zoom
            applyGate(a, false, reasonNo3d);     // un-arms: its view is not on screen
        } else {
            applyGate(a, m_cubeActionsEnabled, QString());
        }
    }

    // State gates: the tool is fine on this layout, but there is nothing yet for
    // it to act on. Each of these used to be enabled always and answer a click
    // with a modal "draw a region first" / a transient status line — a dialog
    // doing the job of a disabled button.
    //
    // Read the state HERE, not with the view inputs above: the un-arming just
    // done runs the tools' own toggled() handlers, and those change exactly this
    // state — dropping an unfinished polygon through setRegionMode() ->
    // clearRegion(), whose own gate call this pass suppresses. Deciding from an
    // earlier snapshot left Export Region enabled with no region behind it.
    CubeToolGate::Inputs stateIn = in;
    // The region list (issue #341): export writes it, the edit actions act on
    // its selected region, and undo/redo walk its history.
    stateIn.haveRegion = !this->m_regions.isEmpty();
    stateIn.haveSelectedRegion = this->m_regions.selected() != nullptr;
    stateIn.selectedRegionHidden = stateIn.haveSelectedRegion && !this->m_regions.selectedVisible();
    stateIn.regionUndo = this->m_regions.canUndo() && !this->m_regionDrag.active;
    stateIn.regionRedo = this->m_regions.canRedo() && !this->m_regionDrag.active;
    // "Send Slice to Image Viewer" emits contourDataReady, which MainWindow
    // relays to the first open image viewer — with none open the click did
    // nothing at all, no message, no window. Checked by class name so this file
    // need not pull in the image viewer's header.
    stateIn.imageViewerOpen = false;
    for (QWidget *w : QApplication::topLevelWidgets()) {
        if (w && w->inherits("vtkWindowImage")) {
            stateIn.imageViewerOpen = true;
            break;
        }
    }
    // Same test refreshLinkedFacetChips() uses for the facet chips: >1 pane here
    // (intra-window sync) or >1 open cube window (cross-window sync).
    stateIn.haveLinkTargets =
            (m_paneCount > 1 || s_registry.size() > 1 || vtkWindowImage::openCount() > 0);
    const CubeToolGate::Decision sd = CubeToolGate::evaluate(stateIn);

    this->syncRowChrome();   // the row's Keep (+) follows the probed curve and the region
    applyGate(m_actExportCubeRegion.data(), m_cubeActionsEnabled && sd.exportRegion,
              reasonNoRegion);
    // One "select a region first" under the group's first entry is enough: the
    // menu shows every reason as a line of its own, and five identical lines
    // under one group read as noise. Undo and Redo grey out as an Edit menu does.
    applyGate(m_actRegionProperties.data(), sd.editSelectedRegion, reasonNoSelectedRegion);
    // Delete takes the selected region, else the PV path on the slice.
    m_pvDeletableShown = this->pvPathDeletable();
    applyGate(m_actDeleteRegion.data(), sd.editSelectedRegion || m_pvDeletableShown, QString());
    applyGate(m_actAnalyseRegion.data(), m_cubeActionsEnabled && sd.analyseRegion,
              sd.editSelectedRegion ? reasonNoSlice : QString());
    applyGate(m_actUndoRegion.data(), sd.undoRegion, QString());
    applyGate(m_actRedoRegion.data(), sd.redoRegion, QString());
    applyGate(m_actSendSliceToImage.data(), m_cubeActionsEnabled && sd.sendSliceToImageViewer,
              reasonNoImageView);
    applyGate(m_actLinkViews.data(), sd.linkViews, reasonNoLinkTargets);
    // The moment-map texture tools need a moment to act on; which one, and
    // whether it is still there, is shown in their settings too.
    const bool haveMoment = !this->momentProductForMapTools().isEmpty();
    applyGate(m_actMomentPower.data(), m_cubeActionsEnabled && haveMoment, reasonNoMoment);
    applyGate(m_actMomentSkeleton.data(), m_cubeActionsEnabled && haveMoment, reasonNoMoment);
    // The HI mass needs a moment map of HI flux to measure (#863).
    bool hiBeamMissing = false;
    const bool haveHiMap = m_cubeActionsEnabled && this->haveHiFluxMap(&hiBeamMissing);
    const QString &hiReason = hiBeamMissing ? reasonNoHiBeam : reasonNoHiMap;
    applyGate(m_actHiDistance.data(), haveHiMap, hiReason);
    if (m_hiMassBlock)
        m_hiMassBlock->setMapState(haveHiMap, hiReason);
    this->refreshMomentMapToolSources();
    this->refreshToolMenuGateNotes();
    // The maps on screen decide where the sets of contours are drawn and what the
    // "Contours of" box lists.
    this->syncProductContours();
    this->refreshContourTargets();
}

void vtkWindowCube::setCubeOpenActionsEnabled(bool enabled)
{
    if (enabled) {
        this->updateBackendDerivedActionsAvailability();
    } else {
        this->setMomentActionsEnabled(false);
        ui->actionIsosurface->setEnabled(false);
        if (this->actionExtractPvDiagram) {
            this->actionExtractPvDiagram->setEnabled(false);
        }
        if (this->actionEstimateNoise) {
            this->actionEstimateNoise->setEnabled(false);
        }
    }
    ui->actionExtractSpectrum->setEnabled(enabled);
    // §5.1b: probe / region baseline = "cube open + usable"; re-assert the moment gate.
    this->m_cubeActionsEnabled = enabled;
    this->applyMomentToolGate();
}

void vtkWindowCube::setCubeOpenStateLabel(const QString & /*text*/)
{
    // §3.0c: retired. This standalone label duplicated the load-state the status
    // panel already shows ("Remote · Full resolution"), leaving two "Full
    // resolution" strings in the rail. Kept as a no-op (callers unchanged); the
    // widget stays hidden.
    if (this->cubeOpenStateLabel)
        this->cubeOpenStateLabel->hide();
}

void vtkWindowCube::setInteractorStyleImage()
{
    // §3.0: slice and moment have separate interactors — set the style on BOTH so
    // the mode holds whichever 2-D widget is shown.
    for (auto *win : { this->sliceWin.GetPointer(), this->momentWin.GetPointer() }) {
        if (win && win->GetInteractor()) {
            win->GetInteractor()->SetInteractorStyle(
                    this->makeImageInteractorStyle(win->GetInteractor()));
        }
    }
    if (auto *win = this->active2dWin())
        win->Render();
}

// A plain vtkInteractorStyleImage windows the image PROPERTY on a left-drag: a post-scale of
// the coloured pixels that neither the colour bar nor the Clip fields show (#1034). The drag
// rewrites the slice's colour range instead, as in the image window and the product panes.
vtkSmartPointer<vtkInteractorStyleImage>
vtkWindowCube::makeImageInteractorStyle(vtkRenderWindowInteractor *iren)
{
    auto style = vtkSmartPointer<LutWindowLevelStyle>::New();
    // The moment window is never on screen: with no callbacks its left-drag does nothing.
    if (!this->sliceWin || iren != this->sliceWin->GetInteractor())
        return style;
    QPointer<vtkWindowCube> self(this);
    style->getLo = [self]() { return self ? self->lutSlice->GetTableRange()[0] : 0.; };
    style->getHi = [self]() { return self ? self->lutSlice->GetTableRange()[1] : 1.; };
    // The same setter as the Clip fields and the percentile buttons.
    style->setRange = [self](double lo, double hi) {
        if (!self)
            return;
        // Not on the placeholder shown before the first plane: the range would be locked.
        auto *img = vtkImageData::SafeDownCast(
                self->remoteSliceDisplaySource->GetOutputDataObject(0));
        if (img && img->GetNumberOfPoints() > 1)
            self->applySliceDisplayRange(lo, hi);
    };
    style->panWithShift = [self]() { return self && self->mapPointerFree(); };
    // Shift+R. VTK's own reset frames the whole pane, so the bottom rows end up under the axis
    // labels (#1047): the pane's fit frames the image inside them.
    style->resetDisplay = [self]() {
        if (self)
            self->layout2dPaneFor(true, /*force=*/true, /*byUser=*/true);
    };
    // The probe's press pins the pixel: the hand's jitter must not set (and lock) a range.
    // The drawing tools have a style of their own (setInteractorStyleRegion).
    style->toolOwnsPress = [self]() { return self && self->probeModeActive; };
    style->dragFinished = [self]() {
        if (self)
            self->updateLUTCustomizer();   // an open range editor shows the new range
    };
    return style;
}

bool vtkWindowCube::mapPointerFree() const
{
    return this->regionMode == RegionMode::None && !this->probeModeActive && !this->pvModeActive
            && !this->m_lassoActive;
}

void vtkWindowCube::setInteractorStyleRegion()
{
    for (auto *win : { this->sliceWin.GetPointer(), this->momentWin.GetPointer() }) {
        if (win && win->GetInteractor()) {
            vtkNew<DrawingToolInteractorStyle> style;
            win->GetInteractor()->SetInteractorStyle(style);
        }
    }
    if (auto *win = this->active2dWin())
        win->Render();
}

void vtkWindowCube::changeImageRenderer()
{
    // Leaving the channel-map view invalidates 2-D mask editing (the moment map maps
    // differently) → tear it down cleanly while the slice interactor is still current.
    if (this->m_lassoEditActive && !ui->actionSlice->isChecked())
        this->endLassoEdit();

    double imgRange[2];
    vtkImageData *imgForStats = nullptr;
    const bool slice = ui->actionSlice->isChecked();

    // §3.1/§3.2: at ≤2 panes the single 2-D slot swaps its VIEW between the slice and
    // the current moment product (mountView parks the other host). At 4 panes both are
    // separate slots, so this only fires for the ≤2 case. The moment target is the
    // product currently loaded in the pipeline, else the order-0 seed (empty state).
    if (m_paneCount <= 2) {
        int twoDSlot = -1;
        for (int i = 0; i < 4; ++i)
            if (m_slots[i].view.kind == ViewId::Slice2D
                || m_slots[i].view.kind == ViewId::Product) {
                twoDSlot = i;
                if (m_slots[i].frame && m_slots[i].frame->isVisible())
                    break;
            }
        if (twoDSlot >= 0) {
            // Toggling to Moment shows the most recently computed moment (else the loaded
            // pipeline product, else the order-0 seed → its empty state).
            QString momentId = m_lastComputedMomentProductId;
            if (momentId.isEmpty())
                momentId = m_momentPipelineProductId;
            if (momentId.isEmpty())
                momentId = this->scopedProductId(u"moment0"_s);
            m_slots[twoDSlot].view = slice ? PaneView{ ViewId::Slice2D, {} }
                                           : PaneView{ ViewId::Product, momentId };
            clearViewFromOtherSlots(twoDSlot);
            mountView(twoDSlot);
            refreshPaneChrome();
        }
    }

    if (slice) {
        ui->labelImg->setText(u"Slice:"_s);
        auto *sliceImage = vtkImageData::SafeDownCast(
                this->remoteSliceDisplaySource->GetOutputDataObject(0));
        imgForStats = sliceImage;
        if (sliceImage) {
            sliceImage->GetScalarRange(imgRange);
        } else {
            imgRange[0] = 0.;
            imgRange[1] = 0.;
        }
    } else {
        ui->labelImg->setText(u"Moment Map:"_s);
        auto *momentImage = vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
        imgForStats = momentImage;
        if (momentImage) {
            momentImage->GetScalarRange(imgRange);
        } else {
            imgRange[0] = 0.;
            imgRange[1] = 0.;
        }
    }

    ui->lineImgMin->setText(fmtStat(imgRange[0]));
    ui->lineImgMax->setText(fmtStat(imgRange[1]));
    double mean, rms;
    computeImageStats(imgForStats, mean, rms);
    ui->lineImgMean->setText(fmtStat(mean));
    this->updateSliceStatsCaption();
    ui->lineImgRms->setText(fmtStat(rms));
    if (auto *win = this->active2dWin())
        this->coordinate->SetViewport(win->GetRenderers()->GetFirstRenderer());
    if (this->probeModeActive && this->probeValid) {
        this->refreshProbeOverlay();
        auto *currentImage = slice
                ? vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0))
                : vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
        this->updateProbeReadout(currentImage);
    }
    if (this->regionMode != RegionMode::None && this->regionValid) {
        this->refreshRegionOverlay();
    }
    this->refreshRegionListOverlay();
    if (this->pvModeActive && this->pvValid) {
        this->refreshPvOverlay();
    }
    // Keep the 2D sidebar in sync with the active mode.
    m_uiAssembler->sync2dModeSidebar(slice);
    this->update2dModeVisibility(slice);
    this->updateInfoStatsPage();
    this->layout2dPaneFor(slice, /*force=*/true);   // re-letterbox the newly-shown 2-D window
    if (auto *win = this->active2dWin())
        win->Render();
}

void vtkWindowCube::changeCubeRender()
{
    qDebug().noquote()
            << QStringLiteral("[remote-iso] changeCubeRender triggered checked=%1")
                       .arg(ui->actionIsosurface->isChecked());
    // Linked views: mirror the Volume↔Isosurface choice to linked peers (gated by
    // the master; suppressed when this switch is itself a linked-driven update).
    if (this->m_linkViews && !this->m_applyingLinkedUpdate)
        this->broadcastLinkedRenderMode();
    // A surface left hidden by a swap is of the data before it: nothing to show or wait for.
    if (this->m_isoStale)
        this->discardIsosurface();
    if (ui->actionIsosurface->isChecked()) {
        this->scheduleIsosurfaceRecompute();
        // The surface held stays (the volume only stands in where there is none yet).
        this->setCubeRenderModeLocally(true);
        qDebug().noquote()
                << QStringLiteral("[remote-iso] waiting for mesh, volume shown only if no surface yet");
        ui->vtkCube->renderWindow()->Render();
        this->updateInfoStatsPage();
        return;
    }
    this->setCubeRenderModeLocally(false);
    ui->vtkCube->renderWindow()->Render();
    this->updateInfoStatsPage();
}

// ── Copilot actions ──────────────────────────────────────────────────────────

// Set the Volume/Isosurface actions to `iso` without firing their handlers and
// run the representation switch (mirrors applyLinkedRenderMode's local part).
void vtkWindowCube::setCopilotRenderMode(bool iso)
{
    if (!ui->actionIsosurface || ui->actionIsosurface->isChecked() == iso)
        return;
    {
        QSignalBlocker bIso(ui->actionIsosurface);
        QSignalBlocker bVol(ui->actionVolume);
        ui->actionIsosurface->setChecked(iso);
        if (ui->actionVolume) ui->actionVolume->setChecked(!iso);
    }
    // The blocked actionIso/Volume::toggled handlers normally keep the sidebar in
    // sync (the Volume/Iso segment + the volume-mode card visibility) — replicate.
    if (this->m_uiAssembler) {
        if (auto *c = this->m_uiAssembler->renderModeCombo()) {
            const QSignalBlocker b(c);
            c->setCurrentIndex(iso ? 0 : 1);
        }
    }
    this->updateVolumeModeVisibility(!iso);
    this->changeCubeRender();
}

void vtkWindowCube::applyCopilotBlendMode(int idx)
{
    this->applyVolumeBlendMode(idx);
    if (this->m_uiAssembler)
        this->m_uiAssembler->syncVolumeModeSidebar(idx);
    const QSignalBlocker b1(this->m_actionComposite);
    const QSignalBlocker b2(this->m_actionMIP);
    const QSignalBlocker b3(this->m_actionMinIP);
    if (this->m_actionComposite) this->m_actionComposite->setChecked(idx == 0);
    if (this->m_actionMIP) this->m_actionMIP->setChecked(idx == 1);
    if (this->m_actionMinIP) this->m_actionMinIP->setChecked(idx == 2);
}

void vtkWindowCube::applyCopilotActions(const QList<QJsonObject> &actions)
{
    if (actions.isEmpty())
        return;
    // Distinguish REVERSIBLE display directives (colormap/threshold/render/blend/
    // channel/camera) from products/hand-offs (compute_moment, show_sources,
    // pin_spectrum) that create their own removable output. Only snapshot + offer
    // Undo when the batch actually changes reversible display state, so pinning a
    // spectrum or opening source-finding can't later revert unrelated manual edits.
    bool hasReversible = false;
    for (const QJsonObject &a : actions) {
        const QString t = a.value(u"type"_s).toString();
        if (t == u"set_colormap"_s || t == u"set_threshold"_s || t == u"set_render_mode"_s
            || t == u"set_blend_mode"_s || t == u"goto_channel"_s || t == u"reset_camera"_s) {
            hasReversible = true;
            break;
        }
    }
    if (hasReversible) {
        // Snapshot the affected display state ONCE before the batch, so Undo can
        // restore it (display-only, reversible).
        this->m_copilotUndo = CopilotSnapshot{};
        this->m_copilotUndo.valid = true;
        // Edit ▸ Undo becomes available exactly when there is something to go
        // back to, so the menu never offers an action that would do nothing.
        if (m_actUndoCopilot)
            m_actUndoCopilot->setEnabled(true);
        this->m_copilotUndo.colormap = this->m_activeColorMapName;
        // In full: the field's text is rounded.
        this->m_copilotUndo.threshold = ui->lineThreshold && !ui->lineThreshold->text().isEmpty()
                ? QString::number(ui->lineThreshold->value(), 'g', QLocale::FloatingPointShortest)
                : QString();
        this->m_copilotUndo.isosurface = ui->actionIsosurface && ui->actionIsosurface->isChecked();
        this->m_copilotUndo.blendMode = this->m_volumeBlendMode;
        this->m_copilotUndo.channel0 = ui->spinSlice ? ui->spinSlice->value() - 1 : 0;
    } else {
        // A products/hand-off-only batch (pin_spectrum / show_sources / moment):
        // invalidate any earlier snapshot so the panel's "Undo latest change"
        // can't revert an OLDER reversible edit — the latest change isn't one
        // this mechanism reverts.
        this->m_copilotUndo = CopilotSnapshot{};
    }
    // Capture the camera only if this batch resets it, so Undo of a non-camera
    // batch won't clobber the user's own camera moves.
    bool batchResetsCamera = false;
    for (const QJsonObject &a : actions)
        if (a.value(u"type"_s).toString() == u"reset_camera"_s) { batchResetsCamera = true; break; }
    if (batchResetsCamera && ui->vtkCube && ui->vtkCube->renderWindow()) {
        if (auto *ren = ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()) {
            if (auto *cam = ren->GetActiveCamera()) {
                cam->GetPosition(this->m_copilotUndo.camPos);
                cam->GetFocalPoint(this->m_copilotUndo.camFoc);
                cam->GetViewUp(this->m_copilotUndo.camUp);
                this->m_copilotUndo.camScale = cam->GetParallelScale();
                this->m_copilotUndo.cameraCaptured = true;
            }
        }
        if (this->m_rtView && this->m_renderStack
            && this->m_renderStack->currentWidget() == this->m_rtView)
            this->m_copilotUndo.rayCamera = visivo::remote::resampledCamera(
                    this->m_rtView->camera(),
                    this->m_rtFromRemote ? CubeLodGeometry::Sampling{} : this->m_displaySampling,
                    {});
    }

    std::optional<double> batchThreshold;   // a threshold set in this batch, not yet in a MinIP switch
    for (const QJsonObject &a : actions) {
        const QString type = a.value(u"type"_s).toString();
        if (type == u"set_colormap"_s) {
            const QString want = a.value(u"name"_s).toString().trimmed();
            // The backend emits free-form / lowercase names; match the app's
            // colormap registry case-insensitively.
            QString matched;
            for (const std::string &n : ColorMaps::GetColorMapNames()) {
                const QString qn = QString::fromStdString(n);
                if (qn.compare(want, Qt::CaseInsensitive) == 0) { matched = qn; break; }
            }
            if (!matched.isEmpty())
                this->applyColorMapByName(matched);
        } else if (type == u"set_threshold"_s) {
            // The span the slider covers on the volume's scale.
            const auto [spanLo, spanHi] = this->thresholdSpan();
            const double v = std::clamp(a.value(u"value"_s).toDouble(), double(spanLo),
                                        double(spanHi));
            if (ui->lineThreshold) {
                this->m_userSetThreshold = true;
                ui->lineThreshold->setValue(v);
                this->thresholdLineChanged();
                // The copilot's threshold is a choice like the user's: MinIP's own when
                // that is the mode, else what a MinIP switch later in the batch takes
                // (the model may send the threshold before the blend mode).
                if (this->m_volumeBlendMode == visivo::volramp::kMinIntensityBlend)
                    this->m_minipThreshold.userSet(v);
                else
                    batchThreshold = v;
            }
        } else if (type == u"set_render_mode"_s) {
            this->setCopilotRenderMode(a.value(u"mode"_s).toString().compare(
                    u"isosurface"_s, Qt::CaseInsensitive) == 0);
        } else if (type == u"set_blend_mode"_s) {
            const QString m = a.value(u"mode"_s).toString().toLower();
            const int blend = m == u"mip"_s ? 1 : m == u"minip"_s ? 2 : 0;
            const bool intoMinIp = blend == visivo::volramp::kMinIntensityBlend
                    && this->m_volumeBlendMode != blend;
            this->applyCopilotBlendMode(blend);
            // A threshold set earlier in this batch was meant for the mode it asked for:
            // MinIP's, not the Composite one the switch leaves behind.
            if (intoMinIp && batchThreshold) {
                this->m_minipThreshold.userSet(*batchThreshold);
                this->applyThreshold(static_cast<float>(*batchThreshold));
            }
            batchThreshold.reset();
        } else if (type == u"goto_channel"_s) {
            this->requestRemoteSlice(this->clampRemoteSliceIndex(a.value(u"index"_s).toInt()));
        } else if (type == u"reset_camera"_s) {
            this->resetCameraFront();
        } else if (type == u"show_sources"_s) {
            // Not a reversible display change: hand off to the host to open the
            // SoFiA-2 source-find dialog for this cube and overlay the mask in 3D.
            emit this->sourceFinderRequested();
        } else if (type == u"pin_spectrum"_s) {
            // The backend already extracted the spectrum at the position (no
            // viewer coordinate math): pin the axis+values as a 1-D product.
            const QJsonArray axis = a.value(u"axis"_s).toArray();
            const QJsonArray vals = a.value(u"values"_s).toArray();
            // Require a matching axis (or none); preserve blank channels sent as
            // JSON null as NaN so the profile shows gaps, not spurious zeros.
            const bool axisOk = axis.isEmpty() || axis.size() == vals.size();
            if (!vals.isEmpty() && axisOk) {
                const double kNaN = std::numeric_limits<double>::quiet_NaN();
                QVector<double> key, values;
                key.reserve(axis.size());
                values.reserve(vals.size());
                for (const QJsonValue &v : axis) key.append(v.isDouble() ? v.toDouble() : kNaN);
                for (const QJsonValue &v : vals) values.append(v.isDouble() ? v.toDouble() : kNaN);
                const int px = a.value(u"pixel_x"_s).toInt();
                const int py = a.value(u"pixel_y"_s).toInt();
                const QString xLabel = this->spectralAxisTitle().isEmpty()
                        ? u"Spectral axis"_s : this->spectralAxisTitle();
                const QString pid = this->addSpectrumProduct(
                        u"Copilot Spectrum"_s,
                        QStringLiteral("copilotspec_%1_%2").arg(px).arg(py),
                        QStringLiteral("Spectrum @ (%1, %2)").arg(px).arg(py),
                        key, values, xLabel, this->intensityAxisLabel(), {});
                // fit=true → overlay a Gaussian fit on the pinned profile, reusing
                // the ProfileWidget's own backend fit machinery (which draws the
                // model curve). Fit the VISIBLE pane now showing this product —
                // prefer the just-activated target, and never a hidden/parked
                // duplicate (which could hold stale cached data).
                if (a.value(u"fit"_s).toBool() && !pid.isEmpty()) {
                    auto paneShowsPid = [&](int i) {
                        return i >= 0 && i < 4 && m_slots[i].frame
                                && m_slots[i].frame->isVisible()
                                && m_slots[i].view.kind == ViewId::Product
                                && m_slots[i].view.productId == pid && m_paneSpectra[i];
                    };
                    int fitSlot = paneShowsPid(m_activePane) ? m_activePane : -1;
                    if (fitSlot < 0)
                        for (int i = 0; i < 4; ++i)
                            if (paneShowsPid(i)) { fitSlot = i; break; }
                    if (fitSlot >= 0) {
                        m_paneSpectra[fitSlot]->fitGaussianNow();
                    } else {
                        // …or the plot of the spectrum row that draws it as its main curve.
                        for (const RowPlot &rp : std::as_const(m_rowPlots))
                            if (rp.view && rp.primary == pid) {
                                rp.view->fitGaussianNow();
                                break;
                            }
                    }
                }
            }
        } else if (type == u"compute_moment"_s && this->momentController) {
            // Compute AND display a moment product (added to Session Data) via the
            // same worker/registration as the dialog — headless. Not part of the
            // display Undo (it creates a product the user can remove separately).
            // Only override a Config default when the directive carries the key,
            // so an omitted mask/threshold keeps the dialog's defaults.
            MomentMapController::Config cfg;   // defaults: mask on, auto threshold
            cfg.order = a.value(u"order"_s).toInt(0);
            const int depth = std::max(1, this->remoteSliceCount());
            // Omitted channel bounds → the full cube; explicit bounds are used as
            // given (a single-channel start==end is respected).
            cfg.channelStart = a.contains(u"channel_start"_s) ? a.value(u"channel_start"_s).toInt() : 0;
            cfg.channelEnd = a.contains(u"channel_end"_s) ? a.value(u"channel_end"_s).toInt() : depth - 1;
            if (a.contains(u"mask_enabled"_s)) cfg.maskEnabled = a.value(u"mask_enabled"_s).toBool();
            if (a.contains(u"threshold_value"_s)) cfg.thresholdValue = a.value(u"threshold_value"_s).toDouble();
            if (a.contains(u"threshold_auto"_s)) cfg.thresholdAuto = a.value(u"threshold_auto"_s).toBool();
            // No threshold named: the same default as the dialog — 3σ of the
            // session's noise estimate when there is one, else Auto.
            if (cfg.maskEnabled && this->m_noiseSigma > 0.0 && !a.contains(u"threshold_value"_s)
                && !a.contains(u"threshold_auto"_s)) {
                cfg.thresholdAuto = false;
                cfg.thresholdValue = 3.0 * this->m_noiseSigma;
                cfg.thresholdSource = u"3σ of the noise estimate, %1"_s.arg(this->m_noiseWhere);
            }
            this->momentController->startComputationHeadless(cfg);
        }
    }
    if (ui->vtkCube && ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
    this->statusBar()->showMessage(
            hasReversible
                    ? tr("Copilot applied %n visualisation change(s), Undo available.",
                         "", actions.size())
                    : tr("Copilot applied %n change(s).", "", actions.size()),
            6000);
}

void vtkWindowCube::undoCopilotActions()
{
    if (!this->m_copilotUndo.valid)
        return;
    const CopilotSnapshot s = this->m_copilotUndo;
    this->m_copilotUndo.valid = false;   // one-shot; a new batch re-snapshots
    if (m_actUndoCopilot)
        m_actUndoCopilot->setEnabled(false);

    this->setCopilotRenderMode(s.isosurface);   // representation first
    if (!s.colormap.isEmpty())
        this->applyColorMapByName(s.colormap);
    // The blend mode before the threshold: the snapshot's threshold was the one of its
    // mode, and the switch gives each mode its own (MinIP's start, the one left behind).
    this->applyCopilotBlendMode(s.blendMode);
    if (ui->lineThreshold && !s.threshold.isEmpty()) {
        this->m_userSetThreshold = true;
        ui->lineThreshold->setValue(s.threshold.toDouble());
        this->thresholdLineChanged();   // set by code: not an edit, so not MinIP's own
    }
    this->requestRemoteSlice(this->clampRemoteSliceIndex(s.channel0));
    if (s.cameraCaptured && ui->vtkCube && ui->vtkCube->renderWindow()) {
        if (auto *ren = ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()) {
            if (auto *cam = ren->GetActiveCamera()) {
                cam->SetPosition(s.camPos[0], s.camPos[1], s.camPos[2]);
                cam->SetFocalPoint(s.camFoc[0], s.camFoc[1], s.camFoc[2]);
                cam->SetViewUp(s.camUp[0], s.camUp[1], s.camUp[2]);
                cam->SetParallelScale(s.camScale);
                ren->ResetCameraClippingRange();
            }
        }
    }
    if (!s.rayCamera.isEmpty() && this->m_rtView && this->m_renderStack
        && this->m_renderStack->currentWidget() == this->m_rtView)
        this->m_rtView->setCamera(visivo::remote::resampledCamera(
                s.rayCamera, {},
                this->m_rtFromRemote ? CubeLodGeometry::Sampling{} : this->m_displaySampling));
    if (ui->vtkCube && ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
    this->statusBar()->showMessage(tr("Reverted the copilot's visualisation changes."), 4000);
}

void vtkWindowCube::changeCubeColor()
{
    if (this->viewingIsosurface() && this->isoLevelsActive()) {
        // Each surface has its own colour: the levels editor sets them.
        this->showIsoLevelsTool();
    } else if (this->viewingIsosurface()) {
        double rgb[3];
        this->currentIsosurfaceActor->GetProperty()->GetColor(rgb);

        QColor color;
        color.setRgbF(rgb[0], rgb[1], rgb[2]);
        // The surface may be swapped while the sheet is up: look it up again after.
        const QPointer<vtkWindowCube> self(this);
        const QColor selected = visivo::runColourSheet(this, color, u"Surface colour"_s);
        if (self && selected.isValid() && this->viewingIsosurface()
            && this->currentIsosurfaceActor) {
            this->currentIsosurfaceActor->GetProperty()->SetColor(selected.redF(),
                                                                  selected.greenF(),
                                                                  selected.blueF());
            this->m_isoSingleColour = selected;
            this->pushIsoColourToRemote();
            ui->vtkCube->renderWindow()->Render();
        }
    } else {
        const auto names = ColorMaps::GetColorMapNames();
        QStringList items;
        items.reserve(names.size());
        std::transform(names.cbegin(), names.cend(), std::back_inserter(items),
                       [](const std::string &name) { return QString::fromStdString(name); });

        const int idxCurrent = items.indexOf(this->volumeColorTransferFunction->GetObjectName());
        bool ok{ };
        const QString palette =
                QInputDialog::getItem(this, u"Select Color Map"_s, u"Color map:"_s, items,
                                      idxCurrent, false, &ok);
        if (ok && !palette.isEmpty()) {
            // Delegate full LUT application (updates slice, moment, and volume CTF).
            this->applyColorMapByName(palette);
            // Sync the sidebar combo so the two paths stay consistent.
            if (m_uiAssembler) {
                if (auto *c = m_uiAssembler->lutCombo())
                    visivo::colourmap::show(c, palette);
            }
        }
    }
}







void vtkWindowCube::renderImage()
{
    this->active2dWin()->Render();
}

void vtkWindowCube::startAsyncIsosurface(double isoValue)
{
    // The surfaces at the levels when there are some (issue #526), else the one
    // at the threshold.
    const QVector<double> levels = visivo::isolevels::values(this->m_isoLevels);
    // Through the mask the volume is drawn through, so the surface is of the
    // same voxels, as in a remote session.
    const bool throughMask = this->defaultMaskDrawsLocally();
    if (this->remoteIsosurfaceRequestInFlight
        && std::fabs(this->inFlightRemoteIsosurfaceThreshold - isoValue) < 1e-9
        && this->m_isoInFlightLevels == levels && this->m_isoThroughMask == throughMask) {
        qDebug().noquote()
                << QStringLiteral("[remote-iso] skipping duplicate in-flight threshold=%1")
                           .arg(isoValue, 0, 'g', 12);
        return;
    }

    const int requestId = ++this->currentIsosurfaceRequestId;
    qDebug().noquote()
            << QStringLiteral("[remote-iso] startAsyncIsosurface requestId=%1 threshold=%2")
                       .arg(requestId)
                       .arg(isoValue, 0, 'g', 12);
    this->showPersistentStatusMessage(u"Computing isosurface..."_s);
    const visivo::defmask::GridMask mask =
            throughMask ? this->defaultMaskGrid() : visivo::defmask::GridMask{};

    {
        const std::array<int, 6> fullExtent = { 0,
                                                std::max(0, this->remoteDatasetWidth - 1),
                                                0,
                                                std::max(0, this->remoteDatasetHeight - 1),
                                                0,
                                                std::max(0, this->remoteDatasetDepth - 1) };
        const bool roiSubvolumeActive = this->usingHighResCube && this->currentRemoteRoi != fullExtent;
        if (roiSubvolumeActive) {
            if (this->isosurfaceWatcher.isRunning()) {
                this->m_isoRerunPending = true;   // started when this one ends
                return;
            }
            auto *source = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
            if (!source) {
                this->discardIsosurface();   // nothing to compute from: the volume stands in
                return;
            }

            vtkSmartPointer<vtkImageData> data = vtkSmartPointer<vtkImageData>::New();
            data->DeepCopy(source);
            this->m_isoThroughMask = throughMask;
            const CubeLodGeometry::Sampling display = this->m_displaySampling;
            const float invisible = static_cast<float>(this->currentCubeInvisibleSentinel);
            qDebug().noquote()
                    << QStringLiteral("[remote-iso] using loaded ROI/subvolume block for isosurface roi=%1..%2,%3..%4,%5..%6")
                               .arg(this->currentRemoteRoi[0])
                               .arg(this->currentRemoteRoi[1])
                               .arg(this->currentRemoteRoi[2])
                               .arg(this->currentRemoteRoi[3])
                               .arg(this->currentRemoteRoi[4])
                               .arg(this->currentRemoteRoi[5]);
            this->isosurfaceWatcher.setFuture(
                    QtConcurrent::run([data, isoValue, requestId, levels, mask, display, invisible]() {
                        maskImage(data, mask, display, invisible);
                        return computeIsosurface(data, isoValue, requestId, levels);
                    }));
            return;
        }

        ++this->activeRemoteIsosurfaceRequests;
        this->remoteIsosurfaceRequestInFlight = true;
        this->inFlightRemoteIsosurfaceThreshold = isoValue;
        this->m_isoInFlightLevels = levels;
        this->m_isoThroughMask = throughMask;
        auto *watcher = new QFutureWatcher<AsyncIsosurfaceResult>(this);
        watcher->setProperty("requestId", requestId);
        watcher->setProperty("isoValue", isoValue);
        QObject::connect(watcher, &QFutureWatcher<AsyncIsosurfaceResult>::finished, this,
                         [this, watcher]() {
                             --this->activeRemoteIsosurfaceRequests;
                             const auto result = watcher->result();
                             const int requestId = watcher->property("requestId").toInt();
                             const double isoValue = watcher->property("isoValue").toDouble();
                             if (std::fabs(this->inFlightRemoteIsosurfaceThreshold - isoValue) < 1e-9
                                 && requestId == this->currentIsosurfaceRequestId) {
                                 this->remoteIsosurfaceRequestInFlight = false;
                                 this->inFlightRemoteIsosurfaceThreshold =
                                         std::numeric_limits<double>::quiet_NaN();
                                 this->m_isoInFlightLevels.clear();
                             }
                             watcher->deleteLater();

                             if (requestId != this->currentIsosurfaceRequestId) {
                                 if (this->activeRemoteIsosurfaceRequests == 0) {
                                     this->clearPersistentStatusMessage();
                                 }
                                 return;
                             }

                             if (!result.mesh || result.mesh->GetNumberOfPoints() == 0) {
                                 this->persistentStatusActive = false;
                                 this->statusMessageClearTimer.stop();
                                 this->statusBar()->showMessage(result.errorMessage.isEmpty()
                                                                        ? u"Remote isocontour is empty."_s
                                                                        : result.errorMessage);
                                 this->discardIsosurface();
                                 this->setCubeRenderModeLocally(false);
                                 ui->actionVolume->setChecked(true);
                                 ui->vtkCube->renderWindow()->Render();
                                 return;
                             }

                             this->applyIsosurfaceResult(result);
                             this->clearPersistentStatusMessage();
                         });
        watcher->setFuture(QtConcurrent::run(&fetchRemoteIsosurface, this->remoteBackendUrl,
                                             this->remoteDatasetId, isoValue, requestId,
                                             this->remoteSessionId, this->remoteBackendToken,
                                             levels, mask));
    }
}

void vtkWindowCube::scheduleIsosurfaceRecompute()
{
    this->isosurfaceDebounceTimer.start(150);
}

// ── Cutting plane visibility / opacity ──────────────────────────────────────
void vtkWindowCube::setCuttingPlaneOpacity(double opacity)
{
    if (!this->remoteCuttingPlaneActor) {
        return;
    }
    opacity = std::clamp(opacity, 0.0, 1.0);
    this->remoteCuttingPlaneActor->GetProperty()->SetOpacity(opacity);
    // Edge stays visible even at opacity 0 so the plane location is still
    // identifiable; toggle SetVisibility(0) via the Show Cutting Plane action
    // to hide it entirely.
    if (ui->vtkCube->renderWindow()) {
        ui->vtkCube->renderWindow()->Render();
    }
}

// ── Slice animation (play / pause through spectral axis) ────────────────────
void vtkWindowCube::setSliceAnimationActive(bool active)
{
    if (active) {
        this->animationDirection = +1;
        this->sliceAnimationTimer.start(std::max(1, 1000 / this->animationFps));
    } else {
        this->sliceAnimationTimer.stop();
    }
}

void vtkWindowCube::advanceSliceAnimation()
{
    if (!ui->spinSlice) {
        return;
    }
    const int minIndex = ui->spinSlice->minimum();
    const int maxIndex = ui->spinSlice->maximum();
    if (maxIndex <= minIndex) {
        return;
    }
    int next = ui->spinSlice->value() + this->animationDirection;
    if (next > maxIndex) {
        switch (this->animationMode) {
        case AnimationMode::Loop:   next = minIndex; break;
        case AnimationMode::Bounce: this->animationDirection = -1; next = maxIndex - 1; break;
        case AnimationMode::Once:
            next = maxIndex;
            this->sliceAnimationTimer.stop();
            if (this->actionPlaySlices) {
                this->actionPlaySlices->setChecked(false);
            }
            break;
        }
    } else if (next < minIndex) {
        // Only reachable in Bounce mode.
        this->animationDirection = +1;
        next = minIndex + 1;
    }
    const int target = std::clamp(next, minIndex, maxIndex);
    ui->spinSlice->setValue(target);

    // Fetch NOW, past the debounce. setValue() lands in updateSlice(), which
    // moves the cutting plane straight away but defers the fetch by 300 ms — and
    // restarts that timer on every change. At anything above ~3 fps the next
    // tick re-arms it before it fires, so the timer never fires at all: the
    // plane slid through the cube in the 3-D view while the 2-D slice and the
    // texture on the plane stayed on the frame where playback started.
    // updateSlice()'s own comment says the animation tick is one of the paths
    // that should bypass the debounce; it just was not doing it.
    //
    // Safe to call every tick: requestRemoteSlice() applies a cached slice
    // immediately and drops a request for one already in flight, so a fast
    // animation over a cached range costs nothing and over an uncached one
    // issues each fetch once.
    this->remoteSliceDebounceTimer.stop();
    this->requestRemoteSlice(target - 1);
}

// ── 3D WCS axes (vtkCubeAxesActor) ──────────────────────────────────────────
void vtkWindowCube::apply3dWcsAxesVisibility(bool visible)
{
    auto *renderer = ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()
            : nullptr;
    if (!renderer) {
        return;
    }
    if (visible) {
        if (!this->wcs3dAxesActor) {
            this->wcs3dAxesActor = vtkSmartPointer<vtkCubeAxesActor>::New();
            this->wcs3dAxesActor->SetCamera(renderer->GetActiveCamera());
            // Show only the X/Y/Z labels, ticks and minor ticks; no inner grid
            // lines to keep the 3D view readable.
            this->wcs3dAxesActor->XAxisMinorTickVisibilityOff();
            this->wcs3dAxesActor->YAxisMinorTickVisibilityOff();
            this->wcs3dAxesActor->ZAxisMinorTickVisibilityOff();
            this->wcs3dAxesActor->SetFlyModeToOuterEdges();
            // The actor hides labels of axes it judges far or oblique, which dropped the
            // spectral axis' numbers; the end-on rule below is the one that decides.
            this->wcs3dAxesActor->SetEnableDistanceLOD(false);
            this->wcs3dAxesActor->SetEnableViewAngleLOD(false);
        }
        // The spectral axis, seen end-on from the default view, would be drawn as a
        // clump of short diagonal marks: it is left out until the cube is turned.
        if (this->m_wcs3dAxesRenderer.GetPointer() != renderer) {
            if (this->m_wcs3dAxesRenderer && this->m_wcs3dAxesStartTag != 0)
                this->m_wcs3dAxesRenderer->RemoveObserver(this->m_wcs3dAxesStartTag);
            this->m_wcs3dAxesRenderer = renderer;
            this->m_wcs3dAxesStartTag = renderer->AddObserver(
                    vtkCommand::StartEvent, this, &vtkWindowCube::hideEdgeOn3dWcsAxes);
        }
        this->refresh3dWcsAxes();
        if (!renderer->HasViewProp(this->wcs3dAxesActor)) {
            renderer->AddViewProp(this->wcs3dAxesActor);
        }
    } else if (this->wcs3dAxesActor && renderer->HasViewProp(this->wcs3dAxesActor)) {
        renderer->RemoveViewProp(this->wcs3dAxesActor);
    }
    if (ui->vtkCube->renderWindow()) {
        ui->vtkCube->renderWindow()->Render();
    }
}

void vtkWindowCube::hideEdgeOn3dWcsAxes()
{
    if (!this->wcs3dAxesActor || !this->m_wcs3dAxesRenderer
        || !this->m_wcs3dAxesRenderer->HasViewProp(this->wcs3dAxesActor))
        return;
    // An axis seen end-on is blanked, not switched off by its label visibility: VTK does not
    // draw the numbers of an axis whose labels were switched off and on again. A change of
    // what is shown rebuilds the labels (the range changes with every refresh).
    const std::array<bool, 3> shown = CubeAxesEdgeOn::shownAxes(
            this->wcs3dAxesActor, this->m_wcs3dAxesRenderer->GetActiveCamera());
    if (shown != this->m_wcs3dAxisShown) {
        this->m_wcs3dAxisShown = shown;
        this->refresh3dWcsAxes();
    }
}

void vtkWindowCube::refresh3dWcsAxesIfShown()
{
    if (!this->wcs3dAxesActor || !this->m_wcs3dAxesRenderer
        || !this->m_wcs3dAxesRenderer->HasViewProp(this->wcs3dAxesActor))
        return;
    this->refresh3dWcsAxes();
    if (auto *rw = ui->vtkCube->renderWindow())
        rw->Render();
}

void vtkWindowCube::refresh3dWcsAxes()
{
    if (!this->wcs3dAxesActor) {
        return;
    }
    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!cubeImage) {
        return;
    }
    double bounds[6];
    cubeImage->GetBounds(bounds);
    this->wcs3dAxesActor->SetBounds(bounds);

    // The box's own voxels: a preview spans its own samples, which stand for cube
    // voxels by its sampling, while the full-resolution or ROI cube is laid out in
    // the cube's own voxels. Clamped to the cube: a block-mean preview whose last
    // block is partial has its last sample placed as if the block were whole, past
    // n - 1.
    const int fullDims[3] = { this->remoteDatasetWidth, this->remoteDatasetHeight,
                              this->remoteDatasetDepth };
    const auto toCubeVoxel = [this, &fullDims](int axis, double b) {
        return std::clamp(this->displayToCube(b), 0.0, double(std::max(0, fullDims[axis] - 1)));
    };
    const double voxelLo[3] = { toCubeVoxel(0, bounds[0]), toCubeVoxel(1, bounds[2]),
                                toCubeVoxel(2, bounds[4]) };
    const double voxelHi[3] = { toCubeVoxel(0, bounds[1]), toCubeVoxel(1, bounds[3]),
                                toCubeVoxel(2, bounds[5]) };

    // Five labels per axis, read as the 2-D axes read theirs (BoxAxisTicks.h). The
    // actor spaces them end to end, so it is given the words and a range that only
    // has to be ascending: it could not place ticks on a descending RA range, and
    // drew one label at the corner. 0..4 makes exactly five ticks, one per label
    // (0..1 makes six, and VTK 9.3 then hands every tick the first label).
    const bool sky = this->remoteHasCelestialAxes() && !m_simulationVolume;
    // On the sky the two ends of an axis read a little differently on each side of the
    // box (meridians converge), so the labels belong to the edge that is drawn. VTK's
    // outer-edges mode moves the axes with the camera and does not say where they are, so
    // a sky box keeps its axes at the corner its labels were read at (the static triad:
    // RA along y = min, Dec along x = min); a box with no sky reads the same on every
    // edge and keeps them flying. The vector export draws its own edges and takes the
    // labels of the side it chose (m_wcs3dAxisLabels[axis][side]).
    // The actor rebuilds its labels only when its range changes.
    const double rangeTop = visivo::boxAxisRangeTop(++m_wcs3dRefreshCount);
    this->wcs3dAxesActor->SetFlyMode(sky ? vtkCubeAxesActor::VTK_FLY_STATIC_TRIAD
                                         : vtkCubeAxesActor::VTK_FLY_OUTER_EDGES);
    for (int axis = 0; axis < 3; ++axis) {
        QString title;
        std::array<QStringList, 2> sides;
        if (axis < 2 && sky) {
            // Through the file's projection (issue #741), in the frame shown.
            for (int side = 0; side < 2; ++side) {
                const visivo::BoxAxisValues values = visivo::boxSkyAxisValues(
                        axis, voxelLo[0], voxelHi[0], voxelLo[1], voxelHi[1],
                        [this](double x, double y, double &lon, double &lat) {
                            return this->remoteFrameSkyAt(x, y, lon, lat);
                        },
                        side == 1);
                QStringList labels;
                for (const double v : values.value)
                    labels << this->formatRemoteOverlayCoordinate(
                            axis, axis == 0 ? visivo::wrapLongitude(v) : v, values.span);
                sides[std::size_t(side)] = visivo::collapseRepeatedTickLabels(labels, values);
            }
            title = this->remoteOverlayAxisTitle(axis);
        } else if (axis == 2 && !m_simulationVolume) {
            // The spectral axis, in the window's spectral unit (WCS > Spectral Axis); a
            // plain Hz or m/s takes the prefix its numbers call for.
            const auto descriptor = this->spectralAxisDescriptor();
            const bool physical =
                    descriptor.physical && descriptor.kind != SpectralAxisKind::Channel;
            visivo::BoxAxisValues values =
                    visivo::boxLinearAxisValues(voxelLo[2], voxelHi[2], [&](double voxel) {
                        bool ok = false;
                        const double v = this->spectralAxisValue(voxel, &ok);
                        // A channel is counted from 1, as the slider counts it.
                        return physical && ok ? v : voxel + 1.0;
                    });
            const double largest = std::max(std::fabs(values.value.front()),
                                            std::fabs(values.value.back()));
            const visivo::BoxTickUnit unit = physical
                    ? visivo::boxSpectralTickUnit(descriptor.unit, largest)
                    : visivo::BoxTickUnit{ QString(), 1.0 };
            for (double &v : values.value)
                v *= unit.factor;
            values.span *= unit.factor;
            QStringList labels;
            for (const double v : values.value)
                labels << visivo::formatBoxLinearTick(v, values.span);
            sides[0] = sides[1] = visivo::collapseRepeatedTickLabels(labels, values);
            title = visivo::boxAxisTitle(descriptor.label, unit.unit);
        } else {
            // A simulation grid in its (physical) units, or an axis with no WCS.
            const visivo::BoxAxisValues values =
                    visivo::boxLinearAxisValues(voxelLo[axis], voxelHi[axis], [&](double voxel) {
                        return this->remoteVoxelToWcs(axis, voxel);
                    });
            QStringList labels;
            for (const double v : values.value)
                labels << visivo::formatBoxLinearTick(v, values.span);
            sides[0] = sides[1] = visivo::collapseRepeatedTickLabels(labels, values);
            title = this->remoteAxisTitle(axis);
        }
        if (title.isEmpty())
            title = u"Axis %1"_s.arg(axis + 1);
        m_wcs3dAxisTitle[std::size_t(axis)] = title;
        m_wcs3dAxisLabels[std::size_t(axis)] = sides;

        // An axis the view looks along carries no text and no ticks (see
        // hideEdgeOn3dWcsAxes and CubeAxesEdgeOn::setAxisFace, shared with the 3-D catalogue).
        CubeAxesEdgeOn::AxisFace face;
        face.title = title.toStdString();
        face.labels = vtkSmartPointer<vtkStringArray>::New();
        // On the triad RA, Dec and the spectral axis start at one corner: RA gives it up.
        const QStringList shown = sky && axis == 0 ? visivo::withoutCornerLabel(sides[0]) : sides[0];
        for (const QString &text : shown)
            face.labels->InsertNextValue(text.toStdString());
        CubeAxesEdgeOn::setAxisFace(this->wcs3dAxesActor, axis,
                                    m_wcs3dAxisShown[std::size_t(axis)], face, rangeTop);
    }
}

// ── 3D spectral picker ──────────────────────────────────────────────────────
void vtkWindowCube::install3dPickObserver()
{
    auto *iren = ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetInteractor()
            : nullptr;
    if (!iren || this->cube3dPickObserverTag != 0) {
        return;
    }
    // Both observers are PASSIVE: the trackball style grabs the interactor's focus
    // on the press, after which VTK delivers the release only to it and to passive
    // observers — an active observer never saw a single click. Passive observers
    // must not change anything, so they only note positions; the pick runs queued,
    // after VTK has finished with the event, and only for a click: the release
    // that ends a rotation is not a pick.
    auto press = vtkSmartPointer<vtkCallbackCommand>::New();
    press->SetClientData(this);
    press->SetCallback([](vtkObject *caller, unsigned long, void *clientData, void *) {
        auto *self = static_cast<vtkWindowCube *>(clientData);
        int p[2];
        static_cast<vtkRenderWindowInteractor *>(caller)->GetEventPosition(p);
        self->m_pick3dPressPos = { p[0], p[1] };
        self->m_pick3dDragged = false;
    });
    press->SetPassiveObserver(1);
    this->cube3dPickPressTag = iren->AddObserver(vtkCommand::LeftButtonPressEvent, press, 1.0);

    constexpr int kClickSlop = 4;   // device px; beyond it, at any point, is a drag
    auto move = vtkSmartPointer<vtkCallbackCommand>::New();
    move->SetClientData(this);
    move->SetCallback([](vtkObject *caller, unsigned long, void *clientData, void *) {
        auto *self = static_cast<vtkWindowCube *>(clientData);
        const std::array<int, 2> from = self->m_pick3dPressPos;
        if (from[0] < 0 || self->m_pick3dDragged)
            return;
        int p[2];
        static_cast<vtkRenderWindowInteractor *>(caller)->GetEventPosition(p);
        if (std::abs(p[0] - from[0]) > kClickSlop || std::abs(p[1] - from[1]) > kClickSlop)
            self->m_pick3dDragged = true;   // latched: coming back does not make it a click
    });
    move->SetPassiveObserver(1);
    this->cube3dPickMoveTag = iren->AddObserver(vtkCommand::MouseMoveEvent, move, 1.0);

    auto release = vtkSmartPointer<vtkCallbackCommand>::New();
    release->SetClientData(this);
    release->SetCallback([](vtkObject *caller, unsigned long, void *clientData, void *) {
        auto *self = static_cast<vtkWindowCube *>(clientData);
        int p[2];
        static_cast<vtkRenderWindowInteractor *>(caller)->GetEventPosition(p);
        const std::array<int, 2> pos{ p[0], p[1] };
        const std::array<int, 2> from = self->m_pick3dPressPos;
        const bool dragged = self->m_pick3dDragged;
        self->m_pick3dPressPos = { -1, -1 };
        self->m_pick3dDragged = false;
        if (from[0] < 0 || dragged || std::abs(pos[0] - from[0]) > kClickSlop
            || std::abs(pos[1] - from[1]) > kClickSlop)
            return;
        QPointer<vtkWindowCube> guard(self);
        QTimer::singleShot(0, self, [guard, pos]() {
            if (guard && guard->actionPickSpectrum3d && guard->actionPickSpectrum3d->isChecked())
                guard->handle3dPickEvent(pos);
        });
    });
    release->SetPassiveObserver(1);
    this->cube3dPickObserverTag = iren->AddObserver(vtkCommand::LeftButtonReleaseEvent, release, 1.0);
}

void vtkWindowCube::remove3dPickObserver()
{
    auto *iren = ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetInteractor()
            : nullptr;
    if (iren && this->cube3dPickObserverTag != 0) {
        iren->RemoveObserver(this->cube3dPickObserverTag);
    }
    if (iren && this->cube3dPickPressTag != 0) {
        iren->RemoveObserver(this->cube3dPickPressTag);
    }
    if (iren && this->cube3dPickMoveTag != 0) {
        iren->RemoveObserver(this->cube3dPickMoveTag);
    }
    this->cube3dPickObserverTag = 0;
    this->cube3dPickPressTag = 0;
    this->cube3dPickMoveTag = 0;
    this->m_pick3dPressPos = { -1, -1 };
    this->m_pick3dDragged = false;
}

void vtkWindowCube::showPick3dMarker(const double world[3])
{
    auto *renderer = ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()
            : nullptr;
    if (!renderer)
        return;

    if (!m_pick3dMarkerActor) {
        // A sphere rather than a crosshair: the pick can land anywhere in the
        // volume, at any orientation, and a flat cross drawn in world space
        // disappears the moment you rotate away from it.
        auto sphere = vtkSmartPointer<vtkSphereSource>::New();
        sphere->SetThetaResolution(16);
        sphere->SetPhiResolution(16);
        auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
        mapper->SetInputConnection(sphere->GetOutputPort());
        m_pick3dMarkerSource = sphere;
        m_pick3dMarkerActor = vtkSmartPointer<vtkActor>::New();
        m_pick3dMarkerActor->SetMapper(mapper);
        // Not pickable: it sits exactly where the user just clicked, so the very
        // next click would hit the marker instead of the data under it.
        m_pick3dMarkerActor->PickableOff();
        auto *prop = m_pick3dMarkerActor->GetProperty();
        prop->SetColor(0.02, 0.54, 0.75);      // brand blue, as the rest of the chrome
        prop->SetAmbient(0.9);                 // readable against a dark volume
        prop->SetDiffuse(0.2);
        renderer->AddActor(m_pick3dMarkerActor);
    }

    // Size it from the cube, not in absolute units: a marker fixed at N world
    // units is invisible on a big cube and swallows a small one.
    double radius = 1.0;
    if (auto *img = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0))) {
        double b[6];
        img->GetBounds(b);
        const double diag = std::sqrt((b[1] - b[0]) * (b[1] - b[0])
                                      + (b[3] - b[2]) * (b[3] - b[2])
                                      + (b[5] - b[4]) * (b[5] - b[4]));
        if (diag > 0.)
            radius = 0.012 * diag;
    }
    m_pick3dMarkerSource->SetRadius(radius);
    m_pick3dMarkerSource->SetCenter(world[0], world[1], world[2]);
    m_pick3dMarkerCubeVoxel = { this->displayToCube(world[0]), this->displayToCube(world[1]),
                                this->displayToCube(world[2]) };
    m_pick3dMarkerSource->Modified();
    m_pick3dMarkerActor->VisibilityOn();
    ui->vtkCube->renderWindow()->Render();
}

void vtkWindowCube::refreshPick3dMarkerAfterDisplaySwap()
{
    if (!m_pick3dMarkerActor || !m_pick3dMarkerActor->GetVisibility())
        return;
    const std::array<double, 3> voxel = m_pick3dMarkerCubeVoxel;
    const double world[3] = { this->cubeToDisplay(voxel[0]), this->cubeToDisplay(voxel[1]),
                              this->cubeToDisplay(voxel[2]) };
    this->showPick3dMarker(world);   // the radius follows the new cube too
}

void vtkWindowCube::hidePick3dMarker()
{
    if (m_pick3dMarkerActor) {
        m_pick3dMarkerActor->VisibilityOff();
        if (ui->vtkCube && ui->vtkCube->renderWindow())
            ui->vtkCube->renderWindow()->Render();
    }
}

int vtkWindowCube::channelAtWorldZ(double worldZ) const
{
    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!cubeImage)
        return -1;
    int extent[6];
    double origin[3], spacing[3];
    cubeImage->GetExtent(extent);
    cubeImage->GetOrigin(origin);
    cubeImage->GetSpacing(spacing);
    if (!(std::fabs(spacing[2]) > 0.))
        return -1;
    const int z = static_cast<int>(std::lround(extent[4] + (worldZ - origin[2]) / spacing[2]));
    return (z < extent[4] || z > extent[5]) ? -1 : z;
}

bool vtkWindowCube::pickVolumeAlongRay(vtkRenderer *renderer, const int displayPos[2],
                                       double worldOut[3], int &channelOut) const
{
    // Resolve a click on the rendering to a voxel along the view ray.
    //
    // What makes a 3-D pick worth having is not sensitivity — MIP takes a
    // maximum and Composite blends, neither integrates, so neither beats the
    // channel maps on signal-to-noise. It is that a position-position-velocity
    // rendering makes COHERENT STRUCTURE ACROSS CHANNELS recognisable: a tail or
    // a warp is a connected tilted feature in (x, y, v) and a scatter of
    // unrelated blobs in any single channel. Having spotted one, the user should
    // be able to go straight from it to a spectrum.
    //
    // The criterion is read off the blend mode rather than invented. For MIP and
    // MinIP that IS the sample the pixel shows; Composite has no single
    // producing voxel, so there it is a stated convention — the front surface.
    // The walk lives in RayVoxelPick, free of VTK so it can be tested.
    //
    // The third axis is velocity, not depth, so what a ray crosses depends on
    // the camera: down the spectral axis it crosses channels and the maximum is
    // the line peak at that sky position; side-on it crosses sky positions at
    // roughly fixed velocity. Hence channelOut — the spectrum is always the full
    // spectrum at the hit (x, y), but which channel was hit is what lets the
    // user read it.
    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!renderer || !cubeImage)
        return false;

    RayVoxelPick::Grid grid;
    cubeImage->GetExtent(grid.extent);
    cubeImage->GetOrigin(grid.origin);
    cubeImage->GetSpacing(grid.spacing);
    if (!grid.valid())
        return false;

    // The ray: near-plane to far-plane through the clicked pixel.
    double near4[4], far4[4];
    renderer->SetDisplayPoint(displayPos[0], displayPos[1], 0.);
    renderer->DisplayToWorld();
    renderer->GetWorldPoint(near4);
    renderer->SetDisplayPoint(displayPos[0], displayPos[1], 1.);
    renderer->DisplayToWorld();
    renderer->GetWorldPoint(far4);
    if (!(std::fabs(near4[3]) > 0.) || !(std::fabs(far4[3]) > 0.))
        return false;
    double p0[3], p1[3];
    for (int a = 0; a < 3; ++a) {
        p0[a] = near4[a] / near4[3];
        p1[a] = far4[a] / far4[3];
    }

    using C = RayVoxelPick::Criterion;
    const C criterion = (this->m_volumeBlendMode == 1)   ? C::Maximum
                      : (this->m_volumeBlendMode == 2)   ? C::Minimum
                                                         : C::FirstAboveThreshold;
    // The threshold the OPACITY RAMP uses, not lowerBound — lowerBound is the
    // bottom of the data range, so it would stop the walk on the first voxel of
    // anything, including material the user has thresholded into invisibility.
    const double threshold = ui->lineThreshold->value();

    // Blanks arrive here as a finite sentinel below the visible minimum, put
    // there when the cube was sanitised. isfinite() lets them through, and for
    // MinIP they are the smallest thing on any ray that crosses one.
    const double visibleMin = this->currentCubeVisibleRange[0];

    // A refined view (issue #321) draws blocks of its own: the ray is walked
    // through them, on the fine grid inside the refined box and on the
    // preview's pieces elsewhere, so the hit is the voxel the user sees.
    if (this->m_lod && this->m_lod->active()) {
        const CubeLodPick::Result lodHit = this->m_lod->pickAlong(
                p0, p1, criterion, threshold, [visibleMin](double v) { return v < visibleMin; });
        if (!lodHit.hit)
            return false;
        std::copy(lodHit.voxel.world, lodHit.voxel.world + 3, worldOut);
        channelOut = std::max(0, static_cast<int>(std::lround(this->displayToCube(worldOut[2]))));
        return true;
    }

    const auto res = RayVoxelPick::along(
            grid, p0, p1, criterion, threshold,
            [cubeImage](int x, int y, int z) {
                return cubeImage->GetScalarComponentAsDouble(x, y, z, 0);
            },
            [visibleMin](double v) { return v < visibleMin; });
    if (!res.hit)
        return false;
    std::copy(res.world, res.world + 3, worldOut);
    channelOut = res.voxel[2];
    return true;
}

void vtkWindowCube::handle3dPickEvent(const std::array<int, 2> &eventPos)
{
    auto *iren = ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetInteractor()
            : nullptr;
    auto *renderer = ui->vtkCube->renderWindow()
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()
            : nullptr;
    if (!iren || !renderer || !this->remoteCuttingPlaneActor) {
        return;
    }

    int pos[2] = { eventPos[0], eventPos[1] };   // captured at the release (queued call)
    auto picker = vtkSmartPointer<vtkPropPicker>::New();
    // The hardware selector reads prop ids back from the colours drawn: never
    // through the occlusion pass, which darkens them.
    vtkSmartPointer<vtkRenderPass> pass = renderer->GetPass();
    renderer->SetPass(nullptr);
    const bool hitProp = (picker->Pick(pos[0], pos[1], 0., renderer) != 0);
    renderer->SetPass(pass);

    double world[3] = { 0., 0., 0. };
    bool haveWorld = false;
    bool planeHit = false;
    int rayChannel = -1;   // the channel the ray was picked AT, when it came from the volume

    if (hitProp && picker->GetViewProp() == this->remoteCuttingPlaneActor.GetPointer()) {
        // Clicked the cutting plane itself: the voxel is on the displayed slice.
        picker->GetPickPosition(world);
        haveWorld = true;
        planeHit = true;
    } else if (hitProp && this->isoSurfaceActors().contains(
                       vtkActor::SafeDownCast(picker->GetViewProp()))) {
        // Clicked the isosurface: the surface point IS the feature, exactly.
        picker->GetPickPosition(world);
        haveWorld = true;
        rayChannel = channelAtWorldZ(world[2]);
    } else if (m_show3dRendering && this->volumeLayerShown(renderer)
               && pickVolumeAlongRay(renderer, pos, world, rayChannel)) {
        // Clicked the volume — and only when the volume is actually the thing on
        // screen. Marching unconditionally meant that in isosurface mode, or with
        // the 3D rendering layer switched off, a click on empty space inside the
        // cube still returned a spectrum out of data nobody was being shown.
        haveWorld = true;
    }

    if (!haveWorld) {
        return;   // outline, axes, or empty space — nothing to pick
    }
    this->applySpectrumPick(world, planeHit, rayChannel, true);
}

void vtkWindowCube::applySpectrumPick(const double world[3], bool planeHit, int rayChannel,
                                      bool mark, int sliceChannel)
{
    // Map world XY (in cube-image coords) → voxel index on the current slice.
    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    if (!cubeImage) {
        return;
    }
    int extent[6];
    double origin[3], spacing[3];
    cubeImage->GetExtent(extent);
    cubeImage->GetOrigin(origin);
    cubeImage->GetSpacing(spacing);
    if (!(std::fabs(spacing[0]) > 0.) || !(std::fabs(spacing[1]) > 0.)
        || !(std::fabs(spacing[2]) > 0.)) {
        return;
    }
    // DATASET voxels, not image-local ones. A ROI subvolume is built with its
    // extent starting at zero and its ORIGIN set to the ROI's first voxel, so
    // the world coordinate already IS the dataset index — while
    // extent[0] + (world - origin)/spacing gives the index within the ROI. On a
    // ROI starting at channel 100, a hit seven planes in was being reported as
    // channel 8, with channel 8's velocity.
    int voxelX = static_cast<int>(std::lround(world[0] / spacing[0]));
    int voxelY = static_cast<int>(std::lround(world[1] / spacing[1]));
    // The channel the ray actually hit, when it hit the volume or the isosurface.
    // Falling back to the displayed slice would be a lie for a volume pick: the
    // feature you clicked may live nowhere near the channel currently on the
    // cutting plane, which is the whole reason for picking in 3-D.
    const int rayZ = static_cast<int>(std::lround(world[2] / spacing[2]));
    // Bounds are checked against the DATASET, since the indices are now dataset
    // ones: origin + extent gives the ROI's span in dataset voxels.
    const int dsX0 = static_cast<int>(std::lround(origin[0] / spacing[0])) + extent[0];
    const int dsX1 = static_cast<int>(std::lround(origin[0] / spacing[0])) + extent[1];
    const int dsY0 = static_cast<int>(std::lround(origin[1] / spacing[1])) + extent[2];
    const int dsY1 = static_cast<int>(std::lround(origin[1] / spacing[1])) + extent[3];
    // The cutting plane wears the whole full-resolution slice and reaches half
    // a cube pixel past the outer texel centres (cuttingPlane): a hit on it is
    // a pixel of the cube, inside or outside the displayed volume's box.
    const bool outside = planeHit
            ? (std::lround(this->displayToCube(world[0])) < 0
               || std::lround(this->displayToCube(world[0])) > this->remoteDatasetWidth - 1
               || std::lround(this->displayToCube(world[1])) < 0
               || std::lround(this->displayToCube(world[1])) > this->remoteDatasetHeight - 1)
            : (voxelX < dsX0 || voxelX > dsX1 || voxelY < dsY0 || voxelY > dsY1);
    if (outside) {
        this->statusBar()->showMessage(u"Pick outside cube bounds."_s, 1500);
        return;
    }
    // A preview is drawn in its own voxels: voxel i of it stands for cube
    // voxel i × stride (+ (stride - 1) / 2 for block means, #320). The probe
    // works in the cube's voxels (the slice is full resolution), so the pick
    // is converted, and its spectrum is the cube's line of sight, read on the
    // backend (updateProbePlot).
    const bool preview = this->m_displaySampling.scale > 1.0;
    int hitZ = rayZ;
    if (preview && planeHit) {
        // The cutting plane wears the FULL-resolution slice, its texel i
        // centred at cubeToDisplay(i) (visivo::regions::cuttingPlane): the
        // pixel is the texel under the hit, not a preview voxel.
        const auto texel = [this](double w, int count) {
            return std::clamp(static_cast<int>(std::lround(
                                      visivo::regions::planeToCube(w, this->m_displaySampling))),
                              0, std::max(0, count - 1));
        };
        voxelX = texel(world[0], this->remoteDatasetWidth);
        voxelY = texel(world[1], this->remoteDatasetHeight);
    } else if (preview) {
        // The hit itself, not the preview voxel it rounded to: a block mean's
        // centre is between cube voxels.
        const auto toCubeIndex = [this](double w, int count) {
            return std::clamp(static_cast<int>(std::lround(this->displayToCube(w))), 0,
                              std::max(0, count - 1));
        };
        voxelX = toCubeIndex(world[0], this->remoteDatasetWidth);
        voxelY = toCubeIndex(world[1], this->remoteDatasetHeight);
        hitZ = toCubeIndex(world[2], this->remoteDatasetDepth);
    }
    const int voxelZ = (rayChannel >= 0)
            ? this->clampRemoteSliceIndex(hitZ)
            : this->clampRemoteSliceIndex(sliceChannel >= 0 ? sliceChannel
                                                            : ui->spinSlice->value() - 1);

    this->probeValid = true;
    // updateProbePlot() early-returns if probeModeActive==false; the 3D pick is an explicit
    // request to see the spectrum, so flip the flag here (without setProbeModeActive(), which
    // would also flip the 2D cursor and disable region/PV — out of scope for 3D pick).
    this->probeModeActive = true;
    this->probeVoxel = { voxelX, voxelY, voxelZ };
    // #5b: render into the live spectrum PANE (create it if the tool wasn't already active),
    // update it UNFROZEN, THEN freeze so a later 2D hover doesn't overwrite the picked pixel.
    this->probeFrozen = false;
    this->startLiveSpectrum();
    auto *sliceImage =
            vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0));
    if (sliceImage) {
        this->updateProbeReadout(sliceImage);
    }
    this->updateProbePlot();     // updates the live pane with the picked voxel's spectrum
    this->probeFrozen = true;    // hold the pick
    // The header was written by updateProbePlot() while still unfrozen, so it read
    // "Live, hover the slice to track" over a pick that is in fact held.
    this->updateLiveSpectrumHeader();
    this->refreshProbeOverlay();
    if (this->sliceWin) {
        this->sliceWin->Render();
    }
    // Name the channel and its velocity. Which channel the ray hit is not
    // incidental: with the camera down the spectral axis it is the line peak at
    // that sky position, side-on it is wherever the ray crossed. The user has to
    // be told which, or the spectrum cannot be read.
    const QString where = (rayChannel >= 0)
            ? u"Spectrum at voxel (%1, %2); the ray hit channel %3 (%4)"_s
                      .arg(voxelX).arg(voxelY).arg(voxelZ + 1)
                      .arg(this->formatSpectralAxisValue(voxelZ))
            : u"Spectrum extracted at voxel (%1, %2), slice %3"_s
                      .arg(voxelX).arg(voxelY).arg(voxelZ + 1);
    this->statusBar()->showMessage(where, 6000);
    // The local scene is hidden while the backend draws the view: rendering it
    // for a marker nobody sees would upload the whole cube to the GPU.
    if (mark)
        this->showPick3dMarker(world);   // mark WHERE the click landed, in the 3-D view
    if (planeHit && preview) {
        // On the cutting plane the cube voxel is the slice texel under the
        // click, not the preview sample's cube voxel (showPick3dMarker's rule):
        // keep it, so the marker lands on it once the full cube is shown.
        m_pick3dMarkerCubeVoxel = { double(voxelX), double(voxelY), double(voxelZ) };
    }
}

void vtkWindowCube::updateCuttingPlaneOpacityRowVisibility()
{
    if (!m_layerRowCuttingPlaneOpacity && !m_layerRowCuttingPlaneColourMap)
        return;
    const ViewId kind =
            (m_activePane >= 0 && m_activePane < 4) ? m_slots[m_activePane].view.kind : ViewId::None;
    const bool planeOn = kind == ViewId::View3D && !raytracedShown() && actionShowCuttingPlane
            && actionShowCuttingPlane->isChecked();
    if (m_layerRowCuttingPlaneOpacity)
        m_layerRowCuttingPlaneOpacity->setVisible(planeOn);
    // Its colours follow the plane: nothing to pick while the plane is off.
    if (m_layerRowCuttingPlaneColourMap)
        m_layerRowCuttingPlaneColourMap->setVisible(planeOn);
}

void vtkWindowCube::setCuttingPlaneColorMap(const QString &name)
{
    if (name.isEmpty() || name == visivo::colourmap::moreMapsLabel())
        return;
    if (!this->m_sliceBackdropProductId.isEmpty()) {
        // The slice wears a map: this is the channels' colour map, which the plane shows and
        // the slice takes back with the channel.
        this->m_sliceLutNameBeforeBackdrop = name;
        vtkLookupTable *plane = this->m_planeColours.table();
        const double *r = plane->GetTableRange();
        LutScale::build(plane, name.toStdString(), this->m_sliceScaleBeforeBackdrop, r[0], r[1],
                        this->m_sliceGammaBeforeBackdrop);
        if (this->m_sliceInvertBeforeBackdrop)
            invertTable(plane);
        plane->Modified();
        if (this->m_effectiveRenderMode == RenderMode::Remote)
            this->sendRemoteRenderStateCommand(
                    { { u"type"_s, u"set_slice_lut"_s }, { u"name"_s, name } });
        this->refreshCuttingPlaneColours();
        return;
    }
    // The slice's own table, exactly as the 2-D Display sets it: the slice follows, and
    // so do the strips of the panes that show it.
    this->applySliceLutByName(name);
    if (this->sliceWin)
        this->sliceWin->Render();
    for (int slot = 0; slot < 4; ++slot)
        if (m_slots[slot].view.kind == ViewId::Slice2D)
            this->refreshPaneLutStrip(slot);
    this->updateDisplaySectionForActivePane();
}

void vtkWindowCube::syncCuttingPlaneLutPicker()
{
    if (!m_planeLutCombo)
        return;
    const QSignalBlocker block(m_planeLutCombo);
    // A map outside the curated six is a real entry on top, as in the 2-D Display.
    visivo::colourmap::show(m_planeLutCombo, this->channelLutName(), this->channelLutName());
}

void vtkWindowCube::refreshCuttingPlaneColours()
{
    if (this->m_volumeColorbar)
        this->updateVolumeBar();
    this->onSliceLutChanged();
}

void vtkWindowCube::refreshSliceBarTitle()
{
    if (this->m_sliceBar)
        this->m_sliceBar->setTitle(this->sliceTitle(this->volumeBarTitle()));
}

QString vtkWindowCube::sliceTitle(const QString &cubeTitle) const
{
    return visivo::valuetext::sliceBarTitle(
            this->m_sliceBackdropProductId,
            this->m_products2d.value(this->m_sliceBackdropProductId).unit, cubeTitle);
}

void vtkWindowCube::onSliceLutChanged()
{
    this->syncCuttingPlaneLutPicker();
    // The plane is textured by the slice's colours, which the 3-D view only picks up when
    // it draws: without this it showed the old ones until a click on it. Once per turn: a
    // change touches the table several times, and a channel step retunes its range.
    if (m_planeRenderPending || !this->actionShowCuttingPlane
        || !this->actionShowCuttingPlane->isChecked() || !ui->vtkCube)
        return;
    m_planeRenderPending = true;
    QTimer::singleShot(0, this, [this]() {
        m_planeRenderPending = false;
        if (this->remoteCuttingPlaneTexture)
            this->remoteCuttingPlaneTexture->Modified();
        if (ui->vtkCube && ui->vtkCube->isVisible() && ui->vtkCube->renderWindow())
            ui->vtkCube->renderWindow()->Render();
    });
}

void vtkWindowCube::apply3dRenderingVisibility()
{
    // Applied to BOTH props, not just the mounted one: the mode can change while
    // the layer is off, and the newly mounted prop has to come up hidden too.
    this->setVolumeLayerVisible(m_show3dRendering);
    for (vtkActor *surface : this->isoSurfaceActors())
        surface->SetVisibility(m_show3dRendering && !m_isoStale ? 1 : 0);
    this->refreshIsoLegend();
    this->refreshVolumeColorbar();
    this->updateDataStatePanel();
    if (ui->vtkCube && ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();

    // And the server, when it is the one drawing. Hiding only the local props
    // would leave the remote stream showing the rendering the user just turned
    // off, with no clue that the toggle had gone nowhere.
    QVariantMap m;
    m[u"type"_s] = u"set_show_rendering"_s;
    m[u"visible"_s] = m_show3dRendering;
    this->sendRemoteRenderStateCommand(m);
}

void vtkWindowCube::setCubeRenderModeLocally(bool isosurfaceMode)
{
    auto *renderer = ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer();
    if (!renderer) {
        return;
    }

    // Isosurface with no surface yet (the first switch, the mesh still being made) keeps
    // the volume up: an empty view reads as broken. Once there is a surface, even one
    // waiting for its recompute, the volume does not come back (applyCube3dMode).
    if (isosurfaceMode && !this->isosurfaceMeshHeld()) {
        isosurfaceMode = false;
    }

    this->m_isosurfaceDrawn = isosurfaceMode;
    this->applyIsoLevelStyle();   // depth peeling and the legend follow what is drawn

    if (isosurfaceMode) {
        // The first surface and, with several levels (issue #526), the others.
        for (vtkActor *surface : this->isoSurfaceActors()) {
            if (!renderer->HasViewProp(surface))
                renderer->AddActor(surface);
            surface->SetVisibility(m_show3dRendering && !m_isoStale ? 1 : 0);
        }
        if (this->currentIsosurfaceActor && renderer->HasViewProp(this->volume)) {
            renderer->RemoveViewProp(this->volume);
        }
    } else {
        for (vtkActor *surface : this->isoSurfaceActors()) {
            if (renderer->HasViewProp(surface))
                renderer->RemoveActor(surface);
        }
        if (!renderer->HasViewProp(this->volume)) {
            renderer->AddViewProp(this->volume);
        }
    }

    // Mirror to the remote renderer.
    QVariantMap cmd;
    cmd[u"type"_s] = u"set_cube_render_mode"_s;
    cmd[u"mode"_s] = isosurfaceMode ? u"isosurface"_s : u"volume"_s;
    this->sendRemoteRenderStateCommand(cmd);
    this->syncFieldVolumeVisibility();   // the fields' cast goes with the volume (issue #525)
    this->refreshVolumeColorbar();
    // The isosurface replaces the volume layer: a refined box goes with it.
    this->updateRefineBoxAction();
    // And the lighting acts in the one on screen (Composite volume or surface, #1002).
    this->refreshCinematicLighting();
    this->updateDataStatePanel();   // a sampled surface is named while it is drawn (#1124)
}

bool vtkWindowCube::isosurfaceMeshHeld() const
{
    return this->m_isoHeld && this->currentIsosurfaceActor != nullptr;
}

void vtkWindowCube::cancelIsosurfaceCompute()
{
    // Its answer is stale (another id) and its slot is free: whoever asks next is not
    // taken for a duplicate of it.
    ++this->currentIsosurfaceRequestId;
    this->remoteIsosurfaceRequestInFlight = false;
    this->inFlightRemoteIsosurfaceThreshold = std::numeric_limits<double>::quiet_NaN();
    this->m_isoInFlightLevels.clear();
}

void vtkWindowCube::discardIsosurface()
{
    // No surface to wait for (a failed or empty compute, a cube replaced, a swap made in
    // Volume mode): the surface leaves the scene, so the volume stands in again instead of
    // an empty view. The actor stays for its colour, which the next surface takes over.
    this->cancelIsosurfaceCompute();
    this->m_isoHeld = false;
    this->m_isoStale = false;
    this->m_isoDrawnValues.clear();
    if (ui->vtkCube && ui->vtkCube->renderWindow()) {
        if (auto *renderer = ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()) {
            if (this->currentIsosurfaceActor && renderer->HasViewProp(this->currentIsosurfaceActor))
                renderer->RemoveActor(this->currentIsosurfaceActor);
        }
    }
    this->removeIsoExtraActors();
    this->refreshIsoLegend();
    this->applyCube3dMode();
}

void vtkWindowCube::applyCube3dMode()
{
    // Called at the end of every path that touches the volume or its bar: a colour-map
    // change, Edit, a unit switch, a threshold, a swap of the data, Local/Remote. In
    // Isosurface mode none of them may show the volume (or the volume's bar) while a
    // surface is there, even for the moment before the next one arrives.
    this->refresh3dPaneLutStrips();   // the 3-D swatch is a Volume-mode control
    if (!ui->actionIsosurface || !ui->vtkCube || !ui->vtkCube->renderWindow())
        return;
    auto *renderer = ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer();
    if (!renderer)
        return;
    // Volume mode, nothing of Isosurface on screen: nothing to hold (the volume is put
    // up when the cube arrives).
    if (!ui->actionIsosurface->isChecked() && !this->m_isosurfaceDrawn)
        return;
    const bool drawSurface = ui->actionIsosurface->isChecked() && this->isosurfaceMeshHeld();
    // Already so: a threshold drag calls this at every step.
    if (this->m_isosurfaceDrawn == drawSurface && renderer->HasViewProp(this->volume) == !drawSurface)
        return;
    this->setCubeRenderModeLocally(ui->actionIsosurface->isChecked());
}

void vtkWindowCube::applyIsosurfaceResult(const AsyncIsosurfaceResult &result)
{
    if (!result.mesh || result.mesh->GetNumberOfPoints() == 0 || result.mesh->GetNumberOfPolys() == 0) {
        this->discardIsosurface();   // no surface to wait for: the volume stands in
        return;
    }
    // The isosurface fetch is async; if the representation was switched back to
    // Volume (by the user OR a linked-view update) while it was in flight, discard
    // the stale result instead of forcing this window back into isosurface mode.
    if (ui->actionIsosurface && !ui->actionIsosurface->isChecked()) {
        return;
    }

    vtkSmartPointer<vtkPolyData> displayMesh = result.mesh;

    double meshBounds[6];
    result.mesh->GetBounds(meshBounds);
    auto *cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    double cubeBounds[6] = { 0., 0., 0., 0., 0., 0. };
    if (cubeImage) {
        cubeImage->GetBounds(cubeBounds);
    }
    qDebug().noquote()
            << QStringLiteral("[remote-iso] mesh bounds=%1,%2,%3,%4,%5,%6")
                       .arg(meshBounds[0], 0, 'g', 12)
                       .arg(meshBounds[1], 0, 'g', 12)
                       .arg(meshBounds[2], 0, 'g', 12)
                       .arg(meshBounds[3], 0, 'g', 12)
                       .arg(meshBounds[4], 0, 'g', 12)
                       .arg(meshBounds[5], 0, 'g', 12);
    qDebug().noquote()
            << QStringLiteral("[remote-iso] cube bounds=%1,%2,%3,%4,%5,%6")
                       .arg(cubeBounds[0], 0, 'g', 12)
                       .arg(cubeBounds[1], 0, 'g', 12)
                       .arg(cubeBounds[2], 0, 'g', 12)
                       .arg(cubeBounds[3], 0, 'g', 12)
                       .arg(cubeBounds[4], 0, 'g', 12)
                       .arg(cubeBounds[5], 0, 'g', 12);

    const bool degenerateBounds = !std::isfinite(meshBounds[0]) || !std::isfinite(meshBounds[1])
            || !std::isfinite(meshBounds[2]) || !std::isfinite(meshBounds[3])
            || !std::isfinite(meshBounds[4]) || !std::isfinite(meshBounds[5])
            || meshBounds[0] == meshBounds[1] || meshBounds[2] == meshBounds[3]
            || meshBounds[4] == meshBounds[5];
    if (degenerateBounds) {
        qDebug().noquote() << QStringLiteral("[remote-iso] degenerate mesh bounds");
        this->persistentStatusActive = false;
        this->statusMessageClearTimer.stop();
        this->statusBar()->showMessage(u"Remote isocontour mesh has invalid bounds."_s);
        this->discardIsosurface();
        this->setCubeRenderModeLocally(false);
        ui->actionVolume->setChecked(true);
        ui->vtkCube->renderWindow()->Render();
        return;
    }

    // The mesh is in cube voxels; the 3-D view is in the displayed cube's
    // samples: world = (cube - offset) / scale. vtkTransform pre-multiplies,
    // so the translation written second is applied to the point first.
    vtkNew<vtkTransform> meshToDisplay;
    const bool needsTransform =
            cubeImage && validBounds(cubeBounds) && !result.meshInDisplayCoordinates;
    if (needsTransform) {
        const CubeLodGeometry::Sampling &ds = this->m_displaySampling;
        meshToDisplay->Scale(1.0 / ds.scale, 1.0 / ds.scale, 1.0 / ds.scale);
        meshToDisplay->Translate(-ds.offset, -ds.offset, -ds.offset);
    }
    const auto toDisplay = [&](vtkPolyData *mesh) {
        vtkSmartPointer<vtkPolyData> out = mesh;
        if (needsTransform) {
            vtkNew<vtkTransformPolyDataFilter> transformFilter;
            transformFilter->SetTransform(meshToDisplay);
            transformFilter->SetInputData(mesh);
            transformFilter->Update();
            out = vtkSmartPointer<vtkPolyData>::New();
            out->ShallowCopy(transformFilter->GetOutput());
        }
        return out;
    };
    if (needsTransform) {
        displayMesh = toDisplay(result.mesh);

        double transformedBounds[6];
        displayMesh->GetBounds(transformedBounds);
        qDebug().noquote()
                << QStringLiteral("[remote-iso] transformed mesh bounds=%1,%2,%3,%4,%5,%6")
                           .arg(transformedBounds[0], 0, 'g', 12)
                           .arg(transformedBounds[1], 0, 'g', 12)
                           .arg(transformedBounds[2], 0, 'g', 12)
                           .arg(transformedBounds[3], 0, 'g', 12)
                           .arg(transformedBounds[4], 0, 'g', 12)
                           .arg(transformedBounds[5], 0, 'g', 12);
    }

    QElapsedTimer actorTimer;
    actorTimer.start();
    const vtkSmartPointer<vtkActor> newActor = visivo::isolook::actor(
            displayMesh,
            this->currentIsosurfaceActor ? this->currentIsosurfaceActor->GetProperty() : nullptr);

    auto *renderer = ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer();
    if (this->currentIsosurfaceActor && renderer->HasViewProp(this->currentIsosurfaceActor)) {
        renderer->RemoveActor(this->currentIsosurfaceActor);
    }

    // Several levels (issue #526): the first surface above is the lowest level's;
    // each of the others is an actor of its own. Colour and opacity of each
    // come from its level (applyIsoLevelStyle).
    this->removeIsoExtraActors();
    this->currentIsosurfaceActor = newActor;
    for (int i = 1; i < result.levelMeshes.size(); ++i) {
        this->m_isoExtraActors << visivo::isolook::actor(toDisplay(result.levelMeshes[i]));
    }
    if (this->isoLevelsActive()) {
        // Which level each surface is: the backend leaves out a level that cuts
        // no voxels, so the surfaces are matched to the levels by value.
        this->m_isoDrawnValues = result.levelValues.isEmpty()
                ? QVector<double>{ this->m_isoLevels.first().value }
                : result.levelValues;
        if (!result.skippedLevels.isEmpty()) {
            QStringList skipped;
            for (const double v : result.skippedLevels)
                skipped << visivo::isolevels::label(v);
            // After the caller has cleared "Computing isosurface...".
            const QString text = !CubeLodStatus::surfaceStep(result.stride).isEmpty()
                    ? tr("No surface at level %1: nothing reaches it, or a small peak was lost "
                         "in the sampled copy of the cube.").arg(skipped.join(u", "_s))
                    : tr("No surface at level %1: nothing in the cube reaches it.")
                              .arg(skipped.join(u", "_s));
            QTimer::singleShot(0, this, [this, text]() { this->statusBar()->showMessage(text, 6000); });
        } else if (const QString text = CubeLodStatus::surfaceSamplingMessage(
                           result.stride, result.sampledFor, /*levels=*/true);
                   !text.isEmpty()) {
            QTimer::singleShot(0, this, [this, text]() {
                this->statusBar()->showMessage(text, 8000);
            });
        }
    } else {
        this->m_isoDrawnValues.clear();
    }
    this->applyIsoLevelStyle();
    this->m_isoStale = false;
    this->m_isoHeld = true;
    this->m_isoStride = result.stride;
    this->m_isoSampledFor = result.sampledFor;
    apply3dRenderingVisibility();   // a fresh isosurface must honour the layer toggle
    qDebug().noquote()
            << QStringLiteral("[perf][isosurface] actor creation+swap: %1 ms")
                       .arg(actorTimer.elapsed());

    QElapsedTimer renderTimer;
    renderTimer.start();
    ui->actionIsosurface->setChecked(true);
    this->setCubeRenderModeLocally(true);
    ui->vtkCube->renderWindow()->Render();
    qDebug().noquote()
            << QStringLiteral("[perf][isosurface] render after apply: %1 ms")
                       .arg(renderTimer.elapsed());
}

QString vtkWindowCube::volumeBarTitle() const
{
    // The unit shown, in every render mode: a view drawn on the backend has its
    // range and threshold converted from the session's file unit (visivo::scaled),
    // so its bar, ticks and threshold are in the unit the title names.
    const QString unit = this->m_brightnessUnit;
    // With fields added the main one is titled as they are: name and unit.
    if (!m_fields.empty())
        return visivo::units::quantityLabel(this->mainFieldName(), unit);
    // The quantity: the cube's unit, or a VBT field's name.
    return !unit.isEmpty() ? unit
           : visivo::isFieldReference(this->filepath)
                   ? visivo::fieldNames().value(this->filepath)
                   : QString();
}

void vtkWindowCube::setSiblingFields(const QList<QPair<QString, QString>> &fields)
{
    // One cube per field: the others are listed beside this one, and opening a
    // row opens that field (reopenProductFromFile → its "Output path").
    int index = 0;
    this->m_rtFields.clear();
    this->m_siblingFieldList = fields;
    this->m_fieldProductIds.clear();
    for (const auto &field : fields) {
        ++index;
        if (field.second == this->filepath)
            continue;
        // The ray-traced light's colour may come from it (index: the VBT's).
        this->m_rtFields.append({ field.first, index - 1 });
        this->ensureFieldRow(field.first, field.second, index);
    }
    // The Inspector is built in the constructor, before the siblings are
    // known: its Fields section is filled (and shown) now.
    this->rebuildFieldsPanel();
    // Panes restored from a saved layout were waiting for the list (#798), and the dropdowns
    // offer the variables now.
    this->parkSavedVariablePanes();
    this->resolvePendingVariablePanes();
    this->refreshPaneChrome();
}

QString vtkWindowCube::ensureFieldRow(const QString &name, const QString &path, int index)
{
    // One row per field of the run, whether or not it is added to this view: the
    // row of an added field is where its settings are selected (#684), and a
    // field added by a route that never listed it (a timeline step's look) gets
    // its row here too.
    const QString known = this->m_fieldProductIds.value(path);
    if (!known.isEmpty())
        return known;
    QVariantMap params;
    params.insert(u"Field"_s, name);
    params.insert(u"Output path"_s, path);
    // A sibling is numbered by its place in the run's list; one that was not
    // listed is named, which cannot collide with a number.
    const QString productId = this->scopedProductId(
            index > 0 ? u"field-%1"_s.arg(index) : u"field-added-%1"_s.arg(name));
    const QString registered = this->registerAnalysisProduct(
            u"field"_s, u"Field: %1"_s.arg(name), params, nullptr, productId,
            // Showable in a pane (#798): double-click puts the variable in one, as any map.
            this->m_simulationVolume ? u"image2d"_s : QString(),
            {}, /*selectInSession=*/false);
    // Opened when the headset switches to this field (followHeadsetField).
    const QString id = registered.isEmpty() ? productId : registered;
    this->m_fieldProductIds.insert(path, id);
    return id;
}

QString vtkWindowCube::addedFieldOfRow(const QString &productId) const
{
    QList<QPair<QString, QString>> rows;
    for (const auto &f : m_fields)
        rows.append({ f->name, m_fieldProductIds.value(f->path) });
    return visivo::fields::fieldOfRow(rows, productId);
}

// ── The 3-D volume's scale (issue #83) ───────────────────────────────────────

void vtkWindowCube::fillVolumeOpacity(vtkPiecewiseFunction *f, double threshold, double lower,
                                      double upper) const
{
    fillRampOn(f, this->m_volumeScaleMode, this->m_volumeScaleGamma, threshold, lower, upper,
               this->volumeThroughMask(), this->m_volumeBlendMode);
}

bool vtkWindowCube::volumeThroughMask() const
{
    if (!this->m_defaultMaskWanted)
        return false;
    // Local: the masked copy is what the volume draws (it is not made for a grid
    // the mask does not map to). Remote: the session draws through its mask. The
    // switch is taken as already on the session: for the moment between the
    // set_default_mask going out and the backend drawing through the mask, an
    // explicit transfer function (a non-linear scale) carries the floor on the
    // plain volume. The session's own ramp, and every later one, is right.
    return this->m_effectiveRenderMode == RenderMode::Remote ? this->m_defaultMaskRemote.has_value()
                                                             : this->m_maskedVolume != nullptr;
}

void vtkWindowCube::fillRampOn(vtkPiecewiseFunction *f, LutScale::Mode mode, double gamma,
                               double threshold, double lower, double upper, bool throughMask,
                               int blendMode)
{
    // MinIP keeps what lies below the threshold: the mirrored ramp (#1002), whose
    // nodes are made without VTK (VolumeOpacityRamp.h) so they are tested.
    if (blendMode == visivo::volramp::kMinIntensityBlend) {
        for (const auto &[x, a] : visivo::volramp::minIntensityKnots(mode, gamma, threshold,
                                                                     lower, upper))
            f->AddPoint(x, a);
        return;
    }
    // The ramp over [lower, upper] for a threshold, on a scale; the local
    // pipeline, a remote view's functions and each field added to the box
    // (issue #525) are built the same way. Through the default mask it starts
    // from the mask's opacity floor, kept off the minimum, where the voxels
    // outside the mask are (visivo::defmask::rampStart).
    const double span = upper - lower;
    const visivo::defmask::RampStart start = visivo::defmask::rampStart(throughMask, lower, upper);
    if (throughMask && span > 0.0 && threshold == lower)
        threshold = start.lowest;
    const bool valid = (span > 0.0) && (threshold >= lower) && (threshold <= upper);
    const bool aboveAll = (span > 0.0) && (threshold > upper);
    if (valid && mode != LutScale::Mode::Linear) {
        // The same ramp drawn on the volume's scale (issue #83): its knots
        // at scaled positions from the threshold's, sampled densely enough
        // that VTK's interpolation, linear in value, follows the curve.
        const double ut = scalePositionOn(mode, gamma, threshold, lower, upper);
        const std::array<std::pair<double, double>, 5> knots{ {
                { std::max(0.0, ut - 0.01), 0.0 },
                { ut, start.opacity },
                { std::min(1.0, ut + 0.05), 0.6 },
                { std::min(1.0, ut + 0.20), 0.9 },
                { 1.0, 1.0 } } };
        f->AddPoint(lower, 0.0);
        // No two nodes closer than a linear texture resolves (see
        // ColorMaps::SetColorTransferFunction); the top of the range is
        // always kept.
        const double minGap = span / 8192.0;
        double lastX = lower;
        const auto add = [&](double x, double a, bool knot) {
            if (!knot && x - lastX < minGap)
                return;
            f->AddPoint(x, a);
            lastX = std::max(lastX, x);
        };
        double prevU = 0.0, prevA = 0.0;
        for (const auto &[u, a] : knots) {
            constexpr int kSteps = 16;
            if (u > prevU) {
                for (int k = 1; k <= kSteps; ++k) {
                    const double w = static_cast<double>(k) / kSteps;
                    // Every knot of the curve is kept (the zero knee, the
                    // threshold, the top); only the samples between are
                    // thinned. On a wide Log range the knee and the threshold
                    // can lie closer than minGap, and dropping them let
                    // sub-threshold values through.
                    add(LutScale::valueAt(mode, prevU + w * (u - prevU), lower, upper, gamma),
                        prevA + w * (a - prevA), k == kSteps);
                }
            } else {
                add(LutScale::valueAt(mode, u, lower, upper, gamma), a, true);
            }
            prevU = u;
            prevA = a;
        }
    } else if (valid) {
        // Transparent sub-threshold zone — slight pull-back so the knee is sharp.
        f->AddPoint(lower,                         0.0);
        f->AddPoint(threshold - 0.01 * span,       0.0);
        // Steep ramp: threshold itself jumps to 0.25 (first visible voxels), or
        // to the mask's floor.
        f->AddPoint(threshold,                     start.opacity);
        // Rapid rise to 0.6 within 5 % of span above threshold.
        f->AddPoint(
                std::min(threshold + 0.05 * span, upper),            0.6);
        // Saturates near 0.9 at 20 % of span above threshold.
        f->AddPoint(
                std::min(threshold + 0.20 * span, upper),            0.9);
        // Full opacity at the top of the range.
        f->AddPoint(upper,                         1.0);
    } else if (aboveAll) {
        f->AddPoint(lower,  0.0);
        f->AddPoint(upper,  0.0);
    } else {
        // Fallback: gentle linear ramp across the full range.
        f->AddPoint(lower,  0.0);
        f->AddPoint(upper,  0.4);
    }
}

double vtkWindowCube::volumeScalePosition(double value, double lo, double hi) const
{
    return scalePositionOn(this->m_volumeScaleMode, this->m_volumeScaleGamma, value, lo, hi);
}

double vtkWindowCube::scalePositionOn(LutScale::Mode mode, double gamma, double value, double lo,
                                      double hi)
{
    // The colour at the fraction t of the range is the map's at t^exp
    // (LutScale), so that is where a value sits on the scale.
    return LutScale::position(mode, value, lo, hi, gamma);
}

double vtkWindowCube::volumeScaleValue(double position, double lo, double hi) const
{
    return LutScale::valueAt(this->m_volumeScaleMode, position, lo, hi, this->m_volumeScaleGamma);
}

bool vtkWindowCube::remoteDrawsOwnLut() const
{
    return this->m_volumeScaleMode == LutScale::Mode::Linear && !this->m_volumeLutUserRange
            && this->m_effectiveRenderMode == RenderMode::Remote && this->m_remoteRenderWidget
            && this->m_remoteRenderWidget->isLive() && this->m_remoteRangeKnown
            && this->m_remoteDataMax > this->m_remoteDataMin;
}

std::pair<double, double> vtkWindowCube::volumeColourRange() const
{
    const double *table = this->lutVolume->GetTableRange();
    const bool tableSet = table[1] > table[0];
    // Min..Max typed in the LUT editor: the volume is drawn with them, locally
    // and remotely (pushVolumeTransferFunctionsToRemote).
    if (this->m_volumeLutUserRange && tableSet)
        return { table[0], table[1] };
    // A remote view in Linear draws with the backend's own LUT, over the full
    // cube's range, wider than a strided preview's.
    if (this->remoteDrawsOwnLut())
        return { this->m_remoteDataMin, this->m_remoteDataMax };
    if (this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0] && tableSet)
        return { table[0], table[1] };
    const auto data = this->volumeDataRange();
    return data ? *data : std::make_pair(table[0], table[1]);
}

std::optional<std::pair<double, double>> vtkWindowCube::volumeDataRange() const
{
    if (this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0])
        return std::make_pair(this->currentCubeVisibleRange[0], this->currentCubeVisibleRange[1]);
    // Drawn only on the backend: no preview here, the range it reported.
    if (this->m_remoteRangeKnown && this->m_remoteDataMax > this->m_remoteDataMin)
        return std::make_pair(this->m_remoteDataMin, this->m_remoteDataMax);
    return std::nullopt;
}

void vtkWindowCube::chooseDefaultScale(double minValue, double maxValue)
{
    if (this->m_defaultScaleChosen || !(maxValue > minValue))
        return;
    this->m_defaultScaleChosen = true;
    // Linear shows only the brightest voxels of such data; a radio cube, with
    // its noise around zero, stays linear unless it is drawn through its default
    // line mask, which opens on Sqrt (the rule is shared with the fields added to
    // the view, issue #525). A scale already set (the user's, a series' carry)
    // is kept.
    const bool throughMask = this->m_defaultMaskWanted && this->activeDefaultMask() != nullptr;
    const LutScale::Mode mode = visivo::fields::defaultScale(minValue, maxValue, throughMask);
    if (this->m_volumeScaleMode != LutScale::Mode::Linear)
        return;
    // A Linear the user picked (typed in the LUT editor) is theirs: Sqrt is only
    // for a scale nobody chose.
    if (mode == LutScale::Mode::Sqrt && this->volumeRangeTypedByUser()) {
        this->m_defaultScalePlain = false;
        return;
    }
    // A cube whose mask has not come yet (a remote session still streaming) takes
    // Sqrt when it does: adoptMaskedDefaultScale.
    this->m_defaultScalePlain = (mode == LutScale::Mode::Linear);
    if (mode == LutScale::Mode::Linear)
        return;
    this->restretchVolume(mode);
    if (mode == LutScale::Mode::Log && this->m_sliceScaleMode == LutScale::Mode::Linear
        && !this->m_sliceScaleSaved && this->anchorSliceLogFloor(LutScale::Mode::Log)) {
        this->m_sliceScaleMode = LutScale::Mode::Log;
        this->applySliceLutByName(this->m_activeSliceLutName);
        this->updateDisplaySectionForActivePane();
    }
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

bool vtkWindowCube::volumeRangeTypedByUser() const
{
    // The LUT editor's Apply marks the range as typed; a range the backend or the
    // mask started goes through the same call and says so (m_volumeRangeIsDefault).
    return this->m_volumeLutUserRange && !this->m_volumeRangeIsDefault;
}

void vtkWindowCube::adoptMaskedDefaultScale()
{
    // The scale opened Linear for want of a mask (chooseDefaultScale) and nothing
    // has set one since: the user's own scale, a typed range or a linked view's
    // stretch all leave Linear behind or mark the range as typed.
    if (!this->m_defaultScalePlain || this->volumeRangeTypedByUser()
        || this->m_volumeScaleMode != LutScale::Mode::Linear || !this->m_defaultMaskWanted
        || !this->activeDefaultMask())
        return;
    this->m_defaultScalePlain = false;
    this->restretchVolume(LutScale::Mode::Sqrt);
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

void vtkWindowCube::applyDefaultVolumeRange(double low, double high, bool reapply)
{
    if (!visivo::defmask::takesDefaultRange(this->m_defaultVolumeRangeApplied, reapply,
                                            this->m_volumeLutUserRange, low, high)
        || this->m_activeColorMapName.isEmpty())
        return;
    this->m_defaultVolumeRangeApplied = true;
    this->m_defaultVolumeRange = { low, high };
    this->applyVolumeColourRange(low, high);
    this->m_volumeRangeIsDefault = true;   // applyVolumeColourRange takes it as typed
}

std::pair<float, float> vtkWindowCube::thresholdSpan() const
{
    if (this->m_volumeScaleMode == LutScale::Mode::Linear)
        return { this->lowerBound, this->upperBound };
    const auto range = this->volumeDataRange();
    if (!range)
        return { this->lowerBound, this->upperBound };
    return { std::min(this->lowerBound, static_cast<float>(range->first)), this->upperBound };
}

void vtkWindowCube::syncVolumeScaleRow()
{
    if (!m_volumeScaleSeg)
        return;
    const QSignalBlocker block(m_volumeScaleSeg);   // showing the state, not choosing it
    m_volumeScaleSeg->setCurrentIndex(visivo::scaleSegment(this->m_volumeScaleMode));
}

void vtkWindowCube::setVolumeScale(LutScale::Mode mode)
{
    if (mode == this->m_volumeScaleMode || this->m_activeColorMapName.isEmpty()) {
        this->syncVolumeScaleRow();
        return;
    }
    // A stretch the user chose: the masked-view default (Sqrt) does not replace it.
    this->m_defaultScalePlain = false;
    this->restretchVolume(mode);
}

void vtkWindowCube::restretchVolume(LutScale::Mode mode)
{
    this->m_volumeScaleMode = mode;
    // A range on the view (typed, or started by the preview or its mask) stays: the
    // same map and range, the new stretch. So the default scale gives the same view
    // whether it comes before the default range (Remote) or after it (Local, #1041).
    if (this->buildVolumeLutOverOwnRange(this->m_activeColorMapName)) {
        this->onVolumeScaleChanged(/*rebuildColours=*/false);
        // The editor, if open, shows the stretch chosen here (the false above leaves it).
        this->rebindVolumeLutDialog();
    } else {
        this->onVolumeScaleChanged();
    }
    if (ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

bool vtkWindowCube::buildVolumeLutOverOwnRange(const QString &name)
{
    // The typed values, not the table: a Log table has floored a Min <= 0.
    const auto kept = visivo::defmask::keptRange(
            this->m_volumeLutUserRange,
            { this->m_volumeTypedRange[0], this->m_volumeTypedRange[1] });
    if (!kept)
        return false;
    // Built as the editor builds it (applyVolumeLutToPipeline would take the data's).
    const std::string stdName = name.toStdString();
    LutScale::build(this->lutVolume, stdName, this->m_volumeScaleMode, kept->first, kept->second,
                    this->m_volumeScaleGamma);
    ColorMaps::SetColorTransferFunction(this->lutVolume, this->volumeColorTransferFunction);
    this->volumeColorTransferFunction->SetObjectName(stdName);
    this->refreshVolumeColorbar();   // the bar's ticks and an open LUT panel
    return true;
}

void vtkWindowCube::buildVolumeLutOverRemoteRange(const QString &name)
{
    // A remote view in Linear is drawn over the backend's full range, wider than the
    // preview's: the editor shows that, or an Apply that only changes the map would
    // narrow the remote colours to the preview's.
    if (name.isEmpty() || !this->remoteDrawsOwnLut())
        return;
    const std::string stdName = name.toStdString();
    LutScale::build(this->lutVolume, stdName, this->m_volumeScaleMode, this->m_remoteDataMin,
                    this->m_remoteDataMax, this->m_volumeScaleGamma);
    ColorMaps::SetColorTransferFunction(this->lutVolume, this->volumeColorTransferFunction);
    this->volumeColorTransferFunction->SetObjectName(stdName);
}

void vtkWindowCube::onVolumeScaleChanged(bool rebuildColours)
{
    // The Display page's Scale row shows the stretch whoever set it: the editor, a linked
    // view, a series step, the automatic Log/Sqrt.
    this->syncVolumeScaleRow();
    // Colours: the map rebuilt with the stretch (applyVolumeLutToPipeline reads
    // m_volumeScaleMode).
    if (rebuildColours && !this->m_activeColorMapName.isEmpty())
        this->applyVolumeLutToPipeline(this->m_activeColorMapName);
    // An open editor shows the scale chosen here (the automatic Log), or its
    // next Apply would send its own back.
    // Through the one binding, so a view drawn on the backend gets its histogram
    // (and keeps what is being typed when the news comes from the backend).
    if (rebuildColours)
        this->rebindVolumeLutDialog();
    // Opacity and the slider: the threshold kept, its position on the new scale.
    const float threshold = static_cast<float>(ui->lineThreshold->value());
    {
        const auto [lo, hi] = this->thresholdSpan();
        const QSignalBlocker block(ui->sliderThreshold);
        ui->sliderThreshold->setValue(static_cast<int>(
                std::lround(100.0 * this->volumeScalePosition(threshold, lo, hi))));
    }
    // Back to linear: a remote view returns to its own LUT and ramp.
    if (this->m_volumeScaleMode == LutScale::Mode::Linear) {
        QVariantMap lut;
        lut[u"type"_s] = u"set_lut"_s;
        lut[u"name"_s] = this->m_activeColorMapName;
        this->sendRemoteRenderStateCommand(lut);
    }
    this->updateCube();   // the ramp, the remote functions, a render
    // Linked views follow the colour state, the stretch with it.
    if (this->m_linkViews && !this->m_applyingLinkedUpdate)
        this->broadcastLinkedColour();
}

void vtkWindowCube::pushVolumeTransferFunctionsToRemote()
{
    // Linear over the data's range is the backend's own LUT and ramp.
    if ((this->m_volumeScaleMode == LutScale::Mode::Linear && !this->m_volumeLutUserRange)
        || !this->m_remoteRenderWidget || !this->m_remoteRenderWidget->isLive())
        return;
    const auto range = this->volumeDataRange();
    if (!range)
        return;   // nothing known of the data yet: the backend keeps its own ramp
    vtkColorTransferFunction *ctf = this->volumeColorTransferFunction;
    vtkPiecewiseFunction *otf = this->volumeOpacity;
    vtkNew<vtkLookupTable> lut;
    vtkNew<vtkColorTransferFunction> remoteColor;
    vtkNew<vtkPiecewiseFunction> remoteOpacity;
    // The opacity over the backend's own range: the full cube's, wider than a
    // strided preview's (a threshold above the preview's maximum still draws).
    if (this->m_remoteRangeKnown && this->m_remoteDataMax > this->m_remoteDataMin) {
        this->fillVolumeOpacity(remoteOpacity, ui->lineThreshold->value(),
                                this->m_remoteDataMin, this->m_remoteDataMax);
        otf = remoteOpacity;
    }
    if (!(this->currentCubeVisibleRange[1] > this->currentCubeVisibleRange[0])) {
        // Drawn only on the backend: the local functions span the placeholder
        // image; the colours over the same Min..Max as the colour bar.
        const auto [lo, hi] = this->volumeColourRange();
        LutScale::build(lut, this->m_activeColorMapName.isEmpty()
                                     ? ColorMaps::DefaultColorMap
                                     : this->m_activeColorMapName.toStdString(),
                        this->m_volumeScaleMode, lo, hi, this->m_volumeScaleGamma);
        ColorMaps::SetColorTransferFunction(lut, remoteColor);
        if (otf != remoteOpacity.GetPointer()) {
            this->fillVolumeOpacity(remoteOpacity, ui->lineThreshold->value(),
                                    range->first, range->second);
            otf = remoteOpacity;
        }
        ctf = remoteColor;
    }
    QVariantList color, opacity;
    for (int i = 0; i < ctf->GetSize(); ++i) {
        double node[6];
        ctf->GetNodeValue(i, node);
        color << QVariant(QVariantList{ node[0], node[1], node[2], node[3] });
    }
    for (int i = 0; i < otf->GetSize(); ++i) {
        double node[4];
        otf->GetNodeValue(i, node);
        opacity << QVariant(QVariantList{ node[0], node[1] });
    }
    QVariantMap command;
    command[u"type"_s] = u"set_transfer_functions"_s;
    command[u"color"_s] = color;
    command[u"opacity"_s] = opacity;
    this->sendRemoteRenderStateCommand(command);
}

// ── Cinematic lighting (issue #101) ──────────────────────────────────────────

void vtkWindowCube::applyCinematicLighting(bool on)
{
    this->m_cinematicLighting = on;
    this->refreshCinematicLighting();
}

void vtkWindowCube::refreshCinematicLighting(bool force)
{
    // What is on screen, not the action: the volume stands in until the surface is
    // there, and a switch made under a signal blocker (a linked view, the copilot)
    // reaches setCubeRenderModeLocally, which calls this.
    const bool isosurface = this->m_isosurfaceDrawn;
    const bool remote = this->m_effectiveRenderMode == RenderMode::Remote;
    const visivo::cinematic::Gate gate =
            visivo::cinematic::gate(isosurface, remote, this->m_volumeBlendMode);
    // The choice stays ticked where the lighting does not act, and acts again
    // when the view comes back to one it does.
    if (this->m_cinematicCheck) {
        this->m_cinematicCheck->setEnabled(gate.enabled);
        this->m_cinematicCheck->setToolTip(gate.tooltip);
    }
    const bool draw = visivo::cinematic::applied(this->m_cinematicLighting, gate);
    if (draw == this->m_cinematicDrawn && !(force && draw))
        return;
    this->setCinematicPasses(draw);
}

void vtkWindowCube::setCinematicPasses(bool on)
{
    vtkRenderWindow *win = ui->vtkCube->renderWindow();
    vtkRenderer *renderer = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!renderer)
        return;
    this->m_cinematicDrawn = on;
    // Shading from the gradients of the data: the shape of the emission.
    if (vtkVolumeProperty *prop = this->volume->GetProperty()) {
        // Mostly ambient: the colours keep their brightness (the colour bar
        // still reads them) and the diffuse part shapes without striping a
        // cube along its channels, whose gradients are coarse.
        prop->SetShade(on ? 1 : 0);
        prop->SetAmbient(on ? 0.6 : 1.0);
        prop->SetDiffuse(on ? 0.5 : 0.0);
        prop->SetSpecular(on ? 0.1 : 0.0);
    }
    // The pass replaced keeps its framebuffer and textures on the GPU unless
    // released here, with the window's context current.
    if (vtkRenderPass *old = renderer->GetPass()) {
        win->MakeCurrent();
        old->ReleaseGraphicsResources(win);
    }
    if (!on) {
        renderer->SetPass(nullptr);
    } else {
        // Ambient occlusion in screen space, on the first surface the rays meet
        // above a quarter opacity (VTK's volume SSAO, Kitware 2023). Its radius
        // follows the size of the cube on screen.
        double b[6];
        this->cubeDisplaySource->Update();
        vtkImageData *img =
                vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
        if (img)
            img->GetBounds(b);
        else
            this->volume->GetBounds(b);
        const double diag = std::max(
                1.0, std::sqrt((b[1] - b[0]) * (b[1] - b[0]) + (b[3] - b[2]) * (b[3] - b[2])
                               + (b[5] - b[4]) * (b[5] - b[4])));
        vtkNew<vtkRenderStepsPass> steps;
        vtkNew<vtkSSAOPass> ssao;
        ssao->SetRadius(0.03 * diag);
        ssao->SetBias(0.001 * diag);
        ssao->SetKernelSize(128);
        ssao->BlurOn();
        ssao->SetVolumeOpacityThreshold(0.25);
        ssao->SetDepthFormat(vtkTextureObject::Fixed32);
        ssao->SetDelegatePass(steps);
        renderer->SetPass(ssao);
    }
    win->Render();
}
