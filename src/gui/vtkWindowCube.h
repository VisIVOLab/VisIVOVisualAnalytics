#ifndef vtkWindowCube_H
#define vtkWindowCube_H

#include "ViewerModeState.h"
#include "LutPanelTarget.h"
#include "ToolSettingsStack.h"
#include "ContourLayer.h"
#include "theme/DockWidgets.h"
#include "ContourSets.h"
#include "RemotePickGuard.h"
#include "ColourBarColumn.h"
#include "SeriesMoviePlan.h"
#include "RemoteSessionRecovery.h"
#include "RenderHintChip.h"
#include "WcsAxisTicks.h"
#include "ViewportRefitGate.h"
#include "BackendClient.h"
#include "app/ExtraAxes.h"
#include "app/LineFitRequest.h"
#include "app/SimulationVolume.h"
#include "app/AmrView.h"
#include "app/DatasetUsers.h"
#include "WindowSwap.h"
#include "AmrBlockOverlay.h"
#include "CatalogueOverlayUtils.h"
#include "CubeOpenPreviewTask.h"
#include "CubeStatRows.h"
#include "CuttingPlaneColours.h"
#include "LutScale.h"
#include "SliceToolRules.h"
#include "MomentDisplayRange.h"
#include "PaneGrid.h"
#include "ProfileWidget.h"
#include "SpectrumRowModel.h"
#include "PaneFieldState.h"
#include "PaneFields.h"
#include "PaneVariables.h"
#include "LassoReplay.h"
#include "SharedSelection.h"
#include "VrHeadsetFollow.h"
#include "VrHeadsetHub.h"
#include "LinkedCameraSync.h"
#include "LinkedWindowRegistry.h"
#include "SkyCursorOverlay.h"
#include "LinkedDatasetSky.h"
#include "SkyProjection.h"
#include "AstroUtils.h"
#include "LinkedViewFrame.h"
#include "RegionImport.h"
#include "ProductRegistry.h"
#include "ResultTabs.h"
#include "PowerSpectrumSlope.h"
#include "ProbeSpectrumFetch.h"
#include "CosmologyReplay.h"
#include "RemoteRenderQueue.h"
#include "RemoteSliceCache.h"
#include "SpectralAxisTypes.h"
#include "FieldOverlay.h"
#include "FieldCardModel.h"
#include "SimField.h"

// Forward-declared here; full headers are included in vtkWindowCube.cpp where
// they are constructed and their methods are called.
class CubeUiAssembler;
class WorkspaceChrome;
class LteInputGate;
class RegionSessionController;
class InspectorPanel;
class MomentMapController;
class NoiseController;
class PvController;
class PaneToolbar;
class RaytraceOutput;
class ToolRun;
namespace visivo { class MovieExporter; }
class RaytraceViewport;
class VolumeRaytracePanel;
class AngularPowerSettings;
class LineFitSettings;
class ImageFitController;
class PathProfileTool;
class SharedSelectionLink;
class HeadsetHubLink;
class HeadsetActivityList;
class VrSpectatorWindow;
class QPushButton;
class QCheckBox;
class QListWidget;
class SkeletonSettings;
class CubeLodVolumes;
class RegionPropertiesBlock;
class HiMassBlock;
class vtkCallbackCommand;

#include "CubeRegionGeom.h"   // OutsidePress
#include "CubeViewportGeometry.h"
#include "IsoLevels.h"
#include "CubeLodAuto.h"
#include "CubeLodGeometry.h"
#include "DefaultMask.h"
#include "VolumeOpacityRamp.h"
#include "LiveRegionSpectra.h"
#include "RegionFullRes.h"
#include "RegionImportResult.h"
#include "RegionListOverlay.h"
#include "RegionModel.h"
#include "RegionPanePlacement.h"
#include "ExternalMap.h"
#include "SliceDetailPlan.h"

#include <vtkSmartPointer.h>
#include <vtkWeakPointer.h>
#include <vtkNew.h>
#include <vtkScalarBarActor.h>

#include <QFutureWatcher>
#include <optional>

#include "Bar3dPlacement.h"
#include "SubfindTargetFraming.h"
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QPoint>
#include <QRect>
#include <QMainWindow>
#include <QList>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <array>
#include <atomic>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <vector>

class QAction;
class QProgressDialog;
struct AnalysisProduct;
class QActionGroup;
class QMenu;
class QShortcut;
class QDialog;
class SidebarPanel;
class CatalogueTableModel;
class QDockWidget;
class QFrame;
class QLabel;
class ReadoutLabel;
class DatasetBeamControl;
class BrightnessUnitControl;
class ValueLineEdit;
class DatasetUnitControl;
class PhysicalUnitsControl;
class QComboBox;
class QLineEdit;
class QPushButton;
class QSlider;
class QSplitter;
class SegmentedToggle;
class QHBoxLayout;
class QVBoxLayout;
class QCheckBox;
class QComboBox;
class ContourSettingsPanel;
class ContourToolBlock;
class IsoLevelsPanel;
class ChannelMapsSettings;
class KinematicModelBlock;
class ViewHintLabel;
class LinewidthBlock;
class BaselineBlock;
class StackBlock;
class LteParamBlock;
class LteResultView;
struct LteRun;
struct ChannelMapsConfig;
class QDoubleSpinBox;
class QJsonObject;
class QJsonArray;
class QNetworkAccessManager;
class QNetworkReply;
class QStackedWidget;
class QVTKOpenGLNativeWidget;
class Pane2DView;
class QToolButton;
class RemoteRenderWidget;
class LUTCustomizerDialog;
class LUTCustomizerWidget;
class LutPanelDock;
class ProfileWidget;
class PvDiagramWidget;
namespace visivo::measure {
template <class Window>
QString worldLabelAt(const Window &w, double x, double y);
}
class ToolResultDialog;
class ResultPlotRow;
class PixelHistogramWidget;
namespace visivo::resultrow {
struct PlotOffer;
}
class ChannelOverlay;
class VolumeColorbar;
class IsoLegend;
class ColourBarColumn;
class LutColourBar;
class QTableView;
class QTreeView;
class vtkAxisActor2D;
class vtkActor;
class vtkCubeAxesActor;
class vtkGPUVolumeRayCastMapper;
class vtkVolumeProperty;
class vtkColorTransferFunction;
class vtkCoordinate;
class vtkFlyingEdges2D;
class vtkAppendPolyData;
class vtkFlyingEdges3D;
class vtkGenericOpenGLRenderWindow;
class vtkRenderWindowInteractor;
class vtkInteractorStyleImage;
class vtkCubeSource;
class vtkImageData;
class vtkRenderWindow;
class MainWindow;
namespace visivo::samp {
struct SkyPosition;
}
class vtkImageMapToColors;
class vtkImageSlice;
class vtkLegendScaleActorWCS;
class vtkLineSource;
class vtkLookupTable;
class vtkOrientationMarkerWidget;
class vtkBillboardTextActor3D;
class vtkPlaneSource;
class vtkPiecewiseFunction;
class vtkPoints;
class vtkCellArray;
class vtkPolyData;
class vtkRegularPolygonSource;
class vtkRenderer;
class vtkSphereSource;
class vtkTextActor;
class vtkTexture;
class vtkTrivialProducer;
class vtkVolume;

class CubeVRController;
class VrHeadsetDialog;

QT_BEGIN_NAMESPACE
namespace Ui {
class vtkWindowCube;
}
QT_END_NAMESPACE

struct AsyncIsosurfaceResult
{
    vtkSmartPointer<vtkPolyData> mesh;
    QString errorMessage;
    int requestId{ 0 };
    bool meshInDisplayCoordinates{ false };
    /// Several levels (issue #526): each surface and its level, ascending;
    /// `mesh` is the first. Empty for a single threshold.
    QVector<vtkSmartPointer<vtkPolyData>> levelMeshes;
    QVector<double> levelValues;
    /// Levels asked for that cut no voxels, so have no surface.
    QVector<double> skippedLevels;
    /// The backend sampled the cube to draw the surfaces: the voxels per sample
    /// (z, y, x), above 1 somewhere, and its reason (see BackendIsosurfaceResult).
    std::array<int, 3> stride{ 1, 1, 1 };
    QStringList sampledFor;
};

struct RemoteCubePreviewResult
{
    bool valid{ false };
    QString errorMessage;
    vtkSmartPointer<vtkImageData> cubeImageData;
    std::array<double, 2> cubeRange{ 0., 0. };
    std::array<int, 6> dataExtent{ 0, -1, 0, -1, 0, -1 };
    /// The backend's default threshold for the cube, from its noise (#93).
    bool hasDefaultThreshold{ false };
    double defaultThreshold{ 0. };
    /// The colour range to start with where spikes stretch the data's (#755).
    bool hasDefaultRange{ false };
    double defaultRangeLow{ 0. };
    double defaultRangeHigh{ 0. };
    /// The default line mask of a spectral-line cube (#755): its numbers and
    /// the mask on this preview's grid; empty for any other cube.
    QJsonObject defaultMask;
    QByteArray defaultMaskData;
    /// Which preview it is (#320): "pyramid" or "strided", the pyramid level,
    /// and how it samples the cube (voxel i stands for i * stride + offset).
    QString source;
    int level{ -1 };
    CubeLodGeometry::Sampling sampling;
    /// The cube's brick pyramid, asked before the preview (#321): its levels
    /// are the ones a refined box can be read at.
    BackendPyramidStatus pyramid;
};

struct RemoteCubeSliceResult
{
    bool valid{ false };
    QString errorMessage;
    vtkSmartPointer<vtkImageData> imageData;
    std::array<double, 2> imageRange{ 0., 0. };
    int index{ 0 };
    /// Issue #381: the channel read every @p stride pixels of a fullWidth x
    /// fullHeight plane; @p region is set only for a detail of part of it.
    int fullWidth{ 0 };
    int fullHeight{ 0 };
    int stride{ 1 };
    QRect region;
    /// The axis the plane is normal to (issue #524): a result that comes back
    /// after the slice axis changed belongs to the old axis.
    visivo::simvol::SliceAxis axis{ visivo::simvol::SliceAxis::Z };
    /// The display scale of the values (BackendClient::displayValueScale) when
    /// they were asked: a result in the units shown before a toggle is dropped.
    double valueScale{ 1.0 };
};

/// A /v1/cube/slice answer as an image on the plane's pixel frame (origin the
/// first sample, spacing the stride); null when the payload does not match.
vtkSmartPointer<vtkImageData> decodeRemoteSlice(const BackendCubeSliceResult &response);

/// One plane of another field of the run (issue #525), read as the window's own
/// is (the same longest side, nothing cropped).
RemoteCubeSliceResult fetchRemoteFieldSlice(const QString &backendUrl, const QString &datasetId,
                                            int index, const QString &sessionId,
                                            const QString &backendToken, const QString &axis);

/// Another field's voxels on the grid the window's cube is drawn on (issue
/// #525), read as the cube is: the box \a roi (x0, x1, y0, y1, z0, z1,
/// inclusive) of the full grid when the window shows the full-resolution cube,
/// else reduced by \a stride as its preview is. Blank voxels are already
/// replaced by the sentinel. Fails when what it gives is not \a shownDims.
struct RemoteFieldVolumeResult
{
    bool valid{ false };
    QString errorMessage;
    QString name;
    QString datasetId;
    vtkSmartPointer<vtkImageData> image;
    std::array<double, 2> visibleRange{ 0., 0. };
    double invisibleSentinel{ -1.0 };
    /// The display scale of the values (BackendClient::displayValueScale) when
    /// they were asked, as RemoteCubeSliceResult's: a read in the units shown
    /// before a toggle is dropped.
    double valueScale{ 1.0 };
};
RemoteFieldVolumeResult fetchRemoteFieldVolume(const QString &backendUrl, const QString &sessionId,
                                               const QString &backendToken, const QString &name,
                                               const QString &datasetId,
                                               const std::array<int, 3> &shownDims,
                                               const std::optional<std::array<int, 6>> &roi,
                                               int stride);

struct RemoteCubeSubvolumeResult
{
    bool valid{ false };
    QString errorMessage;
    vtkSmartPointer<vtkImageData> cubeImageData;
    std::array<double, 2> cubeRange{ 0., 0. };
    std::array<int, 6> dataExtent{ 0, -1, 0, -1, 0, -1 };
    double cubeMean{ 0. };
    double cubeRms{ 0. };
    // Sanitization already performed on the worker thread: NaN voxels
    // replaced with invisibleSentinel; cubeRange is the finite-only visible range.
    double invisibleSentinel{ -1.0 };
    // Fraction of NaN/inf voxels found in the subvolume (0..1). Cached so the
    // sanity panel does not need to rescan the full cube on the GUI thread.
    double blankFraction{ 0. };
};

/// The next output of a simulation's series, opened on the backend and read
/// ahead (issue #586): the dataset the replacement window is made from, and the
/// plane of the slice on screen when it was asked, so that plane is there at once.
struct SeriesOpened
{
    BackendOpenDatasetResult opened;
    QString path;
    int index{ -1 };
    bool hasPlane{ false };
    RemoteCubeSliceResult plane;
};

// Kinematic-model overlay (F2). The model cube fetch, the float→vtkImageData
// copy and the FlyingEdges contour all run on a worker thread; `actor` is the
// ready-to-add overlay (null when `empty`), so the GUI thread only calls
// AddActor + Render. `empty` = model peak ≤ 0 (no emission landed on a channel).
struct RemoteKinematicModelResult
{
    bool valid{ false };
    bool empty{ false };
    QString errorMessage;
    vtkSmartPointer<vtkActor> actor;
    // Kept client-side so appearance (contour level, colour, opacity,
    // representation) can be re-applied live from the control panel WITHOUT a
    // re-fetch: `image` is the model cube (display coords), `contour` its
    // FlyingEdges filter (re-`SetValue` to change the level), `peak` scales it.
    vtkSmartPointer<vtkImageData> image;
    vtkSmartPointer<vtkFlyingEdges3D> contour;
    /// What Wireframe draws: the lines of `contour`'s surface on a few planes.
    vtkSmartPointer<vtkAppendPolyData> wire;
    double peak{ 0. };
    double fraction{ 0.5 };
    qint64 numVertices{ 0 };
    QString spectralMode;
    QString spectralUnit;
};

/// GUI-side result of a Kinematic Lasso selection (wraps the backend reply so the
/// cube header stays decoupled from BackendClient.h, like RemoteKinematicModelResult).
struct RemoteKinematicSelectResult
{
    bool valid{ false };
    QString errorMessage;
    int roiWidth{ 0 }, roiHeight{ 0 }, roiDepth{ 0 };
    int originX{ 0 }, originY{ 0 }, originZ{ 0 };
    int fullWidth{ 0 }, fullHeight{ 0 }, fullDepth{ 0 };
    int count{ 0 };
    int bbox[6]{ 0, 0, 0, 0, 0, 0 };
    QByteArray data;   // ROI binary mask (float32 0/1)
    /// The request this mask was grown with — the level field's identity and
    /// budget when the mask is a level set of it, the single-budget grow's own
    /// otherwise. Kept with the mask so that what is applied is recorded as it
    /// was grown, not as the controls read later.
    visivo::LassoGrowRequest grow;
    QString noiseWhere;   ///< where grow.sigma came from, when it was supplied
    int trimBox{ 0 };     ///< >0: the domain was cut to a seed-centred box of this half-width
    /// Made in the VR headset and received through the session (issue #188);
    /// default: made here.
    visivo::SharedSelectionOrigin shared;
};

class vtkWindowCube : public QMainWindow
{
    Q_OBJECT
    template <class Window>
    friend QString visivo::measure::worldLabelAt(const Window &w, double x, double y);

public:
    // A dataset must always be opened via the backend (datasetId is required).
    // Use MainWindow::openData() → BackendClient::openDataset() to obtain the
    // datasetId before constructing this window.
    vtkWindowCube(const QString &filepath, const QString &backendUrl, const QString &datasetId,
                  int remoteWidth, int remoteHeight, int remoteDepth,
                  const std::array<double, 3> &remoteSpacing,
                  const std::array<double, 3> &remoteOrigin,
                  const std::array<QString, 3> &remoteCtype,
                  const std::array<QString, 3> &remoteCunit,
                  const std::array<double, 3> &remoteCrval,
                  const std::array<double, 3> &remoteCrpix,
                  const std::array<double, 3> &remoteCdelt,
                  const QString &remoteDegenerateAxesSummary,
                  const QString &remoteSpectralAxisType = QString(),
                  const QString &remoteSpectralAxisUnit = QString(),
                  const QString &remoteWcsStatus = QStringLiteral("ok"),
                  const QString &remoteWcsWarningMessage = QString(),
                  const QString &remoteSessionId = QString(),
                  const QString &remoteBackendToken = QString(),
                  // Size-aware loading policy from the backend's OpenDataset
                  // response. ``"auto_full"`` keeps legacy behaviour
                  // (preview → auto requestHighResCube). ``"preview_only"``
                  // stops at preview and surfaces explicit user actions
                  // ("Load full resolution", "Crop full resolution") via
                  // the View menu / status-bar buttons. Default is
                  // "auto_full" so any pre-existing call site (and any
                  // backend older than the fields) stays unchanged.
                  const QString &recommendedLoadMode = QStringLiteral("auto_full"),
                  qint64 fileSizeBytes = 0,
                  qint64 fullResThresholdBytes = qint64(4) << 30,
                  QWidget *parent = nullptr);
    ~vtkWindowCube() override;
    void closeEvent(QCloseEvent *event) override;
    /// Cmd+Q hides every window without a close event: the layout is saved as the window goes
    /// (what the panes show at that moment), and nothing saves it afterwards.
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

    /// Set whether plots (PV Diagram, spectra) should use a dark background.
    /// Called once by MainWindow after construction based on Settings::getPlotTheme().
    void setDarkPlots(bool dark) { m_darkPlots = dark; }

    /// Raw BUNIT (brightness value unit, e.g. "Jy/beam") from the FITS header.
    /// Set once by MainWindow after construction; shown in the cursor readout.
    void setBrightnessUnit(const QString &unit) { m_brightnessUnit = unit; }
    /// The values' unit and, when it did not come from BUNIT, how it was
    /// inferred (issue #416). Shown in the Inspector and on spectrum axes.
    void setIntensityUnit(const QString &unit, const QString &note);
    /// Where the unit came from; with it the Inspector offers to type one.
    void setIntensityUnitSource(const QString &source);
    /// Where the beam came from: "header", "user" or "none" (issue #416).
    void setBeamSource(const QString &source);
    /// The y-axis title of this cube's spectra.
    QString intensityAxisLabel() const;
    void refreshProbeSpectrumUnit();
    /// The last probed curve and the live spectrum follow a display-unit factor.
    void rescaleProbeSpectrum(double factor);
    /// Every other spectrum recorded in the unit shown before (kept ones, the live region's) and
    /// every cached full-resolution curve follow Show as, with their titles; the row and the panes
    /// are drawn again.
    void rescaleRecordedSpectra(double factor);
    QString m_spectrumUnitFrom;   ///< the unit written in the value axis before the last change

    /// The cube's rest frequency in Hz (header RESTFRQ/RESTFREQ; 0 when absent),
    /// handed to every spectrum plot so a REST-frame line list can be placed on
    /// a velocity axis — impossible without it.
    void setRestFrequency(double restFreqHz);
    /// The axes past the three this window shows, each at its first plane (a
    /// STOKES axis of a polarisation cube, #875): the window names the plane, and a
    /// Stokes axis of the file's own enables the polarimetry tools without
    /// companion files.
    void setExtraAxes(const QList<visivo::ExtraAxis> &axes);
    /// Whether the backend can render server-side at all (its EGL probe). A
    /// CPU-only or macOS backend cannot, and then offering "Switch to Remote"
    /// sends the user into a request the backend refuses.
    void setServerSideRenderingAvailable(bool available);
    /// (Re)compose the "full resolution is held back" chip: whether to show
    /// it at all, its text, its tooltip and which of its actions apply.
    /// Called at setup AND whenever the backend's capability arrives, since the
    /// setter lands after the constructor has already composed it once.
    void refreshRenderHint();
    /// Called once the open result is known: on a remote backend that renders
    /// on its GPU, Auto goes to Remote by itself for a cube too large to load
    /// here. On the local backend Auto only recommends, as before.
    void applyAutoRenderModeOnOpen();
    /// Provide beam metadata (BMAJ/BMIN in degrees, BPA in degrees E of N).
    /// Call after construction; the beam ellipse is drawn in the 2D slice
    /// renderer's bottom-left corner. Pass NaN major to hide the indicator.
    void setBeamInfo(double majorDeg, double minorDeg, double paDeg);
    /// The header's RADESYS and EQUINOX ("" / NaN when absent): the window opens
    /// in the file's own celestial frame and reads a B1950 (FK4) cube as such
    /// (issue #575). Call after construction; the user's later choice wins.
    void setSkyFrame(const QString &radesys, double equinox);
    /// The cube has one beam per channel (a BEAMS table): a region flux says
    /// it uses the header beam (issue #401).
    void setBeamPerChannel(bool perChannel) { m_beamPerChannel = perChannel; }

    // ── Server-side rendering (SSR, Phase 2) ──────────────────────────────────
    // The 3D viewport can either run locally (the existing
    // QVTKOpenGLNativeWidget pipeline) or be served by an EGL-equipped
    // backend over a WebSocket. The choice is exposed in the View →
    // Rendering submenu (Auto / Local / Remote) and surfaced to the user
    // via a dismissible banner above the 3D view + a status-bar badge
    // showing the current mode and (when remote) the live FPS.
    enum class RenderMode { Auto, Local, Remote };

private slots:
    void resetCameraFront();
    void resetCameraBack();
    void resetCameraTop();
    void resetCameraRight();
    void resetCameraBottom();
    void resetCameraLeft();

    void renderImage();
    void changeImageRenderer();

    void changeCubeRender();
    void changeCubeColor();

    void thresholdSliderChanged(int action);
    void thresholdLineChanged();

    void sliceSliderChanged(int action);
    void sliceSpinChanged(int value);

    void changeLegendWCS();

    void showLUTCustomizer();
    void updateLUTCustomizer();
    void showLUTCustomizer3D();
    // What each colour map editor does with an edit, shared by its floating dialog
    // and by the colour map panel (vtkWindowCube_LutPanel.cpp).
    void onSliceLutEdited(LUTCustomizerWidget *editor);
    void onVolumeLutEdited(LUTCustomizerWidget *editor);
    void onPaneLutEdited(LUTCustomizerWidget *editor, Pane2DView *pane);
    void bindVolumeLutEditor(LUTCustomizerWidget *editor);
    /// Open colour editors shown what their view has now, after the map or Min/Max
    /// changed from outside them (a pick, a range set in code): the volume's floating
    /// ("Open in window") one, and both of the slice's.
    void rebindVolumeLutDialog();
    void sendRemoteVolumeLut(const QString &name);
    void rebindSliceLutEditors();
    void rebindPaneLutEditors(Pane2DView *pane);
    /// The status bar's word while the 3-D pane shows a Local isosurface of a sampled
    /// copy of the cube (#1124), else empty.
    QString isoSamplingOnScreen() const;
    /// True when a volume is held here (a preview or the full cube) and its voxels
    /// are in the unit now shown; false for a view drawn only on the backend,
    /// whose display source is a 1-voxel placeholder, and for one whose voxels
    /// were read in the unit shown before a switch (a Remote view holds back the
    /// new preview): the editor then plots the backend's counts, asked again in
    /// the unit shown.
    bool volumeHasLocalData() const;
    /// The volume editor of a view with no voxels here: the backend's histogram.
    void initVolumeEditorFromBackend(LUTCustomizerWidget *editor);
    /// The backend told something the volume editors show (the data range, the
    /// histogram): refill the panel and the open window. ``rebuildColours``: the
    /// range is new, so the colours are laid over it again first.
    void refreshVolumeEditorsForBackend(bool rebuildColours);

    void setInteractorStyleImage();
    /// The 2-D style of a map window's interactor. On the slice a left-drag rewrites its colour
    /// range (LutWindowLevelStyle), so drag, colour bar and Clip fields are one state.
    vtkSmartPointer<vtkInteractorStyleImage> makeImageInteractorStyle(vtkRenderWindowInteractor *iren);
    /// No tool takes the pointer on the 2-D maps: a Shift+left press there may pan.
    bool mapPointerFree() const;
    void setInteractorStyleRegion();
    void toggleProbeFreeze();
    void finishRegionInteraction();
    void finalizePvInteraction();
    void extractSpectrumAtCurrentProbe();
    void setPvModeActive(bool active);
    void setProbeModeActive(bool active);
    void syncCatalogueTableSelection(int index);
    /// Tints in the table the rows of the sources ringed on the slice (the chosen one and the
    /// ones picked together).
    void syncChosenCatalogueRows();
    /// Whether the add key went with the click being answered (the interactor's own state).
    bool catalogueAddKeyHeld() const;

signals:
    void catalogueSourceSelectionChanged(int index);

    /// §5.2: the active pane changed (or its view kind changed) — the DISPLAY dock
    /// rebinds its section header + body to the newly-active pane.
    void activePaneChanged(int pane);

    /// Emitted right after a successful Tools → Export … as FITS so any
    /// open Data Hub can refresh its Workspace Exports panel immediately
    /// (without waiting for the 4-second background poll). Carries no
    /// payload — listeners just re-issue a /v1/exports/list call.
    void workspaceExportsChanged();

    /// Emitted when the cube viewer produces a 2-D product (moment map or
    /// current slice) that an open image viewer can overlay as contours.
    /// @p label  Human-readable name (e.g. "Moment 0", "Slice CH 42").
    /// @p data   The 2-D vtkImageData (caller retains ownership).
    void contourDataReady(const QString &label, vtkImageData *data);

    /// Emitted when the copilot asks to SHOW source finding for this cube. The
    /// host (MainWindow) opens the SoFiA-2 dialog for this cube's dataset and
    /// overlays the resulting mask in 3D — reusing the interactive source-find
    /// path rather than duplicating it here.
    void sourceFinderRequested();

    /// A product that lives as a FITS FILE on the backend (a baseline-subtracted
    /// cube, a mask, a sub-cube) should be openable again from its Session Data
    /// row. The window itself cannot open a dataset — MainWindow owns that — so
    /// it asks.
    void openBackendFitsRequested(const QString &path, const QString &label);

    /// The timeline stepped to another output (issue #586) and it is open on
    /// the backend: the host makes the window that replaces this one from it
    /// (adoptSeriesFrom) and closes this one.
    void seriesOutputReady();

public:
    enum class RemoteCubeDisplayState
    {
        Preview,
        LoadingFullResolution,
        FullResolution,
    };

    // Lifted to SpectralAxisTypes.h (E-04); kept accessible as
    // vtkWindowCube::SpectralAxisKind / ::SpectralAxisDescriptor via these aliases.
    using SpectralAxisKind = ::SpectralAxisKind;
    using SpectralAxisDescriptor = ::SpectralAxisDescriptor;

public:
    /// Stable key for persisting per-dataset analysis parameters (the FITS file
    /// path — unlike the session-scoped backend dataset id, it's the same across
    /// sessions). See AnalysisParamStore.
    QString datasetPersistKey() const { return this->filepath; }
    /// The other fields of the VBT volume this cube is a field of (issue #83),
    /// as (name, path): rows of Session Data that open each as a cube.
    void setSiblingFields(const QList<QPair<QString, QString>> &fields);

    // ── The output's variables in the panes (issue #798; vtkWindowCube_PaneVariables.cpp) ──
    /// Show the variable at @p path in a pane of this window, when it is one of the output's
    /// variables (Recent, the open dialog and the headset's switch of field land here, not in
    /// a window of their own): an active pane that shows it, else a free pane, else a new one,
    /// else the active pane. @p path may be this window's own field (its slice). False: this
    /// window has no such variable and the caller opens a window.
    bool showVariable(const QString &path);
    /// Whether @p path is another variable of the output this window shows, on the backend
    /// @p backendUrl (any when empty).
    bool hasVariable(const QString &path, const QString &backendUrl = QString()) const;

    // ── A run's outputs as a timeline (issue #586; vtkWindowCube_Timeline.cpp) ──
    /// The output the timeline stepped to, opened on the backend: what the
    /// host makes the replacement window from. Valid while seriesOutputReady()
    /// is being handled.
    const SeriesOpened &seriesStep() const { return m_seriesStep; }
    /// This window replaces @p old, one output earlier or later: it takes the
    /// series, the view (the slice and its place, the camera, the colours and
    /// their range policy, the contours, isosurfaces and added fields) and
    /// whether the timeline was playing. Called by the host after the
    /// constructor and the setters that follow it, before the window is shown.
    void adoptSeriesFrom(vtkWindowCube *old);
    /// The window this one replaces is still on screen: this one is put over it,
    /// drawn where nobody can see it, and takes its place (the same frame, Space,
    /// zoomed state, z-order and keyboard focus) when its first plane and the
    /// view it took over are drawn, the old one closing in the same turn. Called
    /// by the host once the window is made and adoptSeriesFrom has run.
    void takeSeriesPlace(vtkWindowCube *old);

    // ── Simulation volumes (issue #524; vtkWindowCube_Simulation.cpp) ────────
    /// The backend's physical units for this variable (null units: none known).
    /// Called once by MainWindow after construction; turns the display on when
    /// there are any.
    void setPhysicalUnits(const visivo::units::PhysicalUnits &units);
    /// A volume of a simulation (axes X, Y, Z): its slice may be taken along x,
    /// y or z, and the bar shows coordinates, not channels.
    bool isSimulationVolume() const { return m_simulationVolume; }
    visivo::simvol::SliceAxis sliceAxis() const { return m_sliceAxis; }
    /// The slice along @p axis (the middle plane when the axis changes).
    void setSliceAxis(visivo::simvol::SliceAxis axis);
    /// The plane nearest to @p typed, in the units the coordinates are shown in
    /// (physical when on); false, with the reason on the status bar, when it is
    /// off the grid.
    bool goToSliceCoordinate(double typed);
    /// Show values, coordinates and time in physical units (or code units).
    void setPhysicalDisplay(bool physical);

    /// Build a product id scoped to THIS window: "<stem>@<datasetKey>#<windowScope>". The
    /// parentKey stays datasetPersistKey() (so the tree still nests under the dataset), but the
    /// id is unique per window so a second viewer on the same dataset never collides in the
    /// ProductRegistry. Every product-id construction goes through here.
    QString scopedProductId(const QString &stem) const;

    /// Copy a product's backend FITS into Workspace Exports (durable storage).
    /// Offered on the Session Data row of any product whose file lives in the
    /// backend's TEMP directory, which is where "and how do I keep it?" had no
    /// good answer.
    void saveProductCopyToWorkspace(const QString &backendDatasetId,
                                    const QString &label,
                                    const QString &sourcePath);

    enum class RegionMode
    {
        None,
        Box,
        Circle,
        Polygon,
        Annulus,
        Polyline,   ///< clicks, a double-click to finish: a path of any number of vertices (issue #494)
    };

public slots:
    // Live noise-region preview overlays, used while the NoiseRegionBlock
    // is open (and kept on through the result dialog) so the user can see
    // exactly where the noise was sampled — relative to the data footprint
    // on the slice AND relative to the spectral range inside the volume.
    //
    // The slot paints two things in pixel coordinates:
    //   - on the 2D slice: an amber outline rectangle (x0..x1, y0..y1)
    //   - in the 3D view : a semi-transparent amber box that spans
    //     (x0..x1, y0..y1, chStart..chEnd), i.e. uses the channel range
    //     as its Z extent (the volume's Z axis IS the channel index in
    //     this viewer's coordinate system).
    //
    // Driven by NoiseRegionBlock::regionPreviewChanged.
    void setNoiseRegionPreview(int x0, int x1, int y0, int y1,
                               int chStart, int chEnd);
    /// Record who is currently describing the amber region overlay, and clear it
    /// only on that owner's behalf. Three tools draw it now (Estimate Noise,
    /// Export Sub-Cube, Mask 3-D Region) from three non-modal windows that can
    /// be open at once, so without this, closing any one of them wiped the box
    /// another was still showing.
    void claimRegionPreview(QObject *owner) { m_regionPreviewOwner = owner; }
    void clearRegionPreviewIfOwner(QObject *owner)
    {
        if (owner && m_regionPreviewOwner == owner)
            this->clearNoiseRegionPreview();
    }
    void clearNoiseRegionPreview();
    void refreshRegionPreviewAfterDisplaySwap();  ///< re-place the amber box on a preview<->full swap

private:
    struct MomentMapApplyResult
    {
        vtkSmartPointer<vtkImageData> imageData;
        std::array<double, 2> imageRange;
        int order{ 0 };   ///< moment order — scopes the product id so orders coexist (§3.2)
        // The recipe needed to re-export THIS moment (§3.2): with several moments cached,
        // export must use the DISPLAYED product's recipe, not the last-computed one.
        int channelStart{ 0 };
        int channelEnd{ 0 };
        bool maskEnabled{ false };
        double thresholdValue{ 0. };
        bool thresholdAuto{ false };
    };

    // §3.2 Increment B: retain every computed 2-D product's image so distinct
    // moments (Moment 0 AND Moment 1) coexist. The single moment pipeline
    // (momentDisplaySource) overwrites on each compute; this cache does not. Keyed
    // by the SAME productId the registry uses, so tree / dropdown / cache agree.
    // Whole-map statistics of a 2-D field (ignoring NaN/masked pixels). `valid` is false
    // when there are no finite pixels — every summary stat is then undefined (rendered "-").
    struct MapStats
    {
        bool valid{ false };
        long count{ 0 };
        double min{ 0. }, max{ 0. }, mean{ 0. }, median{ 0. }, std{ 0. }, rms{ 0. }, sum{ 0. };
    };
    static MapStats computeMapStats(vtkImageData *img);

    struct Product2D
    {
        vtkSmartPointer<vtkImageData> imageData;
        std::array<double, 2> imageRange{ 0., 0. };
        QString lutName;                                 ///< colormap (by kind: velocity → diverging)
        LutScale::Mode scaleMode{ LutScale::Mode::Linear };
        double gamma{ 2.0 };
        /// The stretch the product was registered with, which Reset brings back: scaleMode
        /// and gamma above follow the stretch last chosen on a pane showing it (#404).
        LutScale::Mode defaultScaleMode{ LutScale::Mode::Linear };
        double defaultGamma{ 2.0 };
        QString label;                                   ///< identical to the tree/dropdown label
        bool clampOutliers{ false };                     ///< velocity: hide out-of-range noise spikes (§3.2)
        // Export recipe — so "Export Moment as FITS" re-exports the DISPLAYED product,
        // not whatever was computed last (§3.2).
        int order{ 0 };
        int channelStart{ 0 };
        int channelEnd{ 0 };
        bool maskEnabled{ false };
        double thresholdValue{ 0. };
        bool thresholdAuto{ false };
        QString unit;                                    ///< physical unit (Inspector stats)
        /// Pixel origin in the SOURCE grid when this map covers a sub-region.
        /// Null for a full-field map. Carried so the generic FITS export can
        /// shift CRPIX: a cropped map that keeps the parent's reference pixel
        /// claims the whole field's astrometry and every position read off it
        /// is wrong by the crop offset.
        QPoint regionOrigin;
        /// The map covers a box of the field (regionOrigin holds its corner,
        /// which may be (0, 0): a null QPoint does not say "no crop").
        bool hasRegionOrigin{ false };
        MapStats stats;                                  ///< cached whole-map stats
        bool statsComputed{ false };                     ///< compute once (imageData is immutable)
    };
    QHash<QString, Product2D> m_products2d;

    // #5: a 1-D spectrum product (Keep (+), region spectrum). Like Product2D but the
    // renderable payload is two parallel vectors rendered by a per-slot ProfileWidget — the
    // FIRST product kind that is NOT a 2-D image, so ViewId::Product now dispatches on the
    // product's renderer ("spectrum1d" → ProfileWidget, else "image2d"/"moment2d" → Pane2DView).
    struct Spectrum1D
    {
        QVector<double> key;      ///< spectral axis (velocity / frequency)
        QVector<double> values;   ///< intensity per channel
        QString xLabel, yLabel;   ///< axis titles
        /// The unit the values were recorded in when the title names none (a region's "Mean value"):
        /// the spectrum row never layers it with a spectrum in another unit (#843).
        QString unit;
        QString label;            ///< identical to the tree/dropdown label
        /// Where a line-of-sight spectrum was taken (the CSV export writes it):
        /// dataset pixel and WCS position; -1 / empty for a region or a stack.
        int pixelX{ -1 }, pixelY{ -1 };
        QString position;
        /// What the CSV's "dataset:" line says it comes from, when that is not this window's
        /// cube (a stack: itself and the cubes it combines).
        QString source;
    };
    QHash<QString, Spectrum1D> m_products1d;
    /// Save a 1-D spectrum product as a FITS table or a CSV (the shared SpectrumSave path),
    /// from the plot's menu, the spectrum row's or Session Data's.
    void saveSpectrumProductAs(const QString &productId, bool fits);
    /// "Save as FITS (1-D)…" and "Save as CSV…" for a 1-D spectrum product, when it is one.
    void appendSpectrumSaveActions(QMenu &menu, const QString &productId);
    std::array<class ProfileWidget *, 4> m_paneSpectra{ nullptr, nullptr, nullptr, nullptr };
    class ProfileWidget *ensureSlotSpectrumView(int slot, const QString &xLabel,
                                                const QString &yLabel);   ///< per-slot spectrum view
    /// A configured, chrome-less spectrum plot: the one factory behind a pane's view and the
    /// plots of the spectrum row.
    class ProfileWidget *createSpectrumView(const QString &xLabel, const QString &yLabel);
    /// Put the product's curve, axes, spectral-axis context, CSV provenance and export gate in
    /// @p sp (mountView and the spectrum row both do).
    void loadSpectrumView(class ProfileWidget *sp, const QString &productId);

    // ── The spectrum row (#843) ──────────────────────────────────────────────────
    // Spectra (the live one, the kept ones) open in ONE full-width pane under the 1 / 2 / 4
    // grid, not in more panes of it: the panes above keep their layout and widths, and give the
    // row only its height. The row is a pane of the grid (PaneGrid::row(): header, title menu,
    // maximise, close) but not one of its four slots, so the slot arrays, the layout rules and
    // every "visible pane" loop stay what they were. Its curves are Layered in one plot, or Split
    // into stacked plots that share the spectral axis and the channel cursor; curves that
    // cannot share a value axis (another unit) are split even in Layered (SpectrumRowModel.h).
    // A spectrum can still be put in an ordinary pane from the pane's view menu.
    static constexpr int kSpectrumRowSlot = 4;   ///< what "the row" answers where a pane slot is asked
    /// The row's chrome goes into @p outer, a vertical splitter whose first widget is the main
    /// splitter.
    void buildSpectrumRow(QSplitter *outer);
    /// Show @p id in the row (opening it at its remembered height). False: not a spectrum
    /// product of this window, or the row is not built.
    bool addSpectrumToRow(const QString &id);
    /// Take @p id out of the row (it stays a product). The row closes with its last curve unless
    /// @p closeIfEmpty is false (the caller is about to add another).
    void removeSpectrumFromRow(const QString &id, bool closeIfEmpty = true);
    /// Close the row and let go of every curve in it; the panes are as they were before it opened.
    void closeSpectrumRow();
    void closeSpectrumRowIfEmpty();
    bool spectrumInRow(const QString &id) const { return m_rowSpectra.contains(id); }
    /// The spectra this window can make, for the row's menu (#883), and the keys of those
    /// already in the row.
    QList<visivo::resultrow::PlotOffer> spectrumOffers();
    QStringList spectrumOfferKeys() const;
    bool spectrumRowOpen() const;
    /// Lay the row's curves out again (after a curve was added or removed, the mode or a unit
    /// changed) / push one curve's new data (a live update) without rebuilding what did not change.
    void rebuildSpectrumRow();
    void refreshSpectrumRowCurve(const QString &id);
    void setSpectrumRowMode(visivo::spectrumrow::Mode mode);
    /// The row becomes the selected pane (the Inspector's spectrum controls act on its plot
    /// @p plot, or the last one used when -1) / stops being it.
    void selectSpectrumRow(int plot = -1);
    /// Select the row on the plot that draws @p id (false when the row does not hold it).
    bool selectSpectrumInRow(const QString &id);
    void applyRowHeight(int gridHeight = -1);
    /// Maximise the row over the grid or give the grid back; the row returns to its remembered
    /// share of the height afterwards.
    void setSpectrumRowMaximised(bool on);
    void zoomRowPlotUnder(const class QWheelEvent *wheel);   ///< a plain wheel beside a plot
    void selectSessionSpectrum(const QString &productId);   ///< passive: the tree row of a spectrum
    QPointer<class QTimer> m_rowSaveTimer;    ///< saves the layout once a drag of the divider rests
    /// Put the dashed channel marker of the spectrum row's plots (and the shared probe plot) at
    /// 0-based @p channel; -1 reads the channel on screen (m_displayedSliceIndex), else the
    /// spin box. Called wherever the slice changes: most paths write the spin box under a
    /// QSignalBlocker, so its valueChanged cannot be relied on.
    void updateChannelCursors(int channel = -1);
    void onRowChannelPicked(double spectralValue);
    void repushRowSpectralContext();
    void syncRowChrome();
    void applySpectrumRowState(const visivo::spectrumrow::State &state);
    visivo::spectrumrow::State spectrumRowState() const;
    /// The spectrum product a plot draws as its main curve: a pane's or a row plot's.
    QString spectrumProductOf(const class ProfileWidget *view) const;
    /// The plot and product the Inspector's controls act on while the row is the selected pane
    /// (@p selected) or, failing that, while a tool's live spectrum is drawn in it.
    class ProfileWidget *rowInspectorTarget(QString *productId, bool selected) const;
    /// One plot of the row: the widget, the products it draws (the first of @c ids that is its
    /// @c primary is the main curve, the others are laid over it) and what its x axis is.
    struct RowPlot
    {
        QPointer<class ProfileWidget> view;
        QStringList ids;
        QString primary;
        QString xKey;
    };
    QList<visivo::spectrumrow::Curve> spectrumRowCurves() const;   ///< the row's products as curves
    void applyRowOverlays(const RowPlot &plot);   ///< the curves laid over a plot's main one
    void applyRowPlotStyles();                    ///< a plot's chrome and least height
    /// Name the tabs, show the one of @p focusId (the selected plot's when empty), and show the
    /// tab bar when there is more than one tab or the row is in Tabs mode.
    void syncRowTabs(const QString &focusId = QString());
    /// The tab titles last written: a live hover that changes none of them leaves the tabs alone.
    QStringList m_rowTabTitles;
    void closeRowTab(int plot);   ///< the tab's close button: its spectra leave the row
    QList<RowPlot> m_rowPlots;
    QString m_rowAxisKey;                     ///< the cube's spectral axis the plots were grouped under
    QString currentRowAxisKey() const;
    QStringList m_rowSpectra;                 ///< product ids in the row, in the order added
    visivo::spectrumrow::Mode m_rowMode{ visivo::spectrumrow::Mode::Layered };
    double m_rowFraction{ visivo::spectrumrow::kDefaultFraction };   ///< its share of the grid's height
    bool m_rowUserSized{ false };   ///< the user dragged the divider: the opening floor no longer applies
    bool m_rowSelected{ false };              ///< the row, not a pane, is the one controls act on
    int m_rowFocusPlot{ 0 };
    bool m_rowSyncingX{ false };              ///< echo guard of the linked x range
    bool m_rowBuilt{ false };
    QPointer<QSplitter> m_gridSplitter;       ///< vertical: the main splitter, then the row
    QPointer<class QScrollArea> m_rowScroll;  ///< scrolls the plots when they do not fit the row
    QPointer<QWidget> m_rowTracks;            ///< holds the row's tabs (the scroll area's widget)
    QPointer<class QTabWidget> m_rowTabs;     ///< one tab per plot, in the order of m_rowPlots
    QPointer<QComboBox> m_rowModeCombo;
    /// The row header's own controls, for what the plots' chrome does not have: keeping a
    /// spectrum (Keep (+)), the live region spectrum's keep / overlay actions, and the
    /// many-line fit. The hint says how to get a second curve while there is one live one.
    QPointer<class QToolButton> m_rowKeepBtn;
    QPointer<class QToolButton> m_rowRegionsBtn;
    QPointer<class QToolButton> m_rowFitLinesBtn;
    QPointer<class QLabel> m_rowHint;
    void showRowCurveMenu(int plot, const QPoint &globalPos, const QString &productId);
    /// What Keep (+) keeps now (SpectrumRowModel.h keepChoice): the live probe or region curve
    /// the row shows, none when it holds only kept ones.
    visivo::spectrumrow::KeepChoice rowKeepChoice() const;
    /// Delete / Backspace on the selected plot of the row: a kept spectrum leaves the session
    /// (the question and the freeing are Session Data's), a live one closes in the row.
    void deleteRowSelection();
    /// The other regions' live spectra laid over the selected region's (Tools ▸ Regions ▸
    /// Overlay All Region Spectra), as curves: for a pane (applyLiveRegionOverlay) and for the
    /// row. False when that setting is off or no region is selected.
    bool liveRegionOverlayCurves(QVector<ProfileWidget::OverlayCurve> *curves,
                                 QString *primaryName, QColor *primaryColour);

    // The plot the window's spectrum tools act on (the line fit, the LTE fit): the selected
    // spectrum, or the live one a running probe draws. The plots carry their own controls.
    void updateSpectrumTarget();   ///< pick the target again, and refresh the row header
    QPointer<class ProfileWidget> m_spectrumTarget;

    // Full-resolution 3-D cube statistics from the backend (the local block is only the decimated
    // preview). Fetched once per open; the Inspector "3D cube" rows are refreshed when it lands.
    QPointer<QLabel> m_cubeStatMedian;
    QPointer<QLabel> m_cubeStatStd;
    QPointer<QLabel> m_cubeStatSum;
    bool m_cubeStatsRequested{ false };   ///< guard: fetch only once per window
    /// Which fetch of the statistics is the latest: an answer to an earlier one
    /// (asked in a unit shown before a switch) is dropped.
    int m_cubeStatsGeneration{ 0 };
    bool m_cubeStatsFailed{ false };      ///< the backend answered without statistics
    std::optional<BackendCubeStatsResult> m_fullCubeStats;   ///< the backend's whole-cube scan
    /// Set while the backend's news is shown: an editor already on the backend's
    /// histogram only has its plot replaced, so what the user is typing survives.
    bool m_backendNewsShown{ false };
    /// What the loaded grid measured itself; empty until a grid is shown.
    std::optional<visivo::CubeGridStats> m_cubeGridStats;
    void fetchCubeStatsAsync();
    /// Fills the Inspector "3D cube" rows from the best numbers known so far.
    void refreshCubeStatRows();

    /// The renderer a product uses: "spectrum1d" (m_products1d) / "image2d" (m_products2d) / "".
    QString productRenderer(const QString &productId) const;
    /// True when @p productId is a product this window can mount in a pane — an image
    /// (m_products2d), a spectrum (m_products1d), or the PV diagram. Centralises the predicate
    /// used by activateSessionView / showProductInPane / the Show-in menu.
    bool isPaneRenderableProduct(const QString &productId) const;
    /// #5: keep the current probe spectrum as a 1-D product (the Spectra row's Keep (+)). A
    /// curve that is already kept is not kept again.
    void pinCurrentSpectrum();
    /// #5: promote a 2-D generator result (Line-width, …) to a first-class IMAGE product —
    /// cache it in m_products2d, register it (renderer "image2d"), and mount it in a free pane
    /// (no-steal), or refresh every visible copy on a recompute of the same stableKey.
    /// @p symmetricRange: a signed map (a residual, a Faraday depth) is shown over
    /// [−a, a], so a diverging colour map puts its neutral colour at zero.
    QString addImageProduct(const QString &kind, const QString &stableKey, const QString &label,
                            vtkImageData *img, const QString &unit, const QVariantMap &params,
                            const QString &lutName, bool symmetricRange = false,
                            const QList<ReplayStep> &replay = {});
    /// #5: spectrum1d twin of addImageProduct — promote a 1-D generator result (Stack, …) to a
    /// first-class SPEC product: cache it in m_products1d, register it (renderer "spectrum1d"),
    /// mount it in a free pane (no-steal), or refresh every visible copy on a recompute.
    QString addSpectrumProduct(const QString &kind, const QString &stableKey, const QString &label,
                               const QVector<double> &key, const QVector<double> &values,
                               const QString &xLabel, const QString &yLabel,
                               const QVariantMap &params);
    // #5b: the live Extract-Spectrum preview renders in a PANE (transitory "Spectrum at the probe (live)"
    // product), NOT a floating window. Started/stopped with the probe tool; updated on hover.
    QString m_spectrumLiveId;   ///< the transitory live product id (empty when the tool is off)
    /// The product that already holds the probed curve (same pixel, same numbers), or empty.
    /// A curve is kept exactly while such a product exists: ending the tool must not register
    /// it again, Keep (+) is off for it (also when the pixel is probed again later), and
    /// removing the product makes it available again. The live preview is not a kept product.
    QString keptProbeSpectrum() const;
    bool probeCurveKept() const { return !this->keptProbeSpectrum().isEmpty(); }
    /// The label of that product ("Spectrum 2"), so the pane can SAY the curve is already
    /// saved. Without it, ending the tool on an already-saved curve looked like the spectrum
    /// being thrown away.
    QString keptProbeSpectrumLabel() const;
    /// Write the live spectrum pane's state + the two ways out of the tool into
    /// its header (hover tracks / click pins / click again resumes).
    /// "pixel (x, y)  ·  live / saved as … / pinned": the state of the live spectrum, for a pane's
    /// qualifier and the spectrum row's.
    QString liveSpectrumQualifier() const;
    /// "Region  ·  full resolution / preview", likewise for the live region spectrum.
    QString liveRegionQualifier() const;
    void updateLiveSpectrumHeader();
    /// Start the live probe spectrum in the row; when it already runs, show it again if it is
    /// neither in the row nor on a pane.
    void startLiveSpectrum();
    void stopLiveSpectrum();    ///< drop the live pane + tree entry
    /// @p evenIfFrozen: the curve IS the frozen pixel's (a backend reply that
    /// arrived after the click that froze the probe), so it is shown anyway.
    /// The spectral axis changed: the live probe spectrum is drawn again on it. It is one pixel's
    /// measurement; only its x values depend on the axis, so they are re-derived and the values
    /// kept (no new request). A probe over a part of the cube is read again instead.
    void remapLiveProbeSpectrum();
    void updateLiveSpectrumPane(const QVector<double> &key, const QVector<double> &values,
                                const QString &pixelLabel, bool evenIfFrozen = false);
    // Last probe spectrum captured for pinning (filled on every probe update).
    QVector<double> m_lastProbeKey;
    QVector<double> m_lastProbeValues;
    QString m_lastProbeXLabel, m_lastProbeYLabel, m_lastProbeContext;
    /// The voxel the cached probe spectrum was taken at — probeVoxel itself keeps
    /// following the cursor after the probe stops, so a later pin must not read it.
    std::array<int, 3> m_lastProbeVoxel{ -1, -1, -1 };
    int m_pinnedSpectrumCount{ 0 };   ///< suffix for the next kept probe spectrum id/label
    int m_stackCount{ 0 };            ///< suffix for the next Stack SPEC product (each is distinct)

    void ensureMomentStats(Product2D &p);          ///< compute + cache the product's whole-map stats
    // The STATISTICS › 2D image block follows the ACTIVE 2-D pane (Slice or a Moment),
    // labelled by the pane, with the full stat set. There is ONE authoritative 2-D block —
    // no separate per-moment section duplicating the same numbers ((a)).
    void updateActiveMapStats();
    QPointer<QWidget> m_activeMapStatsSection;     ///< the single active-pane 2D stats block

    struct MomentProvenanceState
    {
        bool valid{ false };
        QString summary;
        QString details;
    };

    Ui::vtkWindowCube *ui;
    WorkspaceChrome *m_workspaceChrome = nullptr;   ///< shared command-bar + status-rail chrome
    QPointer<QSplitter> m_paneSplitter;             ///< central 3D+2D pane container (design #1d)
    QPointer<QSlider> m_cuttingPlaneOpacitySlider;  ///< re-hosted into the flat LAYERS section
    QPointer<QPushButton> m_animPlayBtn;    ///< re-hosted into SLICE ANIMATION
    QPointer<QComboBox>   m_animFpsCombo;
    QPointer<QComboBox>   m_animModeCombo;
    // Step 1 — centre toolbar + per-pane headers.
    QPointer<QFrame> m_pane3dFrame;                  ///< [header + 3D view] wrapper (active border)
    QPointer<QFrame> m_pane2dFrame;                  ///< [header + 2D view] wrapper
    QPointer<QLabel> m_pane3dDot;                    ///< active indicator dot (3D header)
    QPointer<QLabel> m_pane2dDot;                    ///< active indicator dot (2D header)
    QPointer<QHBoxLayout> m_pane3dHeaderControls;    ///< where setupRenderModeUi() drops Auto/Local/Remote
    int m_activePane{ 0 };                           ///< 0 = 3D, 1 = 2D
    // Focus mode (§4.2): remember the dock pair before collapsing so leaving it
    // restores exactly the previous state (it is a toggle, not a mode).
    bool m_focusPrevSessionCollapsed{ false };
    bool m_focusPrevInspectorCollapsed{ true };
    QPointer<QWidget> m_pane3dHeader;                ///< 3D header widget (click → active)
    QPointer<QWidget> m_pane2dHeader;                ///< 2D header widget
    QPointer<QToolButton> m_paneLinkedBtn;           ///< toolbar Linked chip (synced with m_actLinkViews)
    void setupPaneChrome();                          ///< centre toolbar + per-pane headers (Step 1)
    void setActivePane(int pane);
    // §5.1b: probe / region / PV act on a spectral cube; a moment map is collapsed in
    // velocity, so those tools are disabled (with a reason tooltip) while a moment pane is
    // active, on TOP of their backend-derived enable state. Re-enabled for Slice / cube.
    void applyMomentToolGate();
    bool m_momentToolGated{ false };     ///< true while the moment gate is disabling the tools
    /// Re-entrancy guard: the gate un-arms checkable tools, whose toggled()
    /// handlers reset region / probe state and call the gate right back.
    bool m_inToolGate{ false };
    bool m_pvBaselineEnabled{ false };   ///< PV's backend-derived enable (restore target)
    bool m_cubeActionsEnabled{ false };  ///< probe/region baseline (cube open + usable)
    /// Session-tree row → active pane: if a visible pane already shows the view/product,
    /// make it active; otherwise mount it in the active pane. @p viewTag is
    /// "view3d"/"slice2d"; @p productId targets a derived product (empty for view rows).
    void activateSessionView(const QString &viewTag, const QString &productId);
    /// Selection (not activation): focus the pane already showing that row, if any.
    void focusSessionViewIfVisible(const QString &viewTag, const QString &productId);
    // "Show in ▸": right-click a product in the tree → build a menu of visible panes + New
    // pane, mount the product there (duplicable). Renderable products only.
    /// "Show in ▸" for any Session Data row: an intrinsic view or a product.
    void showSessionRowContextMenu(const QString &viewTag, const QString &productId,
                                   const QPoint &globalPos);
    void showProductInPane(const QString &productId, int slot);
    // Pop-out: the same pane frame moves to its own window; the grid slot shows a placeholder.
    void detachPane(int slot);
    void bringBackPane(int slot);
    bool paneDetached(int slot) const;
    // The detached window's geometry is remembered by the PaneGrid, so a bring-back →
    // re-detach re-opens where the user left it.
    void refitDetachablePane(int slot);   ///< post-reparent render/refit per view kind
    void syncSessionTreeToActivePane();   ///< reverse sync: highlight the active pane's tree row
    /// The Session Data row of what the active pane shows (both empty: it has none). False while
    /// there is no pane in front to follow.
    bool activePaneRow(QString *viewTag, QString *productId) const;
    /// A row just selected by the code stands against what the pane in front shows now.
    void holdSessionRow();
    visivo::panes::RowFollow m_rowFollow;
    void pushProductPaneBadges();         ///< (#4) which pane(s) show each product → tree badges
    void refreshPaneActiveStyles();
    void refreshPaneInteractors();   ///< §5.1: only the active pane's interactor is live

    // ── §3.1/§3.2 pane model: 4 slots, a view registry, one reconcile ─────────
    // A pane shows one of the fixed views (3D / 2D slice / spectrum) OR an arbitrary
    // computed Product (a moment map, …) identified by its registry productId — so
    // two different moments can occupy two panes (§3.2). `kind` alone drives every
    // fixed-view branch; `productId` is meaningful only when kind == Product.
    enum class ViewId { None, View3D, Slice2D, Spectrum, Product };
    struct PaneView
    {
        ViewId kind{ ViewId::None };
        QString productId;   ///< only for Product
        bool operator==(const PaneView &o) const
        {
            return kind == o.kind && productId == o.productId;
        }
        bool operator!=(const PaneView &o) const { return !(*this == o); }
        bool isNone() const { return kind == ViewId::None; }
    };
    struct PaneSlot
    {
        QPointer<QFrame> frame;          ///< header + view, carries the active border
        QPointer<QWidget> header;        ///< click → active
        QPointer<QLabel> dot;            ///< active indicator
        QPointer<QToolButton> titleBtn;  ///< plain text @ 1 pane, dropdown @ >1
        QPointer<QLabel> qualifier;      ///< mono meta (e.g. "volume")
        QPointer<QWidget> viewHost;      ///< the mounted view is reparented in here
        QHBoxLayout *viewHostLayout{ nullptr };
        QHBoxLayout *controls{ nullptr };   ///< per-view control slot in the header
        QPointer<QToolButton> maxBtn;    ///< ⤢ maximize / ⤡ restore (§3.2)
        QPointer<QToolButton> lutBtn;    ///< §5.4 header LUT strip → colormap popover (2D panes)
        // The chrome pointers above belong to the shared PaneGrid (m_paneGrid), which also
        // owns the pop-out: the SAME frame (slot/product/LUT/badge preserved) lives
        // temporarily in its own top-level window and the grid keeps its place with a
        // "Pane N · detached" placeholder (no layout re-flow).
        PaneView view;
    };
    std::array<PaneSlot, 4> m_slots;

    /// Mount @p view in @p slot, or in a new pane when @p slot < 0 (grows the
    /// layout rather than stealing an occupied pane).
    void showViewInPane(const PaneView &view, int slot);

    /// Views displaced by a transient tool result, keyed by the BORROWER's product
    /// id — never by slot index: a 4→1 collapse moves pane views between slots, so
    /// a slot key goes stale and the displaced view is lost.
    QHash<QString, PaneView> m_borrowedPanes;
    /// True while this pane holds a product that displaced another view.
    bool paneIsLent(int slot) const;
    /// Put @p productId where it can be SEEN: a free pane, else grow the layout
    /// (1→2→4), else — only when @p mayBorrow — borrow the least relevant pane and
    /// remember what it showed. Returns the slot, or -1 when there is no room (the
    /// product then waits in Session Data). Mounts the view itself.
    /// @p avoidActivePane keeps the focused pane out of the candidates — right for
    /// a live tool preview (the focused pane is the source being hovered), wrong
    /// for a finished product, which may perfectly well fill the empty pane the
    /// user is looking at.
    int acquirePaneForProduct(const QString &productId, bool mayBorrow,
                              bool avoidActivePane = true);
    /// Show a map the user just computed (moment, line width, ...), by the rule of
    /// visivo::panes::slotForComputedMap. Returns the slot, or -1 when there is no room.
    int showComputedMap(const QString &productId);
    /// What the pane in @p slot holds; Shows: it shows the map @p productId.
    visivo::panes::MapPane mapPaneKind(int slot, const QString &productId = {}) const;
    /// What the pane menu does when @p cand is chosen for the pane in @p slot.
    void choosePaneView(int slot, const PaneView &cand);
    /// A click on the "2D Slice" row: the active pane that shows a map takes the channels.
    void showSliceFromRowClick(const QString &viewTag);
    /// Pick the pane cheapest to displace, recording its view. -1 if none may go.
    int borrowPaneSlot(const QString &productId);
    /// Give back every pane borrowed for @p productId.
    void releaseBorrowedPane(const QString &productId);

    /// The fixed 2-D slice / 3-D view is mounted in a VISIBLE pane. A tool binds
    /// to its view, so this — not which pane has the focus — is what gates it.
    bool slice2dVisible() const;
    bool view3dVisible() const;
    /// A view of @p kind is assigned to a slot, visible or not — the difference
    /// between "hidden by a maximize" and "not in the layout".
    bool viewAssigned(ViewId kind) const;
    /// A tool that draws on the 2-D slice / listens to the 3-D interactor is armed.
    bool anyTool2dArmed() const;
    bool anyTool3dArmed() const;
    /// The lasso was turned off by another tool, not by the user, and still holds its
    /// selection and controls (Esc closes it).
    bool lassoSuspended() const;
    /// This pane shows the view an armed tool is listening to. Such a pane keeps
    /// taking mouse input even when it is not the active pane — otherwise the
    /// user cannot select another pane (to reach its controls) without silently
    /// making the armed tool inert.
    bool paneIsArmedTarget(int slot) const;
    /// What an armed tool listens to (visivo::slicetool::ToolFamily), and what the pane
    /// shows as far as the tools care (#1001): the one place the two meet.
    visivo::slicetool::ToolFamily armedToolFamily() const;
    visivo::slicetool::PaneFacts slicePaneFacts(int slot) const;
    /// A press on a pane that is not the one the slice tool draws on moves the tool there
    /// (the swap arming does), through ONE path for every slice tool. Returns the slot the
    /// slice is in afterwards, or -1 when the press needs no move.
    int retargetSliceToolTo(int slot);
    /// Un-arm every armed interaction tool. True if any was armed (Esc).
    bool disarmArmedTools();
    /// The action of a cube pointer tool (the list is visivo::kCubePointerTools).
    QAction *pointerActionFor(visivo::CubePointerTool tool) const;
    /// The prompt over each pane that an armed tool listens to, from the one hint table
    /// (visivo::cubePointerToolHint): what to do, and that Esc cancels. Follows the armed
    /// state, so refreshPaneActiveStyles() calls it.
    void refreshToolHints();
    /// The shown hints placed again: the plot under them moved.
    void placeToolHints();
    std::array<QPointer<ViewHintLabel>, 4> m_toolHints;
    // §3.2 B3: each pane that shows a Product gets its OWN display-only Pane2DView
    // (independent camera / LUT / colorbar / WCS overlay), reading the shared per-product
    // imageData from m_products2d — so Moment 0 ∥ Moment 1 (and the same product twice)
    // render side by side without doubling the image memory. Lazily created per slot.
    std::array<Pane2DView *, 4> m_paneViews{ nullptr, nullptr, nullptr, nullptr };
    // The productId currently seeded into each slot's Pane2DView. lutInitialized() alone is
    // per-slot, so a slot reused for a DIFFERENT product would keep the old LUT; comparing
    // this reseeds the by-kind default on a product SWITCH while still keeping the pane's own
    // LUT on a same-product recompute (§5.3 / §5.4b).
    std::array<QString, 4> m_paneProductId;
    // Whether the user chose each slot's pane colour range, and the default it was seeded with
    // (MomentDisplayRange.h): only a chosen range survives a same-product recompute; a pane
    // still on its default takes the new map's default (issue #752).
    std::array<visivo::momentrange::PaneRangeState, 4> m_paneRange{};
    // §5.4b: a non-curated map picked via "More maps…" persists as a 7th entry (top of the
    // popover + dock combo) for THIS pane for the session, so it's re-selectable after
    // switching away. One per pane; a newer non-standard pick replaces it (never grows).
    std::array<QString, 4> m_paneCustomColorMap;
    Pane2DView *ensureSlotProductView(int slot);   ///< create + WCS-wire the slot's view

    // §5.2: the DISPLAY dock section follows the active pane. Page 0 = the 3D controls
    // (unchanged, holds m_uiAssembler/ui singletons); page 1 = the 2D/Moment pane page
    // (colormap + CARTA range presets + scale/symmetric) driving the active Pane2DView.
    QPointer<visivo::dock::CollapsibleSection> m_displaySection;   ///< DISPLAY: its title follows the pane

    // LAYERS rows kept so updateDisplaySectionForActivePane() can show only the
    // ones that act on the pane in front of the user.
    QPointer<QWidget> m_layerRowVolume;

    /// LAYERS \u25b8 3D rendering: hides the volume/isosurface without touching
    /// the Isosurface/Volume mode. Applied by apply3dRenderingVisibility().
    bool m_show3dRendering{ true };
    QPointer<QWidget> m_layerRowCuttingPlane;
    QPointer<QWidget> m_layerRowCuttingPlaneOpacity;   ///< indented, follows the checkbox
    QPointer<QWidget> m_layerRowCuttingPlaneColourMap;   ///< the slice's table, as the 2-D Display has it
    QPointer<QComboBox> m_planeLutCombo;
    bool m_planeRenderPending{ false };   ///< one 3-D repaint for the table changes of one turn
    /// The cutting plane wears the 2-D slice's table (lutSlice): this picker and the 2-D
    /// Display's change that one table.
    void setCuttingPlaneColorMap(const QString &name);
    void syncCuttingPlaneLutPicker();
    /// Any change of lutSlice (map, Edit, scale, clip, range, from either side): the
    /// picker shows it, and the 3-D view repaints the plane at once.
    void onSliceLutChanged();
    /// The cutting plane's colours changed: its 3-D bar, picker and picture follow.
    void refreshCuttingPlaneColours();
    QPointer<QWidget> m_layerRow3dWcsAxes;
    QPointer<QStackedWidget> m_displayStack;
    QPointer<QLabel> m_displayNoControls;   ///< page 2: a view with no colour map of its own here
    QPointer<QComboBox> m_paneLutCombo;
    QPointer<ValueLineEdit> m_paneRangeMin;
    QPointer<ValueLineEdit> m_paneRangeMax;
    QPointer<QWidget> m_paneScaleRow;      ///< slice + image products (linear/log/sqrt)
    QPointer<SegmentedToggle> m_paneScaleSeg;
    QPointer<QWidget> m_volumeScaleRow;      ///< Display > 3-D View: the volume's stretch (Volume mode)
    QPointer<SegmentedToggle> m_volumeScaleSeg;
    /// Page 2's Scale row, shown only while the PV diagram is the active pane:
    /// the diagram draws with its own colour scale, not a Pane2DView.
    QPointer<QWidget> m_pvScaleRow;
    QPointer<SegmentedToggle> m_pvScaleSeg;
    /// ... and its colour map (issue #581, vtkWindowCube_PvDisplay.cpp): the same
    /// list of maps as the other panes'. Its contours are a source of the
    /// Contours tool (vtkWindowCube_Contours.cpp).
    QPointer<QWidget> m_pvDisplayBox;
    QPointer<QComboBox> m_pvColourCombo;
    void buildPvDisplayControls(QWidget *page, QVBoxLayout *layout);
    /// Show the diagram's colour map in the control (visible only while the PV
    /// diagram is the active pane).
    void syncPvDisplayControls();
    /// The status-line summary of how the active pane's product was made
    /// ("Moment 0 · channels 1–512 · mask off"); hidden for other panes.
    void updateActiveProductSummary();
    QPointer<QWidget> m_sliceRangeLockRow; ///< 2D Slice only: one range for every channel
    QPointer<QCheckBox> m_sliceRangeLock;
    QPointer<QWidget> m_paneSymmetricRow;  ///< Moment only ("Symmetric about 0")
    QPointer<QCheckBox> m_paneSymmetric;
    bool m_applyingPaneDisplay{ false };   ///< guard dock↔pane two-way binding
    QWidget *buildPaneDisplayPage();       ///< the 2D/Moment DISPLAY page (page 1)
    void updateDisplaySectionForActivePane();   ///< header + page + field values

    /// Install a data-derived log floor on lutSlice before a switch into
    /// Mode::Log. False when the image has no positive values, in which case the
    /// caller must not change the mode. See the definition.
    bool anchorSliceLogFloor(LutScale::Mode mode);

    /// One tool, as it appears everywhere the tools are offered.
    struct CubeTool
    {
        QString group;
        QPointer<QAction> action;   ///< carries its own text, tooltip and state
    };

    /// THE list of this window's tools, grouped. One table feeding two places —
    /// the Tools menu and the Inspector's Analysis tab — because they were
    /// hand-written lists that had already drifted: the menu carried 31 entries
    /// in a flat run and the Analysis tab 11 of them. Add a tool here and it
    /// appears in both. (A third copy lived in the left dock; it was removed —
    /// that panel is for how a view is DRAWN, not for what can be computed.)
    QVector<CubeTool> cubeTools() const;

    // Two Tools entries were created as locals; kept so cubeTools() can list
    // them alongside the rest.
    /// Tooltips of every gated tool as first seen, so the pane gate can put them
    /// back instead of clearing them (the 3-D-only tools, Export
    /// Region, Send Slice to Image Viewer, Link Views — each carries an
    /// explanatory sentence the gate temporarily replaces with its reason).
    QHash<QAction *, QString> m_toolBaseTooltips;

    QPointer<QAction> m_actOpenInVR;
    /// Tools ▸ Views ▸ Open in VR Headset…: the backend's WebXR page on a Quest
    /// through adb, in this window's backend session (issue #172). Not the
    /// OpenXR offload above, which needs a VR runtime on this computer.
    QPointer<QAction> m_actOpenInVrHeadset;
    QPointer<VrHeadsetDialog> m_vrHeadsetDialog;
    void openInVrHeadset();
    /// This window's cube, session and token as the headset is given them.
    VrLink::Inputs vrHeadsetInputs() const;

    // ── Selections shared with the VR headset (issue #188) ───────────────────
    // vtkWindowCube_VrShare.cpp. The link follows the session's selection hub
    // once the headset was opened (or a selection sent): a headset selection is
    // shown here as the lasso's mask and statistics, with its record attached.
    QPointer<SharedSelectionLink> m_shareLink;
    QPointer<QAction> m_actShowInHeadset;

    // ── The headset of this session (issue #238) ─────────────────────────────
    // vtkWindowCube_VrActivity.cpp. The session's HeadsetHubLink (shared with
    // the other windows of the session) says which headset pages are open and
    // what they did: Tools ▸ Views ▸ Show on Headset sends this cube to the
    // newest page, Headset Activity lists what was done there (Inspector ›
    // Parameters, the tool-settings stack), each product opening in the
    // desktop's own viewer, and the headset's state is in the status bar.
    QPointer<HeadsetHubLink> m_headsetHub;
    QPointer<QAction> m_actShowCubeOnHeadset;
    QPointer<QAction> m_actHeadsetActivity;
    QPointer<QWidget> m_headsetActivitySettings;
    QPointer<QLabel> m_headsetActivityState;
    QPointer<HeadsetActivityList> m_headsetActivityList;
    QPointer<QCheckBox> m_headsetFollowLook;
    /// Watch: the headset's view in a window of its own (issue #281).
    QPointer<QPushButton> m_headsetWatch;
    QPointer<VrSpectatorWindow> m_headsetSpectator;
    QPointer<QLabel> m_headsetStatusLabel;
    bool m_headsetShowing{ false };
    /// Headsets (client ids) told a non-empty hidden-sources set (#974); a send in flight is
    /// followed by one more when the set changed meanwhile, so the last state wins.
    QSet<QString> m_catalogueFilterTold;
    bool m_catalogueFilterInFlight{ false };
    QString catalogueOverlayFrame;   ///< the parser's frame label of the overlay's positions
    bool m_catalogueFilterPending{ false };
    /// Follow the headset's look (issue #268): on unless the user unticked
    /// it, read from the app's settings when the window is made. Not the
    /// checkbox's state: the panel may never be built.
    bool m_headsetFollow{ true };
    /// The clip box the headset last set on this cube, applied while Follow is
    /// on (re-placed when the cube on screen is swapped).
    VrHub::Clip m_headsetClip;
    /// The look and clip already applied here (or found stale).
    VrHub::FollowMarks m_headsetFollowMarks;
    bool m_headsetCropping{ false };   ///< the volume is cropped to the headset's clip
    void setupHeadsetHub();
    void refreshHeadsetPresence();
    void refreshHeadsetActivity();
    void refreshHeadsetActivityEnabled();   ///< greyed with no headset and no activity
    void ensureHeadsetActivityPanel();
    void showCubeOnHeadset();
    /// The catalogue sources hidden here go to the headsets showing this cube (#974), which drop
    /// them from their own catalogue layer. @p force: the set changed (every headset is told,
    /// Show all included); else only a headset not yet told gets a non-empty set.
    void syncCatalogueFilterToHeadset(bool force, const QString &shownClient = {});
    void watchHeadset();
    void openHeadsetProduct(const VrHub::Event &event);
    void openHeadsetSpectrum(const VrHub::Event &event, const VrHub::Product &product);
    /// A catalogue classified in the headset (issue #279): its sources in the
    /// catalogue table, and Save VOTable for the backend's file.
    void showHeadsetClassification(const VrHub::Event &event, const VrHub::Product &product);
    void saveHeadsetClassification();
    QString m_headsetClassificationFile;          ///< its VOTable in the Workspace Exports ('' none)
    QPointer<QPushButton> m_saveClassificationButton;
    /// A PV made in the headset, opened in this cube's PV view (issue #249):
    /// the view's row carries the headset's record instead of a second row.
    struct HeadsetPv
    {
        VrHub::Event event;
        VrHub::Product product;
        std::vector<std::array<double, 2>> vertices;
        int width{ 1 };
    };
    std::optional<HeadsetPv> m_headsetPvAsked;   ///< sent to the PV view, not shown yet
    std::optional<HeadsetPv> m_headsetPvShown;   ///< the PV row carries its record
    QString m_headsetPvShownRow;   ///< ... that row: a PV diagram of this window (#1028)
    /// Called with every PV result before its row is registered: the cut the
    /// headset asked for (or the same one recomputed) gets the headset's
    /// parameters, replay and caveat; any other cut gives the headset's
    /// record back its own row.
    void adoptHeadsetPv(const std::vector<std::array<double, 2>> &vertices, int width,
                        QVariantMap &params, QList<ReplayStep> &replay, QString &caveat);
    /// Record a product of the headset once in Provenance (stable id).
    void recordHeadsetProduct(const VrHub::Event &event, const VrHub::Product &product,
                              const QString &renderer = QString());
    /// Follow the headset's look: its latest look and clip of this cube, while
    /// the headset shows it (VrHub::nextToFollow), with a word in the status bar.
    void followHeadsetLook();
    /// A variable the headset switched to from this cube (issue #317,
    /// VrHub::fieldToFollow): its window brought forward, or its Field
    /// product opened, while Follow the headset's look is on.
    void followHeadsetField();
    /// What a look from the headset changed here, for the status bar.
    struct HeadsetLookApplied
    {
        bool colormap{ false };
        bool threshold{ false };
        QString unmatchedColormap;   ///< the headset's, with no counterpart here
    };
    HeadsetLookApplied applyHeadsetLook(const VrHub::Look &look);
    /// The clip box on the 3-D volume (none: the whole cube).
    void applyHeadsetClip();
    QPointer<QPushButton> m_lassoShowInHeadsetBtn;
    QPointer<QLabel> m_lassoShareLabel;
    visivo::SharedSelectionOrigin m_lassoMaskShared;   ///< where the mask on screen came from
    void setupShowInHeadsetAction();
    void startSelectionShare();
    void showSelectionInHeadset();
    void onSharedSelectionReceived(const visivo::SharedSelectionInfo &info, const QByteArray &mask,
                                   qint64 elapsedMs, bool own);
    /// A selection made (or cleared) here replaced what the hub's link showed.
    void noteLocalShareSelection();
    void addLassoShareControls(QWidget *body, QVBoxLayout *outer);
    void refreshShowInHeadset();

    // ── Spectral line fit (issue #492) ───────────────────────────────────────
    // Several Gaussian or Lorentzian lines and a baseline fitted to the
    // spectrum in the active pane. Switched on from Tools (or the SPECTRUM
    // panel's Fit Lines button); the parameters live in Inspector ▸ Parameters
    // (LineFitSettings), the drawing and the call in the pane's ProfileWidget.
    // A fit is a product with its replay record (vtkWindowCube_LineFit.cpp).
    QPointer<QAction> m_actLineFit;
    QPointer<LineFitSettings> m_lineFitSettings;
    QPointer<ProfileWidget> m_lineFitTarget;     ///< the pane the settings drive now
    QVector<QMetaObject::Connection> m_lineFitConnections;
    /// Where the spectrum in a pane came from, as far as it can be replayed.
    struct LineFitSource
    {
        QString productId;                ///< the spectrum product shown in the pane
        QString label;
        QString region;                   ///< "Circle 1 (circle)" or "pixel (10, 8)"; empty for a derived one
        QList<ReplayStep> extraction;     ///< the calls that give the spectrum again; empty when none can
        QVariantMap origin;               ///< ProductOrigin: the geometry, for the Session Data row
        QString caveat;                   ///< why the record alone does not replay it
    };
    /// The source of each pane's fit as it was when the fit was DISPATCHED. The
    /// pane can be given another view while the call runs (its profile is parked
    /// with the spectrum it held), so the record and the table must not ask the
    /// slot again.
    QHash<QObject *, LineFitSource> m_lineFitSources;
    LineFitSource lineFitSourceOfFit(ProfileWidget *target) const;
    void setupLineFitTool();
    void refreshLineFitTarget();                 ///< follow the active spectrum pane
    void runLineFit();
    void onLineFitFinished(ProfileWidget *target, bool ok);
    void recordLineFit(ProfileWidget *target);
    void saveLineFitTable();
    LineFitSource lineFitSource(ProfileWidget *target) const;
    visivo::linefit::FitProvenance lineFitProvenance(ProfileWidget *target,
                                                     const LineFitSource &source) const;

    // ── Moment-map texture tools (issue #29) ─────────────────────────────────
    // The image viewer's angular power spectrum and skeleton / void detector,
    // on the moment map on screen. The backend tools read a dataset, so the
    // moment is first written to the Workspace Exports and opened there; the
    // dataset is reused while that moment's pixels are unchanged.
    QPointer<QAction> m_actMomentPower;
    QPointer<QAction> m_actMomentSkeleton;
    QPointer<AngularPowerSettings> m_momentPowerSettings;
    QPointer<SkeletonSettings> m_momentSkeletonSettings;
    bool m_momentMapToolBusy{ false };
    int m_momentSkeletonRuns{ 0 };
    /// A moment written out for the map tools: its dataset on the backend, and
    /// the recipe (and generation) it was written from.
    struct MomentDataset
    {
        QString datasetId;
        QString path;
        int generation{ -1 };
        visivo::cosmology::MomentSource source;
    };
    QHash<QString, MomentDataset> m_momentDatasets;   ///< moment productId → its dataset
    QHash<QString, std::shared_ptr<BackendAngularPowerResult>> m_momentPowerSpectra;
    QHash<QString, visivo::PowerSlopeOptions> m_momentPowerFits;
    QHash<QString, QString> m_momentPowerLabels;
    void setupMomentMapTextureTools();
    /// The moment map the tools act on: a visible moment pane, else the moment
    /// computed last; empty when there is none.
    QString momentProductForMapTools() const;
    QString momentMapToolSourceText() const;
    void refreshMomentMapToolSources();
    void runMomentAngularPower();
    void runMomentSkeleton();
    /// Write the moment out (or reuse the dataset already written), then run
    /// @p analysis with its dataset id on a pool thread. @p done gets its result
    /// on the GUI thread.
    /// @p stopped, when given, is called instead of @p done when the run was
    /// cancelled or its moment removed meanwhile, so a tool that holds its own
    /// "busy" until the answer can let go of it.
    template <typename Result>
    void withMomentDataset(const QString &title, const QString &momentProductId,
                           std::function<Result(BackendClient &, const QString &)> analysis,
                           std::function<void(const Result &, const MomentDataset &,
                                              const QString &error)> done,
                           std::function<void()> stopped = {});
    void showMomentPowerSpectrum(const QString &productId);

    // ── Gaussian components of a region (issue #493) ─────────────────────────
    // The image viewer's component fit (ImageFitController, one logic path and
    // one Inspector block for both), on the 2-D slice or the moment map of the
    // pane the user is working in. A slice is fitted on the cube's own dataset,
    // a moment on the file it was written to (withMomentDataset).
    QPointer<QAction> m_actImageFit;
    QPointer<ImageFitController> m_imageFit;
    void setupImageFit();

    /// Rebuild the Tools menu from cubeTools(), one submenu per group.
    void regroupToolsMenu();
    /// Which Tools submenu holds each tool (filled by regroupToolsMenu).
    QHash<QAction *, QPointer<QMenu>> m_toolSubmenu;
    /// A disabled line under a greyed-out tool saying why, in the menu itself.
    /// macOS shows no tooltip for a disabled item of its native menu bar, so
    /// the gate's reason (tooltip + status tip) never reached a menu user.
    QHash<QAction *, QPointer<QAction>> m_toolGateNotes;
    void refreshToolMenuGateNotes();
    /// Rebuild the View menu in a deliberate order (Workspace / Display /
    /// Animation / Data, then the developer entries). Runs once, after every
    /// entry exists.
    void regroupViewMenu();


    /// Push m_show3dRendering onto both 3-D props and repaint.
    void apply3dRenderingVisibility();

    /// Cube channel containing world Z, or -1 when outside / unavailable.
    int channelAtWorldZ(double worldZ) const;

    /// Place / hide the sphere marking the last 3-D pick.
    void showPick3dMarker(const double world[3]);
    void hidePick3dMarker();

    /// March the click ray through the cube and return the voxel that produced
    /// the pixel, using the criterion implied by the current blend mode.
    /// False when the ray misses the cube or finds nothing above threshold.
    bool pickVolumeAlongRay(vtkRenderer *renderer, const int displayPos[2],
                            double worldOut[3], int &channelOut) const;

    /// Show the indented Opacity row only on the 3-D pane with the plane on.
    void updateCuttingPlaneOpacityRowVisibility();
    void showPaneLUTCustomizer();          ///< Edit → the active pane's own LUT
    Pane2DView *activePane2DView() const;  ///< m_paneViews[m_activePane] if it's a Product pane
    // §5.4 follow-up: the DISPLAY page drives EITHER a Product pane (its own Pane2DView) or
    // the 2D Slice (the shared lutSlice/m_sliceScaleMode). These dispatch on the active kind
    // so the page handlers and updateDisplaySectionForActivePane() stay agnostic.
    bool activePaneIsSlice() const;
    vtkImageData *activeDisplayImageData() const;
    QString activeDisplayColorMapName() const;
    LutScale::Mode activeDisplayScale() const;
    double activeDisplayRangeLo() const;
    double activeDisplayRangeHi() const;
    std::array<double, 2> activeDisplayRange() const;   ///< both, as applied
    void setActiveDisplayColorMap(const QString &name);
    void setActiveDisplayScale(LutScale::Mode mode);
    void setActiveDisplayRange(double lo, double hi);
    /// A chosen range on the map pane in @p slot (Clip fields, the histogram's markers).
    void setPaneDisplayRange(int slot, double lo, double hi);
    /// The 2-D slice's colour range as the user chose it (Clip fields, a percentile, the
    /// histogram's markers): locks it for the next channel and shows it in the fields at once.
    void applySliceDisplayRange(double lo, double hi);
    bool activeDisplayInvert() const;
    void setActiveDisplayInvert(bool on);
    void resetActiveDisplayLut();               ///< §5.4 popover Reset → default LUT by kind
    void showActiveDisplayLUTEditor();
    void applyPaneDisplayRange(bool fromMin);   ///< Clip field → active pane setRange
    /// The units beside the Threshold, Clip and colour map editor fields.
    void refreshValueUnits();
    // §5.4: the header LUT strip is a shortcut button — click activates the pane + opens a
    // popover (colormap list + Edit LUT… · Invert · Reset), writing the same per-pane state.
    void refreshPaneLutStrip(int slot);         ///< update the strip swatch + visibility
    void showPaneLutStripPopover(int slot);     ///< the colormap popover for a pane
    bool volumeLutStripShown() const;           ///< 3-D pane's swatch: Volume mode only
    void refresh3dPaneLutStrips();              ///< the swatch(es) of the pane(s) showing the 3-D view
    void pickVolumeColorMap();                  ///< More maps… for the volume: pick, then apply
    void showMoreColorMapsDialog();             ///< §5.4b full-registry picker (minus MinMax)
    void flashPaneLutStrip(int slot);           ///< §5.5: ~400ms confirmation flash on a receiver
    bool m_sliceInvert{ false };                ///< slice LUT inverted (Pane2DView tracks its own)
    void propagatePaneLutWithinWindow(int srcSlot);   ///< §5.5 Linked·LUT: same-product panes (full)
    void propagatePaneRangeWithinWindow(int srcSlot);
    std::vector<int> linkedRangePeers(int srcSlot) const; ///< §5.5: range only (cheap, for live drag)
    void propagate2DCamera(int srcSlot);              ///< Linked 2D: sync pan/zoom to same-WCS image panes
    int m_paneCount{ 1 };                 ///< 1 / 2 / 4 (spec §3.1 default is 1)
    QPointer<PaneGrid> m_paneGrid;        ///< the slots' chrome, columns and pop-out (shared with the particle window)
    QPointer<QSplitter> m_leftColumn;     ///< slot 0 (top) + slot 2 (bottom): the grid's
    QPointer<QSplitter> m_rightColumn;    ///< slot 1 (top) + slot 3 (bottom): the grid's
    QPointer<QWidget> m_viewParkingLot;   ///< hidden holder for off-screen views
    // 2-pane direction: Auto derives from the container width; Rows/Cols is the
    // user's explicit override (second click on the "2" glyph), persisted (§3.1).
    enum class PaneDirection { Auto, Rows, Cols };
    PaneDirection m_paneDirection{ PaneDirection::Auto };
    bool m_paneAppliedStacked{ false };   ///< how applyPaneLayout() last arranged two panes
    QPointer<QWidget> m_momentEmptyState;    ///< shown in a Product moment slot with no computed map
    QPointer<QWidget> m_spectrumEmptyState;  ///< shown in a Spectrum slot with no probe yet
    // A None pane shows a neutral "No product available" state. Unlike moment/spectrum
    // (one on screen at a time), SEVERAL panes can be None at 4-up, so this is per-slot
    // (a QWidget lives in one parent) rather than a shared singleton.
    std::array<QPointer<QWidget>, 4> m_noProductState;
    QWidget *noProductStateWidget(int slot);
    QWidget *emptyStateWidget(const PaneView &v);  ///< lazily builds the "what's missing + action" block
    bool viewHasData(const PaneView &v) const;     ///< false → mount the empty state, not the render
    QPointer<PaneToolbar> m_paneToolbar;           ///< the strip above the grid (shared with the particle window)
    QPointer<SegmentedToggle> m_paneCountToggle;   ///< its 1/2/4 toggle
    QPointer<SegmentedToggle> m_pick3d2d;
    QPointer<SegmentedToggle> m_renderModeSeg;   ///< Auto/Local/Remote — re-hosted into the View3D slot
    QPointer<QWidget> m_renderModeSlot;          ///< m_renderModeSeg as the header hosts it
    QPointer<QLabel> m_linkedQualifier;          ///< "camera · channel · LUT" (narrows at 4 panes)
    QString m_momentPipelineProductId;           ///< which product's image is loaded in m_vtkMoment (§3.2 B2)
    QString m_lastComputedMomentProductId;       ///< most recently computed moment (may be off-screen, §3.2)

    QWidget *viewWidget(const PaneView &v) const;  ///< the render widget for a view (Product→moment pipeline in B2)
    QString viewTitle(const PaneView &v) const;
    QList<PaneView> availableViews() const;        ///< fixed views + every renderable product (dropdown order)
    void loadProductIntoMomentPipeline(const QString &productId, bool force = false);  ///< swap the single moment pipeline's image
    /// Gives the single moment pipeline back its one-pixel placeholder, so the
    /// image of a product that was removed is not kept alive by it (#683).
    void emptyMomentPipeline();
    void buildPaneSlots();                     ///< construct the 4 slot frames + columns
    void assignViews(const std::array<bool, 4> &visible);   ///< fill empty VISIBLE slots (§3.3)
    void clearViewFromOtherSlots(int keepSlot);  ///< one slot per RENDER WIDGET (3D + shared 2D pipelines)
    bool paneStacked() const;   ///< 2-pane direction: explicit override, else width-derived
    /// The 4 → 1 swap of the active pane's view into slot 0, kept so that growing back undoes it.
    struct SurvivorSwap
    {
        int slot{ -1 };            ///< where the survivor came from
        PaneView survivor;         ///< what slot 0 holds now
        PaneView formerFirst;      ///< what slot 0 held, now in `slot`
    };
    SurvivorSwap m_survivorSwap;
    bool m_restoringLayout{ false };           ///< suppress saveLayoutSettings during restore
    bool m_layoutFrozen{ false };              ///< the window is going away: its saved layout is final
    int firstVisibleSlot() const;
    void mountView(int slot);                  ///< reparent the slot's view out of the parking lot
    void parkView(int slot);                   ///< reparent a slot's view into the parking lot
    void refreshPaneChrome();                  ///< dots, titles, qualifiers, per-view controls
    void refreshPaneCursors();                 ///< arrow on non-active 2D data area, crosshair on active (§3.2)
    void syncPick3d2d();                        ///< keep the 1-pane 3D/2D toggle in step with slot 0's view
    // Fullscreen ⤢ (§3.2): maximize one pane WITHIN the workspace (no showFullScreen).
    // We remember the pre-maximize pane count + active pane and just toggle frame /
    // column visibility, so restore re-applies the saved arrangement with no re-render.
    int m_maximizedPane{ -1 };                 ///< -1 = not maximized, else the slot index
    int m_preMaxPaneCount{ 1 };
    int m_preMaxActive{ 0 };
    QPointer<QShortcut> m_escRestoreShortcut;  ///< enabled only while maximized (§3.2)
    // Click-to-activate (§3.2): the whole gesture that activates a non-active 2D pane
    // is swallowed (press + release + the trailing double-click), so an armed tool
    // fires only on the NEXT, separate click — not on the activating click.
    QPointer<QWidget> m_paneActivationGesture;
    // A press swallowed because it moved the slice tool to another pane (#1001): the release of
    // that gesture arrives on the old widget and goes to the slice, which got the press.
    QPointer<QWidget> m_retargetFrom;
    QPointer<QWidget> m_retargetTo;
    bool m_retargetReleased{ false };   ///< the button came up before the move was done
    void maximizePane(int slot);
    void restorePaneMaximize();
    void saveLayoutSettings();                 ///< §4.3 (layout_v2/cube/)
    void restoreLayoutSettings();
    /// The arrangement of the window as plain values: the panes (how many, which
    /// way, what each shows), the splitters, and the two docks. The settings
    /// above store it; a step of a run's timeline hands it to the next window.
    struct PaneLayoutState
    {
        bool valid{ false };
        int paneCount{ 1 };
        int paneDirection{ 0 };
        QList<int> viewKinds;
        QStringList viewProducts;
        /// Per slot, the name of the output's variable the pane shows (empty: none). By name,
        /// because the row ids of another output's window differ (#798).
        QStringList viewVariables;
        /// Per slot, the fields added to the pane that shows a variable (#825), by name, as one token
        /// each (PaneFields.h).
        QStringList viewFields;
        /// Per slot, the colour map and stretch of the pane's variable and of each added field, by
        /// name, as one token each (PaneFields.h, #832). Empty in a layout saved before.
        QStringList viewLooks;
        /// The window's own view (its slice and its 3-D box), as the tokens above are (#837): the
        /// names of the fields added to it in their order, and the looks of its slice and of those
        /// fields. Empty in a layout saved before.
        QString mainFields;
        QString mainLooks;
        int activePane{ 0 };
        /// The spectrum row's state (SpectrumRowModel.h): empty in a layout saved before it.
        QString spectrumRow;
        QByteArray splitterState, leftColumnState, rightColumnState;
        bool sessionCollapsed{ false };
        bool inspectorCollapsed{ true };
        int inspectorTab{ -1 };
    };
    /// @p resolveDirection: a 2-pane split left on Auto is named (side by side or
    /// stacked) as it is now, for a window that is not the same size.
    PaneLayoutState captureLayout(bool resolveDirection = false) const;
    void applyLayoutState(const PaneLayoutState &state);
    void applyDockState(const PaneLayoutState &state);

public:
    /// What one Stokes companion-discovery pass found.
    ///
    /// Public because the two workers that FILL it are free functions running
    /// off-thread in vtkWindowCube_Polarisation.cpp; the member that consumes
    /// it is applyStokesCompanionScan(). Holds no pointers into the window, so
    /// it survives the window closing mid-scan.
    struct StokesCompanionScan
    {
        QString error;
        QHash<QString, QString> ids;      ///< role → session dataset id
        QHash<QString, QString> names;    ///< role → file name, for the message
        QHash<QString, QString> failed;   ///< role → why it could not be opened
        QStringList missing;              ///< roles no candidate name matched
    };

    /// A SoFiA-2 run of the source-finding dialog (MainWindow owns the dialog,
    /// this window owns the dataset): registered as a product of this cube, so
    /// the parameters that ran, suggested or edited, are in Provenance and the
    /// exported recipe, and the row reopens the mask from "Output path".
    void recordSourceFindRun(const QString &label, const QVariantMap &params,
                             const QList<ReplayStep> &replay);
    /// The volume blend mode to open with (0 Composite, 1 MIP, 2 MinIP), set
    /// by the host before the volume is built: menu, sidebar and a remote
    /// session follow it. MIP for a SoFiA-2 label mask (visivo::isSofiaMaskPath).
    void setOpenBlendMode(int idx) { this->applyCopilotBlendMode(idx); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;   ///< pane-header click → active
    /// Window activation is when the set of OTHER open windows can have changed
    /// unnoticed (an image viewer opened or closed), which gates Send Slice to
    /// Image Viewer — so the tool gate is re-run here rather than going stale.
    void changeEvent(QEvent *event) override;
    // Former SidebarPanel pages, migrated into the Inspector's Properties tab
    // (design #1d — no separate rail in the central widget). Built in
    // setupSidebar(), reparented in setupInspector().
    QPointer<QWidget> m_hiddenPageHolder;  ///< hidden container so no page is a free child of the window
    QPointer<QWidget> m_inspectorPage3d;
    QPointer<QWidget> m_inspectorPage2d;
    QPointer<QWidget> m_inspectorPageInfo;
    QPointer<QWidget> m_orphanToolsPage;   ///< kept alive, not shown (Analysis tab supersedes it)
    const QString filepath;
    const QString remoteBackendUrl;
    /// The backend is on THIS machine (loopback host, unless the backends
    /// registry lists that URL as a remote node reached through a tunnel). It
    /// changes what a recommendation to render remotely actually buys: no
    /// transfer is saved, only the client's own GPU memory.
    bool backendIsLocal() const;
    /// Path of the app's Settings.ini, for cheap raw QSettings reads/writes.
    /// NOT via Settings: that constructor launches python3 with 30-second
    /// synchronous waits to locate an interpreter, which must not happen on a
    /// UI path (main.cpp avoids it the same way for the theme).
    static QString settingsIniPath();
    /// Datasets for which the user dismissed the remote-rendering suggestion.
    static QStringList remoteRecommendDismissed();
    static void dismissRemoteRecommend(const QString &datasetKey);
    /// Key for the persisted dismissal: the dataset path is not enough, because
    /// the list is application-wide and the same path on two backends is two
    /// different cubes.
    QString remoteRecommendKey() const;
    /// Fetch the whole cube at full resolution (the tail of View ▸ Load Full
    /// Resolution, without its warning dialog — callers that have already told
    /// the user the cost use this).
    void startFullResolutionLoad();
    /// Fill in a baseline product once its result arrives: the new dataset id and
    /// the output path go into the params, so the row survives its dialog and can
    /// be reopened from Session Data.
    /// Double-click on a product with no window: reopen the FITS it left behind.
    void reopenProductFromFile(const QString &productId);
    /// (#883) The visibility box of a product row: whether the product has a window
    /// on screen (nullopt: nothing to put away), what an untick and a tick do, and
    /// the rewrite of the boxes from what is shown.
    std::optional<bool> productShown(const AnalysisProduct &product) const;
    void setProductShown(const QString &productId, bool shown);
    void refreshProductChecks();   ///< queued: many calls in one turn make one walk
    void applyProductChecks();
    bool m_productChecksQueued{ false };
    QSet<QString> m_recordedProducts;   ///< products whose numbers window was shown here
    /// Put a measurement's recorded numbers back on screen, rebuilt from the
    /// product's params. A statistics product has no file and no pane, so this
    /// is what "open" means for it.
    void showRecordedResult(const AnalysisProduct &product);
    // ── The row of results under the panes (#948) ────────────────────────────────
    // The numbers of a tool (the noise estimate, a recorded result reopened from Session Data) are
    // tabs of the same row the image window uses (ResultPlotRow, ToolResultDialog hosted in it),
    // not free windows. It sits under the spectrum row, hidden until a result opens.
    void buildResultRow(QSplitter *outer);
    /// Take @p result into a tab named @p title; a result of the same @p key replaces its tab.
    void addResultPlot(QWidget *result, const QString &title, const QString &key);
    /// The tab that shows the recorded result of @p productId, or null; and closing it.
    QWidget *recordedResultTab(const QString &productId) const;
    void closeRecordedResult(const QString &productId);
    QPointer<ResultPlotRow> m_resultRow;
    /// The products whose result is a tab of m_resultRow (#1005): show, put away, reopen, Remove.
    ResultTabs m_resultTabs;
    // ── A cube a tool wrote into Workspace Exports (#998): baseline, box mask, sub-cube,
    // lasso mask. One Session Data record of it, and one way to open it. ───────────────────
    /// Register (or, with the same @p stableId, update) the row of the cube at @p outputPath,
    /// dataset @p datasetId of this session. @p recipe is how it was made. The row owns the
    /// dataset (removing it frees it); the file is a Workspace Export and stays.
    QString recordResultCube(const QString &kind, const QString &label, const QString &outputPath,
                             const QString &datasetId, const QVariantMap &recipe,
                             const QString &stableId = QString(),
                             const QList<ReplayStep> &replay = {},
                             const QString &replayCaveat = QString());
    /// Open the cube of row @p productId in a new cube window: what Open, Enter and the
    /// right-click menu do.
    void openResultCube(const QString &productId);
    /// Say in the status bar that a result cube was saved, with an Open button beside the
    /// message for a while (no dialog: the work goes on). @p text is one line.
    void announceResultCube(const QString &text, const QString &productId);
    QPointer<QPushButton> m_resultOpenButton;   ///< the Open of the last announcement
    /// Undo a half-started switch to remote rendering (guard, ticker, buttons,
    /// mode badge) and say why in the banner.
    void abortRemoteSwitch(const QString &reason);
    /// True only across the connectToSession() call, whose internal reset emits
    /// a Disconnected that is not a failure.
    bool m_ignoreSyntheticDisconnect{ false };
    /// Bumped whenever a switch to remote rendering is cancelled or times out,
    /// so a create_session reply that lands afterwards knows it is stale.
    quint64 m_remoteSwitchGeneration{ 0 };
    const QString remoteDatasetId;
    const QString remoteSessionId;
    const QString remoteBackendToken;
    /// Every backend dataset this window opened or was given: its own, the
    /// ones of added fields, baseline/lasso/mask cubes and moment maps. Each
    /// goes when its layer or product is removed, all of them when the window
    /// goes, unless another window or dialog still holds it (#683).
    visivo::DatasetHolds m_datasetHolds;
    /// product id -> the backend dataset that product opened and owns
    QHash<QString, QString> m_productDatasets;
    /// This window now holds @p datasetId (opened on its backend and session).
    void holdBackendDataset(const QString &datasetId);
    /// Lets go of @p datasetId; the backend closes it when this was the last user.
    void releaseBackendDataset(const QString &datasetId);
    /// The dataset a product opened is its own: kept while the product lives.
    void holdProductDataset(const QString &productId, const QString &datasetId);
    const int remoteDatasetWidth;
    const int remoteDatasetHeight;
    const int remoteDatasetDepth;
    const std::array<double, 3> remoteDatasetSpacing;
    const std::array<double, 3> remoteDatasetOrigin;
    const std::array<QString, 3> remoteDatasetCtype;
    const std::array<QString, 3> remoteDatasetCunit;
    const std::array<double, 3> remoteDatasetCrval;
    const std::array<double, 3> remoteDatasetCrpix;
    const std::array<double, 3> remoteDatasetCdelt;
    QString remoteDatasetRadesys;   ///< header RADESYS, "" when absent (setSkyFrame)
    double remoteDatasetEquinox{ std::numeric_limits<double>::quiet_NaN() };   ///< header EQUINOX
    const QString remoteDegenerateAxesSummary;
    const QString remoteSpectralAxisType;
    const QString remoteSpectralAxisUnit;
    const QString remoteWcsStatus;
    const QString remoteWcsWarningMessage;
    bool wcsDiagnosticPublished{ false };

    QPointer<LUTCustomizerDialog> lutCustomizer;   ///< 2D slice/moment LUT editor
    bool m_sliceLutDialogEditing{ false };         ///< its own Apply is being answered
    // STEP6-P4: the shared LUT customizer edits EITHER lutSlice or lutMoment, decided at init
    // time. Its lutUpdated callback fires later (non-modal), when viewingSlice() may have changed,
    // so remember which LUT the dialog actually targets — only a SLICE edit broadcasts the slice
    // colour to linked peers.
    bool m_lutCustomizerTargetsSlice{ false };
    QPointer<LUTCustomizerDialog> lutCustomizer3D; ///< 3D volume LUT editor
    QPointer<LUTCustomizerDialog> m_paneLutCustomizer;  ///< §5.2: per-pane (Pane2DView) LUT editor
    QPointer<Pane2DView> m_paneLutTarget;               ///< the pane the dialog is editing
    bool m_paneLutDialogEditing{ false };               ///< its own Apply is being answered

    // The colour map editor as a panel under the panes. One editor, bound to what
    // the active pane shows: the 2-D slice or moment, a product pane, or the 3-D
    // volume.
    using LutPanelTarget = visivo::LutPanelTarget;
    void setupLutPanel();
    LutPanelTarget resolveLutPanelTarget() const;
    visivo::LutPaneId activeLutPaneId() const;   ///< the active slot and what it shows
    /// Bind the panel to the active target. Without @p force only when the target
    /// or its data changed; @p only restricts a forced rebind to one target.
    void bindLutPanel(bool force, LutPanelTarget only = LutPanelTarget::None);
    /// The Edit buttons, when the user chose the panel: show it on @p target.
    bool openLutPanelFor(LutPanelTarget target);
    QPointer<LutPanelDock> m_lutPanel;
    LutPanelTarget m_lutPanelBound{ LutPanelTarget::None };
    const void *m_lutPanelImage{ nullptr };      ///< identity of what it is bound to
    const void *m_lutPanelLut{ nullptr };
    QPointer<Pane2DView> m_lutPanelPane;
    LutPanelTarget m_lutPanelWant{ LutPanelTarget::None };   ///< an Edit button's request
    visivo::LutPaneId m_lutPanelWantPane;                    ///< ... valid for this pane, showing this
    bool m_lutPanelEditing{ false };   ///< an edit is being applied: do not rebind under it
    // A field added with Add Field (#825): the card selected in FIELDS is what the panel
    // edits, on that field's plane of the slice on screen.
    QString m_lutPanelField;                              ///< the field the Field target is bound to
    int m_lutPanelFieldSlot{ -1 };                        ///< ... on that pane (-1: the window's own view)
    void onFieldLutEdited(LUTCustomizerWidget *editor, int slot, const QString &fieldName);
    /// The panel edits @p fieldName's colour map (this window's own field: the active pane's).
    void followFieldInLutPanel(const QString &fieldName);
    /// "Edit colour map" on a field's card: the panel, or the dialog the user chose instead.
    void editFieldColourMap(const QString &fieldName);
    void showFieldLUTCustomizer();
    void rebindFieldLutDialog();
    /// The slice on screen changed or its plane arrived: the panel and the floating editor of
    /// a field read that plane.
    void fieldEditorsFollowPlane();
    /// The editors show the range the field's table holds now (the bar's), for the ends the user
    /// is not in the middle of typing: the composite rebuilds the table after a plane arrives
    /// and after every edit, and the editors have to read what it made.
    void syncFieldEditorRanges();
    /// The range the field's plane \a img is drawn over (a typed end is the user's, an auto one
    /// follows the plane, as the composite does), put into the field's table; returned.
    std::array<double, 2> applyFieldPlaneRange(FieldLook &f, vtkImageData *img);
    QPointer<LUTCustomizerDialog> m_fieldLutCustomizer;
    QString m_fieldLutCustomizerField;   ///< the field the floating editor was opened on
    int m_fieldLutCustomizerSlot{ -1 };  ///< ... and the pane it is added to (-1: the window's view)
    /// The plane the floating editor is bound to: a rebind only when another one is on screen,
    /// so a colour map or stretch chosen and not yet applied survives other fields' reads.
    vtkWeakPointer<vtkImageData> m_fieldLutDialogPlane;   // identity only: owns nothing
    /// Let the colour map editors (panel and floating) go of @p fieldName's plane and table.
    void releaseFieldFromLutEditors(const QString &fieldName, int slot = -1);
    QPointer<ProfileWidget> profileWidget;
    QPointer<ProfileWidget> probePlotWidget;
    /// The region spectrum product probePlotWidget shows last, so a
    /// full-resolution answer arriving later updates it only if it still does.
    QString m_probePlotProductId;
    // ── Live region spectrum (issue #521; vtkWindowCube_LiveRegionSpectrum.cpp) ──
    // The spectrum of the SELECTED region in one transitory pane: it follows a
    // region being moved or resized (from the 3-D view's samples, throttled),
    // and the backend's full-resolution mean replaces it once the region is let
    // go. Nothing is added to Session Data until Keep (= Analyse Region).
    /// The mean spectrum of @p region over the cube shown in 3-D (each sample
    /// inside it counts once); false when no channel has a valid sample.
    bool regionPreviewSpectrum(const visivo::regions::Region &region, QVector<double> *spectral,
                               QVector<double> *meanValues, int *samples) const;
    /// The 3-D view already shows every pixel of the file: its spectrum is the full one.
    bool previewIsFullResolution() const;
    /// The spectral axis of the file's @p channels channels, in the window's
    /// own convention and unit (the axis a full-resolution answer is drawn on).
    QVector<double> fullResolutionSpectralAxis(qsizetype channels) const;
    /// A region just drawn or imported: measured as a product when the live
    /// spectrum is off, shown live (and kept by Keep) when it is on.
    void measureNewRegion(int id, vtkRenderWindow *win);
    /// The region list or a region changed: follow the selection. @p dragging:
    /// a move or resize is running (preview only, throttled); otherwise the
    /// answer is instant and the full-resolution spectrum is asked for.
    void updateLiveRegionSpectrum(bool dragging = false);
    void runLiveRegionSpectrum(bool allowFullRes, bool force = false);
    void applyLiveRegionSpectrum(const visivo::regions::Region &region, const QVector<double> &key,
                                 const QVector<double> &values, bool fullResolution,
                                 const QString &meta, bool reshow = false);
    void requestLiveFullResolution(const visivo::regions::Region &region, const QString &signature);
    void ensureLiveRegionProduct(bool reshow);
    void keepSourcePaneActive();
    QString liveRegionCacheKey(const QString &signature) const;
    void stopLiveRegionSpectrum();
    void updateLiveRegionHeader();
    /// Lay the other regions' spectra over the live one on @p plot (or take
    /// them off, when the overlay is switched off).
    void applyLiveRegionOverlay(class ProfileWidget *plot);
    void pushLiveRegionOverlay();   ///< ...on every pane showing the live spectrum
    QString liveRegionCubeKey() const;
    /// Keep (+) on the region's live spectrum. A spectrum that is already kept is not kept
    /// again (liveRegionSpectrumKept()).
    void keepLiveRegionSpectrum();
    /// True when the live region spectrum, as it is now (same geometry, same cube), already
    /// has its product: Keep (+) is off for it.
    bool liveRegionSpectrumKept() const;
    /// The label of the product that holds it ("Box 1 spectrum (2)"), empty when not kept.
    QString keptRegionSpectrumLabel() const;
    /// Makes a SPEC product of region @p id from its FULL-resolution spectrum:
    /// the live cache's, or one asked of the backend first (never the 3-D
    /// preview's samples, unless the cube has no backend to ask). A product
    /// already made for the same geometry on the same cube is reused. @p done
    /// gets the product id and whether there is one; it may run later.
    void keepRegionSpectrumFull(int id, bool show,
                                std::function<void(const QString &, bool)> done);
    /// Before an export from the live pane: the region's full-resolution
    /// spectrum is in the pane and kept as a product (with its recipe), then
    /// @p proceed runs; if that fails nothing is exported.
    void keepLiveRegionForExport(std::function<void()> proceed);
    /// One full-resolution SPEC product per region, as a cancellable batch
    /// with a progress dialog (Tools ▸ Regions ▸ Keep Spectra of All Regions).
    void keepAllRegionSpectra();
    struct KeepAllState;
    void keepAllStep(std::shared_ptr<KeepAllState> st);
    visivo::liveregion::KeptLedger m_keptSpectra;
    /// The same for a spectrum kept while the 3-D view held only a preview: that product is
    /// replaced by the full-resolution one later, so it is not in m_keptSpectra (an export would
    /// take it for the full one), but Keep (+) must not make a second copy of it.
    visivo::liveregion::KeptLedger m_keptPreviewSpectra;
    bool m_liveExportBusy{ false };
    bool m_keepAllRunning{ false };
    QPointer<QAction> m_actKeepAllRegionSpectra;
    void setLiveRegionSpectra(bool on);
    /// The action's tooltip: what the setting does, plus (while it is on and the
    /// cube has no region) why nothing shows yet and what to do.
    void refreshLiveRegionSpectraTip();
    void setLiveRegionOverlayAll(bool on);
    bool m_liveRegionSpectra{ true };      ///< Tools ▸ Regions ▸ Live Region Spectrum
    bool m_liveRegionOverlayAll{ false };  ///< Tools ▸ Regions ▸ Overlay All Region Spectra
    QString m_regionLiveId;                ///< the transitory product (empty: none)
    int m_regionLiveRegionId{ -1 };        ///< the region it shows
    QString m_regionLiveSignature;         ///< the geometry it was measured on
    QString m_regionLiveRequestedSignature;   ///< the geometry the backend was asked for
    QString m_regionLiveCubeKey;           ///< the 3-D cube it was measured on
    QString m_regionLiveMeta;              ///< "full resolution, 195 pixels" for the header
    bool m_regionLiveFullRes{ false };     ///< the spectrum shown is the backend's
    visivo::liveregion::Throttle m_regionLiveThrottle{ 150 };
    visivo::liveregion::LatestWins m_regionLiveTicket;
    visivo::liveregion::SpectrumCache m_regionFullResCache;
    /// Preview spectra of the regions laid over the live one, by region id.
    struct LiveOverlayMemo
    {
        QString signature, cubeKey;
        QVector<double> key, values;
    };
    QHash<int, LiveOverlayMemo> m_regionOverlayMemo;
    QElapsedTimer m_regionLiveClock;
    QPointer<QTimer> m_regionLiveTimer;
    QPointer<QAction> m_actLiveRegionSpectra;
    QPointer<QAction> m_actOverlayRegionSpectra;
    /// Replaces a region spectrum drawn from the 3-D view's samples with the
    /// backend's mean over every pixel of the region (issue #499).
    void requestFullResolutionRegionSpectrum(const QString &productId,
                                             const visivo::regions::Region &region,
                                             const QString &plotTitle,
                                             const QString &regionLabel, QVariantMap params,
                                             const QVariantMap &origin, int validCount,
                                             int totalCount, const QString &statsScope,
                                             quint64 generation, int generationKey);
    // Floating channel scrubber anchored at the bottom of the 3D viewport.
    // Created as a child of ui->vtkCube; positioned via an installed event
    // filter on resize. See ChannelOverlay.h.
    QPointer<ChannelOverlay> channelOverlay;
    /// The 3-D volume's colour bar, on the 3-D view shown (issue #83).
    QPointer<VolumeColorbar> m_volumeColorbar;
    /// Decides whether the 3-D view's bar is shown and what it shows (colourbar::bar3dContent):
    /// the one place that shows or hides it.
    void refreshVolumeColorbar();
    /// The bar alone, with no change to an open colour panel (the slice's colours moved).
    void updateVolumeBar();
    bool m_refreshingVolumeBar{ false };   ///< refreshVolumeColorbar is running (it asks the slice bar)
    /// The same scrubber on the 2-D Slice: without a 3-D pane on screen (slice +
    /// moment + PV) it is the only way to change channel. Mirrors channelOverlay.
    QPointer<ChannelOverlay> channelOverlay2d;
    /// A control in a non-active pane was pressed: the pane activates on its release.
    int m_pendingControlActivation{ -1 };
    /// Refit a pane once a mount / relayout has settled — coalesced per slot, and
    /// skipped if the user has panned or zoomed it in the meantime.
    void scheduleSettledRefit(int slot);
    unsigned long paneCameraMTime(int slot) const;
    std::array<int, 4> m_refitGeneration{ 0, 0, 0, 0 };
    /// Both scrubbers that exist, for the places that update them.
    QList<ChannelOverlay *> channelOverlays() const;
    /// Put the 2-D channel bar on @p host (the slice, or the Channels pane),
    /// keeping room for it below that view's axes.
    void attachChannelBar2d(QWidget *host);
    /// The 2-D channel bar is over the slice (it shows channels, not a map).
    bool sliceChannelBarShown() const;
    QPointer<PvDiagramWidget> pvDiagramWidget;
    // #5: the PV diagram is a first-class pane product (renderer "pvdiagram") — the single
    // reused PvDiagramWidget is HOSTED IN a pane (it renders its own position/velocity axes,
    // which Pane2DView's celestial WCS can't), not shown as a floating window. Non-empty while
    // a PV product exists; identifies the pv product id in productRenderer / viewHasData.
    QString m_pvProductId;
    // #1028: the window holds one PV diagram PER CUT. pvDiagramWidget and m_pvProductId name
    // the CURRENT one (being drawn over or edited, or the one last selected / activated);
    // the working copies of its path and options (pvPolylineVertices, pvWidthPixels, m_pvSmooth,
    // the spectral range, m_pvPathSurface) belong to it and are saved here when another PV
    // becomes current. Both are empty while a new path is being drawn.
    struct PvEntry
    {
        QPointer<PvDiagramWidget> widget;
        int number{ 1 };   ///< the "PV diagram N" of its row
        std::vector<std::array<double, 2>> vertices;   ///< the path as placed (control vertices)
        int width{ 1 };
        bool smooth{ false };
        bool rangeByValue{ false };
        double rangeFrom{ std::numeric_limits<double>::quiet_NaN() };
        double rangeTo{ std::numeric_limits<double>::quiet_NaN() };
        std::vector<std::array<double, 2>> shownVertices;   ///< what Save as FITS exports
        int shownWidth{ 1 };
        std::optional<QString> surface;   ///< the map it was drawn on (empty: the channels)
        /// "Show path on all maps" (right-click on the PV row): per diagram, off by default.
        bool onAllMaps{ false };
        /// Its path was edited, or its axis unit changed, after the diagram was last cut: it is
        /// cut again when it becomes current.
        bool dirty{ false };
    };
    QHash<QString, PvEntry> m_pvEntries;
    /// Stop what is computed, queued or about to be asked for the PV that is leaving; true when
    /// there was something (its diagram is then behind its path).
    bool dropPvWorkInFlight();
    QString m_pvLastActivePane;   ///< the PV the active pane showed at the last look
    /// The diagram of the PV product @p productId, or null for anything else.
    PvDiagramWidget *pvWidgetFor(const QString &productId) const;
    /// The PV that the active pane shows, or empty.
    QString activePanePvId() const;
    /// The row the user selected in Session Data, or the product of the pane activated since
    /// (empty for a view or the dataset root).
    QString m_sessionSelectedProduct;
    void onSessionProductSelected(const QString &productId);
    /// Select the PV's row in Session Data (and count it as the selection) without moving a pane.
    void selectPvRow(const QString &productId);
    /// Save the working path and options into the current PV's entry.
    void stashCurrentPv();
    /// Make @p productId the current PV: its path, width, smoothing and range become the
    /// working ones, and the maps follow. False when it is not a PV of this window.
    bool makePvCurrent(const QString &productId);
    /// Let go of the current PV (it keeps its entry, diagram and path) and start from an
    /// empty path: the next result becomes a PV of its own. The width, smoothing and range
    /// of the last cut stay as the starting values.
    void detachCurrentPv();
    /// Build the diagram widget of a new PV, register its entry and make it current.
    PvDiagramWidget *createPvDiagram(const QString &productId, int number);
    /// A diagram is gone (deleted, or its row removed): forget its entry; the maps and the
    /// contour list follow.
    void forgetPvDiagram(const QString &productId);
    /// Free one PV: its contours, widget and path (Session Data removal).
    void removePvDiagram(const QString &productId);
    bool pvPathOnAllMaps(const QString &productId) const;
    void setPvPathOnAllMaps(const QString &productId, bool on);
    /// Every PV extraction goes through here: it marks which PV the answer is for, so an
    /// answer that arrives after the user moved to another PV is dropped, not shown on it.
    void startPvExtraction(const std::vector<std::array<double, 2>> &vertices, int widthPixels,
                           bool interactive,
                           const std::vector<std::array<double, 2>> &controlVertices = {});
    quint64 m_pvEpoch{ 0 };          ///< bumped when the current PV changes
    quint64 m_pvRequestEpoch{ 0 };   ///< the epoch the latest request was made in
    /// The tool was armed to edit the current PV's path (Edit path in its diagram) and not to
    /// start a new one: the next arming consumes it.
    bool m_pvArmForEdit{ false };
    /// The path of the current PV, or being drawn, is in progress: not yet "settled".
    bool pvPathInProgress() const;
    /// A visible pane shows a PV diagram.
    bool anyPvPaneVisible() const;
    /// Edit path is lit on the diagram being edited only.
    void syncPvEditButtons();
    /// Redo the maps' paths when the selection or the active pane moved; an active PV pane
    /// makes its PV current.
    void refreshPvViewState();
    /// What decides the path on the maps; refreshPvOverlay() notes what it last drew.
    QString pvViewSignature() const;
    bool m_syncingPv{ false };
    QString m_pvViewSignature{ QStringLiteral("|||0") };   ///< nothing selected, no PV: maps clean
    // #5: per-window scope token (from ProductRegistry::newOwnerScope) — salts every product id
    // and tags each product's ownerId, so two viewers on the same dataset never collide and each
    // Session tree shows only its own products. See scopedProductId().
    QString m_windowScope;
    QPointer<QLabel> cubeOpenStateLabel;
    QPointer<ReadoutLabel> hoverReadoutLabel;
    QPointer<QLabel> momentProvenanceLabel;
    QPointer<QLabel> catalogueInfoLabel;
    QPointer<QDockWidget> catalogueDock;
    QPointer<QTreeView> catalogueTableView;
    QPointer<CatalogueTableModel> catalogueTableModel;
    bool syncingCatalogueSelection{ false };
    // ── Plot theme ───────────────────────────────────────────────────────────
    bool m_darkPlots{ true };

    // ── Sidebar ───────────────────────────────────────────────────────────────
    SidebarPanel *m_sidebar{ nullptr };
    /// View ▸ Session Data Panel: the LEFT dock (views, products, display
    /// controls). Its counterpart below toggles the right-hand Inspector.
    QPointer<QAction> actionShowSessionPanel;
    QPointer<QAction> actionShowControlsSidebar;
    // Owns all sidebar widget pointers and the four page-build methods.
    std::unique_ptr<CubeUiAssembler> m_uiAssembler;

    /// Lives across "Open in VR" clicks so the action can act as a toggle:
    /// first click opens, second click (while still in the headset) closes.
    /// Persists between sessions so we can detect ``isActive()`` cheaply.
    QPointer<CubeVRController> m_vrController;
    void setupSidebar();

    // Layout B-style top toolbar: path-pill + tag chips + Find/Command/Export.
    void setupViewerToolbar();

    // Opens a non-modal dialog showing the FITS header cards for `filepath`.
    // Triggered by the primary tag chip in the viewer toolbar.
    void showFitsHeaderDialog();

    // ── 3D View Settings – VTK-side state (UI widgets are in m_uiAssembler) ──
    QString             m_activeColorMapName;
    // Menu actions for volume blend mode (created programmatically).
    QPointer<QAction>   m_actionComposite;
    QPointer<QAction>   m_actionMIP;
    QPointer<QAction>   m_actionMinIP;
    QPointer<QMenu>     m_menuVolumeRendering;
    /// Update only the volume color transfer function for a named LUT.
    /// Reads the scalar range from the current cube data (requires applyCubeOpenResult
    /// to have been called first). Does NOT Render and does NOT touch the combo box.
    void applyVolumeLutToPipeline(const QString &name);
    /// Update the LUT combo (silently) and apply to the VTK pipeline. No Render.
    void setVolumeLut(const QString &name);
    /// Full user-interaction path: update state, apply pipeline, Render. The colour
    /// range on the view (typed, or a default) stays; ``keepRange`` false starts
    /// the colours over from the data's.
    void applyColorMapByName(const QString &name, bool keepRange = true);
    void applyVolumeBlendMode(int idx);  // 0=Composite, 1=MIP, 2=MinIP
    static void setVolumeInterpolation(vtkVolumeProperty *property, int blendMode);
    /// Cinematic lighting of the 3-D volume (issue #101): shading from the
    /// data's gradients and screen-space ambient occlusion. A look for figures
    /// and talks; colours, threshold and colour bar keep their meaning.
    /// The checkbox's slot: the user's choice, kept whatever the view; what is drawn
    /// follows refreshCinematicLighting.
    void applyCinematicLighting(bool on);
    /// Where the lighting acts (visivo::cinematic::gate: Composite and the isosurface, on
    /// this machine): the checkbox, its tooltip and the passes follow the choice and the
    /// view. ``force`` draws the passes again (the cube's size changed).
    void refreshCinematicLighting(bool force = false);
    /// The shading and occlusion passes themselves, on or off.
    void setCinematicPasses(bool on);
    bool m_cinematicLighting{ false };   ///< the user's choice
    bool m_cinematicDrawn{ false };      ///< the passes are on the renderer now
    QPointer<QCheckBox> m_cinematicCheck;   ///< local views only (a remote one is not lit)

    // ── Ray-traced light (issue #106), vtkWindowCube_Raytrace.cpp ───────────
    /// The 3-D view as HDR light, graded by a tone curve, its colour from the
    /// cube or from another field: a ray-march on this machine's GPU, stills
    /// and movies by the backend. A presentation style switched on beside the
    /// analysis rendering, whose controls are hidden while it is on.
    void setRaytraced(bool on);
    /// While the ray-traced light is on, the analysis rendering's controls
    /// (mode, blend, lighting, colour map) and its 3-D layers are hidden: they
    /// draw nothing in it. The threshold stays: below it nothing emits.
    bool raytracedShown() const;
    void syncRaytracedControls();
    /// The 3-D colour bar's title, in both styles: the unit or the field.
    QString volumeBarTitle() const;
    QPointer<QWidget> m_classic3dTop;     ///< Isosurface/Volume, blend, cinematic
    QPointer<QWidget> m_classic3dBottom;  ///< colour map, surface colour
    QPointer<QWidget> m_thresholdBox;     ///< hidden in the ray-traced light unless it darkens
    /// The threshold changed: the ray-traced light, whose floor it is, is
    /// prepared again once it settles.
    void raytraceThresholdChanged();
    QPointer<QTimer> m_rtFloorTimer;
    /// The 3-D view's camera (the backend view's when that is shown) and the
    /// world box the cube spans in its coordinates; an empty box: the full
    /// cube's voxel coordinates, the backend view's. Without a camera,
    /// `error` is the line for the status bar.
    void raytraceCamera(std::function<void(const QJsonObject &camera, bool fromRemote,
                                           const QString &error)> done);
    /// The camera the backend's view is drawn from now (GET /v1/render/{id}/camera,
    /// answered after the commands sent before it), in the cube's own voxels.
    /// `feature` (plural) and `what` (singular, with its article) name what
    /// asks, for the line of an older backend without the route and for any
    /// other failure. Without a camera, `error` is the line for the status bar.
    void requestRemoteViewCamera(
            const QString &feature, const QString &what,
            std::function<void(const QJsonObject &camera, const QString &error)> done);
    /// A click on the Remote 3-D view with Pick Spectrum on Plane Click armed
    /// (RemoteRenderWidget::viewClicked): the picture has no scene to pick in,
    /// so the click is cut with the backend's cutting plane through its camera
    /// (PlaneRayPick.h) and the voxel found is picked like a local plane hit.
    void handleRemotePlanePick(const QPointF &widgetPos);
    /// The pick's last stage, shared by the local picker and the Remote one:
    /// the voxel under the world point @p world (the 3-D view's coordinates)
    /// becomes the probe, its spectrum the live one. @p planeHit: the point
    /// is on the cutting plane; @p rayChannel the channel a volume ray hit
    /// (-1: the displayed slice). @p mark: draw the marker in the local scene.
    /// @p sliceChannel: the channel of the plane the point was cut on, when it
    /// is not the one the slice controls show now (-1: they decide).
    void applySpectrumPick(const double world[3], bool planeHit, int rayChannel, bool mark,
                           int sliceChannel = -1);
    /// What a Remote pick is made against now (RemotePickGuard.h): its answer
    /// is used only while this is still what it was at the click.
    visivo::planepick::ViewRevision remotePickRevision() const;
    quint64 m_remotePickRequest{ 0 };   ///< a camera answer for an older click is dropped
    QJsonArray raytraceBox() const;
    QJsonObject raytraceRequest() const;
    QPointer<QCheckBox> m_rtCheck;
    QPointer<QWidget> m_rtCard;               ///< settings and output, under the check
    QPointer<RaytraceViewport> m_rtView;      ///< the render stack's page for it
    QPointer<VolumeRaytracePanel> m_rtPanel;
    QPointer<RaytraceOutput> m_rtOutput;
    int m_rtPreviousPage{ 0 };                ///< the stack's page before it
    bool m_rtFromRemote{ false };             ///< its camera came from the backend view
    /// The user's choice of the ray-traced light, kept while a Remote view is on show in
    /// its place (issue #1064).
    bool m_rtWanted{ false };
    quint64 m_rtCameraRequest{ 0 };           ///< the camera request the view waits for
    QList<QPair<QString, int>> m_rtFields;    ///< the volume's other fields, by index
    /// Every field of the source (name, reference), this one included, and
    /// the Field product of each other one by its reference (issue #317).
    QList<QPair<QString, QString>> m_siblingFieldList;
    QHash<QString, QString> m_fieldProductIds;
    qint64 m_headsetFieldSinceMs{ 0 };   ///< switches before this are not followed
    QString m_headsetShownPath;          ///< the variable (path) this window last sent to the headset (#798)
    /// How the displayed cube samples the cube. The 3-D view's world is the
    /// displayed cube's sample index: world = (cube - offset) / scale
    /// (CubeLodGeometry::toWorld). Scale 1, offset 0 for the full cube or a
    /// region (their world is the cube's voxels, a region's origin its
    /// corner); a strided preview has offset 0, a block-mean one (#320)
    /// (stride - 1) / 2. Every conversion between the 3-D view and cube
    /// voxels goes through displayToCube / cubeToDisplay.
    CubeLodGeometry::Sampling m_displaySampling;
    int m_previewStride{ 1 };   ///< the preview being fetched
    /// The displayed cube changed (a preview, the full cube): the pick marker
    /// and the ray-traced view's camera, both in the displayed coordinates,
    /// follow it.
    void setDisplaySampling(const CubeLodGeometry::Sampling &sampling);
    /// The cube voxel (along any axis) at world coordinate @p world of the 3-D view.
    double displayToCube(double world) const
    {
        return CubeLodGeometry::toCube(world, m_displaySampling);
    }
    /// The 3-D view's world coordinate of cube voxel @p cube.
    double cubeToDisplay(double cube) const
    {
        return CubeLodGeometry::toWorld(cube, m_displaySampling);
    }

    // ── Level of detail (issue #321, vtkWindowCube_Lod.cpp) ───────────────────
    /// The preview the 3-D view holds: its source ("pyramid" or "strided"),
    /// pyramid level and stride, for the status line and the refined box.
    QString m_previewSource;
    int m_previewLevel{ -1 };
    /// The cube's pyramid as last asked (levels a box can be read at).
    BackendPyramidStatus m_lodPyramid;
    /// The finer blocks and coarse pieces drawn in place of the volume while a
    /// box is refined; null otherwise.
    std::unique_ptr<CubeLodVolumes> m_lod;
    /// Bumped by every refine and every clear: a block of an older request
    /// arriving late is dropped, and one not sent yet is not sent at all (the
    /// workers read the shared copy).
    quint64 m_lodGeneration{ 0 };
    std::shared_ptr<std::atomic<quint64>> m_lodLiveGeneration;
    /// The Refine Selected Box action, its settings and its gate (Lod.cpp).
    void setupLevelOfDetail();
    /// Before the window goes: the camera observers, the timer, the blocks.
    void teardownLevelOfDetail();
    // Refining as the camera settles (phase 4): every frame drawn with the
    // camera moved restarts a short timer, and when it runs out the view is
    // planned again (CubeLodAuto::MotionTracker says why frames, not the
    // interactor style's events).
    QPointer<QTimer> m_lodSettleTimer;
    vtkWeakPointer<vtkRenderer> m_lodFrameRenderer;
    unsigned long m_lodFrameTag{ 0 };
    CubeLodAuto::MotionTracker m_lodMotion;
    QElapsedTimer m_lodLastMove;   ///< since the camera last moved (settle wait cap)
    /// Set while something drives the camera on its own (the orbit movie):
    /// its frames are not a motion to refine for.
    bool m_lodSuspended{ false };
    bool m_lodTornDown{ false };   ///< teardownLevelOfDetail ran: install nothing again
    /// Frames drawn during the current camera motion, for the log: count, the
    /// renderer's own time and the time between frames.
    struct LodFrameStats
    {
        int frames{ 0 };
        double renderSeconds{ 0. };
        double worstRenderSeconds{ 0. };
        QElapsedTimer sinceStart;
    } m_lodFrames;
    int m_lodMaxTextureSide{ 0 };   ///< GL_MAX_3D_TEXTURE_SIZE, asked once
    /// The set on screen was chosen with Refine Selected Box: it stays until
    /// cleared, whatever the camera does.
    bool m_lodShownExplicit{ false };
    /// What the camera's set on screen is (empty when none or explicit).
    CubeLodAuto::Signature m_lodShownSignature;
    /// What the set on screen was built from, to build it again when the default
    /// mask (#769) is switched: the blocks are drawn through the mask while the
    /// volume is, and the cache keeps them as the backend sent them.
    struct LodShownSet
    {
        CubeLodPlan::Plan plan;
        CubeLodPlan::Inputs inputs;
        bool automatic{ false };
        bool masked{ false };
    };
    std::optional<LodShownSet> m_lodShown;
    /// The refined set on screen no longer matches the volume's mask (the switch
    /// was turned, or the mask came): rebuild it, from the cache where it can.
    void refreshLodMask();
    /// True while the volume is drawn through the default mask: the refined
    /// blocks and the preview pieces around them are drawn through it too.
    bool lodThroughMask() const;
    /// Blocks already read, shared with the volumes that draw them; up to
    /// twice the detail budget (plus the set shown, whose arrays outlive
    /// their eviction while drawn).
    struct LodCache;
    std::shared_ptr<LodCache> m_lodCache;
    QPointer<QAction> m_actClearRefinedBox;
    void installLodCameraObservers();
    /// Every frame of the 3-D view: did the camera move since the last one?
    void onLodFrameDrawn();
    /// The settle timer ran out: the motion is over (or still held), plan.
    void onLodSettleTimeout();
    /// The camera settled: plan the view and fetch, keep, or clear.
    void maybeRefineLod();
    /// The planner's inputs that do not depend on the camera; false when the
    /// preview is not there to plan against.
    bool lodPlanInputs(CubeLodPlan::Inputs &in);
    /// The camera's part: the visible box, the focal point and the zoom.
    bool lodViewInputs(CubeLodPlan::Inputs &in);
    /// Read @p plan's blocks (from the cache where it has them) and swap them
    /// in once every one is there.
    void startLodFetch(const CubeLodPlan::Plan &plan, const CubeLodPlan::Inputs &in, bool automatic);
    /// Drop the request in flight, if any; what is on screen stays.
    void cancelLodFetch();
    /// The blocks of the request in flight, as they arrive.
    struct LodPending;
    std::shared_ptr<LodPending> m_lodPending;
    QString m_lodStatus;   ///< "Detail: level 0 in ...", empty when not refined
    QPointer<QAction> m_actRefineBox;
    QPointer<QDialog> m_refineBoxDialog;
    /// Whether a refined box may be shown now, and why not (CubeLodGate).
    struct LodGateResult
    {
        bool active{ false };
        QString reason;
    };
    LodGateResult lodGate() const;
    /// Tools ▸ Views ▸ Refine Selected Box: the box dialog, seeded from the
    /// drawn region.
    void showRefineBoxDialog();
    /// Read the box @p cubeBox (inclusive cube voxels x0, x1, y0, y1, z0, z1)
    /// at the finest level the detail budget allows, and draw it over the
    /// preview once every block has arrived.
    void refineBox(const std::array<int, 6> &cubeBox);
    /// Back to the plain preview volume; cancels a refine in flight.
    /// @p why, when given, goes to the status line. The blocks already read
    /// stay cached (the camera, or the same box chosen again, may want them;
    /// the cache holds at most twice the detail budget) unless @p dropCache:
    /// another cube on screen, full-resolution data, or the window closing.
    void clearLod(const QString &why = QString(), bool dropCache = false);
    /// One block of the request @p generation arrived (or failed).
    struct LodBlock;
    void onLodBlock(quint64 generation, int index, const LodBlock &block);
    /// Every block arrived: build the volumes and swap them in.
    void applyLodSet();
    /// Refresh the Refine action's enabled state and tooltip from the gate.
    void updateRefineBoxAction();
    /// The volume layer as the user sees it: the preview's volume, or the
    /// refined box's blocks in its place.
    bool volumeLayerShown(vtkRenderer *renderer) const;
    void setVolumeLayerVisible(bool visible);
    /// The headset's clip box, in the 3-D view's world, applied to the blocks.
    void applyLodUserCrop();
    void updateVolumeModeVisibility(bool volumeActive);

    // ── Moment card state machine ─────────────────────────────────────────────
    // Must stay in sync with CubeUiAssembler::MomentCardData::State (same
    // enumerator values) — a static_assert in vtkWindowCube.cpp enforces this.
    enum class MomentCardState { NoMoment, Computing, Ready, Error };
    MomentCardState m_momentCardState{ MomentCardState::NoMoment };
    QString         m_momentCardDetail;  // context string for Computing/Error states
    void setMomentCardState(MomentCardState state, const QString &detail = {});

    // ── 2D View Settings – VTK-side state (UI widgets are in m_uiAssembler) ──
    QString             m_activeSliceLutName;
    QString             m_activeMomentLutName;
    void applySliceLutByName(const QString &name);
    void applyMomentLutByName(const QString &name);
    void update2dModeVisibility(bool sliceActive);
    void requestMomentMode();

    // ── Tools page ────────────────────────────────────────────────────────────
    QPointer<QAction> actionCameraRoi;   // View menu + Tools sidebar

    // ── Info / Stats page ────────────────────────────────────────────────────
    void updateInfoStatsPage();

    // ── Workspace docks ───────────────────────────────────────────────────────
    QPointer<QDockWidget> dockCubeView;
    QPointer<QDockWidget> dockSliceView;
    QPointer<QAction> actionResetLayout;
    void setupWorkspaceDocks();
    void resetWorkspaceLayout();

    QPointer<QAction> actionShowWcsAxes;
    QPointer<QAction> actionWcsSexagesimal;
    QPointer<QAction> actionWcsDecimal;
    QPointer<QAction> actionBoxRegion;
    QPointer<QAction> actionCircleRegion;
    QPointer<QAction> actionPolygonRegion;
    QPointer<QAction> actionPolylineRegion;   ///< Tools > Regions > Polyline Region (issue #494)
    /// Every tool that takes the pointer: region shapes, Extract Spectrum, the PV path, the
    /// kinematic lasso and the 3-D spectrum pick, one at a time (#947, #968).
    QPointer<QActionGroup> m_pointerGroup;
    QPointer<QAction> m_actPathProfile;       ///< Tools > Regions > Profile Along Path (issue #494)
    QPointer<QAction> actionAnnulusRegion;
    QPointer<QAction> actionExtractPvDiagram;
    QPointer<QAction> actionEstimateNoise;
    /// "Export Moment Map as FITS…" — enabled only once a moment is on
    /// screen (the controller pushes the first result). Stays enabled.
    QPointer<QAction> m_actExportMomentFits;
    QPointer<QAction> m_actExportDisplayedMap;
    QPointer<QAction> m_actExportSelected;   ///< the one export; label follows the focused pane
    QPointer<QAction> m_actFilterFits;
    QPointer<QAction> m_actExportSubCube;
    QPointer<QAction> m_actMaskRegion;
    QPointer<QAction> m_actExportChannel2d;
    QPointer<QAction> m_actSliceHistogram;

    // ── Stokes / polarimetry on cubes (see vtkWindowCube_Polarisation.cpp) ────
    //
    // The image viewer does its polarimetry client-side on 2-D layers. A cube
    // cannot work that way: MeerKAT MGCLS ships 7500 × 7500 × 16 per Stokes
    // plane, so Q and U are never both in memory here. The cube viewer instead
    // names the companion FILES to the backend and receives finished maps.
    QPointer<QAction> m_actLoadStokesCompanions;
    QPointer<QAction> m_actPolarisedIntensity;
    QPointer<QAction> m_actRmSynthesis;
    /// Session dataset ids of the companion files, by Stokes role. Empty until
    /// "Load Stokes Companions…" has run (or if this cube carries its own
    /// Stokes axis, in which case the backend needs no companions at all).
    BackendStokesCompanionIds m_stokesCompanions;
    /// Role → file name, for the status line and the tool tips. Parallel to
    /// m_stokesCompanions so a message can name what was actually loaded.
    QHash<QString, QString> m_stokesCompanionFiles;
    /// True when this cube's own header carries a Stokes axis with ≥ 2 planes,
    /// so Q and U are already here and no companion is needed.
    bool m_hasOwnStokesAxis{ false };
    QList<visivo::ExtraAxis> m_extraAxes;   ///< from the open answer: setExtraAxes()
    bool m_stokesDiscoveryActive{ false };

    void setupPolarisationTools();
    /// Find, open and remember the sibling files holding Q/U/V.
    void loadStokesCompanions();
    /// PI and PA of the displayed channel, as two 2-D products.
    void computePolarisedIntensityMap();
    /// RM synthesis over the cube's frequency axis → peak-|F| and RM maps.
    void runRmSynthesis();
    /// Enable/disable the three actions and explain why in their tool tips.
    void updatePolarisationActions();
    /// "Q, U (from G000.0+2.5_Q.fits, …)" for the status bar.
    QString stokesCompanionSummary() const;
    /// Roles this window can supply to the backend right now.
    QStringList availableStokesRoles() const;
    /// Adopt a finished discovery pass; @p offerManual opens the file chooser
    /// for whatever is still missing (false on the second, manual pass, which
    /// must not ask again).
    void applyStokesCompanionScan(const StokesCompanionScan &scan, bool offerManual);
    /// Ask the user for the file holding @p role. Browses the BACKEND's
    /// filesystem, which is the only one the loader can read from.
    QString askForStokesCompanionPath(const QString &role, int index, int total);
    void publishPolarisationMaps(const struct BackendPolarisationPiResult &r, int channel);
    void publishRmSynthesisMaps(const struct BackendRmSynthesisResult &r, const QRect &region);
    /// Tools → "Export Displayed Map as FITS…". The generic counterpart to
    /// exportMomentMapAsFits(), which can only export a moment because it
    /// exports a RECIPE for the service to recompute. Everything else this
    /// window produces is finished pixels, so those go up with the request.
    /// @param productId the 2-D product to export; empty means the displayed one.
    void exportDisplayedMapAsFits(const QString &productId = {});
    /// Tools → "Export …" — ONE export that acts on the focused pane.
    ///
    /// There used to be four entries, one per kind of thing, and the user had
    /// to know which exporter matched what they were looking at: the channel
    /// one for the slice, the moment one for a moment, the map one for
    /// everything else, the sub-cube one for the volume. What they actually
    /// want is "save this". So the action follows the focused pane and its
    /// LABEL says what it will write, which keeps the discoverability that a
    /// bare "Export…" would lose.
    void exportSelectedView();
    /// Re-label / re-enable the unified export for whatever the focused pane holds.
    void updateExportSelectedAction();
    /// The 2-D product currently visible in a pane, preferring the focused one,
    /// or an empty string when no map is on screen.
    QString displayedImageProductId() const;
    /// Pixel bounds {x0, x1, y0, y1} of the selected region, or the full
    /// extent when none is selected (selectedRegionPixelBox).
    std::array<int, 4> currentRegionBounds2D() const;
    /// The Stokes plane this cube itself is, parsed from the collapsed-axis
    /// summary ("Collapsed axes: STOKES=2 (1)" → "Q"), or empty.
    QString ownStokesPlane() const;
    QPointer<QAction> m_actSendSliceToImage;
    QPointer<QAction> m_actKinematicModel;
    QPointer<QAction> m_actExportMovie;
    QPointer<QAction> m_actSaveView;   ///< Save View As… (#528): the 3-D view as PNG, PDF or SVG
    QPointer<QAction> m_actChannelMaps;

    // Beam ellipse overlay (synthesised beam indicator in the 2D slice view).
    // Set via setBeamInfo() after construction; drawn as a filled ellipse in
    // the bottom-left corner of the slice renderer.
    double m_beamMajorDeg{ std::numeric_limits<double>::quiet_NaN() };
    double m_beamMinorDeg{ std::numeric_limits<double>::quiet_NaN() };
    double m_beamPaDeg{ 0.0 };
    bool m_beamPerChannel{ false };
    vtkSmartPointer<vtkActor> m_beamActor;
    QPointer<QAction> actionLoadCatalogueOverlay;
    QPointer<QAction> actionShowCatalogueOverlay;
    QPointer<QAction> actionShowCatalogueLabels;
    QPointer<QAction> actionClearCatalogueOverlay;
    QFutureWatcher<CubeOpenStageResult> cubeOpenWatcher;
    QFutureWatcher<RemoteCubePreviewResult> remotePreviewWatcher;
    QFutureWatcher<RemoteCubeSubvolumeResult> remoteHighResCubeWatcher;
    QFutureWatcher<AsyncIsosurfaceResult> isosurfaceWatcher;
    QFutureWatcher<RemoteKinematicModelResult> m_kinematicWatcher;

    // ── Kinematic Lasso (interactive kinematics-aware 3-D selection) ─────────
    bool m_lassoActive{ false };
    // Selection fires on the LEFT double-click (left-drag is left free for rotation);
    // this tag holds the LeftButtonDoubleClickEvent observer.
    unsigned long m_lassoReleaseTag{ 0 };
    double m_lassoReach{ 8.0 };       ///< geodesic cost budget (selection reach)
    double m_lassoLambdaV{ 1.0 };     ///< velocity-axis weight (the kinematic knob)
    double m_lassoNSigma{ 2.5 };      ///< detection threshold in σ (the component's floor)
    /// Tools › Estimate Noise: σ (median per-channel 1.4826·MAD) and where it was
    /// measured; 0 = none, and the tools fall back to their own robust σ.
    double m_noiseSigma{ 0.0 };
    QString m_noiseWhere;
    int m_lassoSmoothPreset{ 0 };     ///< 0 off, 1 (1,3,3), 2 (2,4,4), 3 (2,6,6) σ voxels (v,y,x)
    /// Smoothing sigmas (velocity, spatial) for the current preset.
    std::array<double, 2> lassoSmoothing() const;
    /// The (velocity, spatial) Gaussian σ a smoothing preset stands for.
    static std::array<double, 2> lassoSmoothingFor(int preset);
    int m_lassoRoiRadius{ 0 };   ///< 0 = object-bounded grow (whole connected source)
    QFutureWatcher<RemoteKinematicSelectResult> m_lassoSelectWatcher;
    vtkSmartPointer<vtkActor> m_lassoActor;
    vtkSmartPointer<vtkImageData> m_lassoImage;
    // The displayed selection's raw ROI mask (little-endian float32 0/1, x-fastest)
    // + its full-res voxel origin/dims — kept so Apply sends the EXACT mask shown
    // (foundation for per-channel 2-D refinement) and the 2-D overlay can slice it.
    QByteArray m_lassoMaskBytes;
    visivo::LassoGrowRequest m_lassoMaskGrow;  ///< the request the mask on screen was grown with (see RemoteKinematicSelectResult)
    QString m_lassoMaskNoiseWhere;             ///< …and where its σ came from
    int m_lassoMaskTrimBox{ 0 };               ///< …and the box it was cut to, 0 when it was not
    int m_lassoMaskOrigin[3]{ 0, 0, 0 };   ///< full-res voxel origin (x,y,z)
    int m_lassoMaskDims[3]{ 0, 0, 0 };     ///< ROI dims (w,h,d) = (x,y,z)
    double m_lassoDispOrigin[3]{ 0., 0., 0. };   ///< 3-D display origin of the ROI mask
    double m_lassoDispSpacing[3]{ 1., 1., 1. };  ///< 3-D display spacing (preview vs full)
    void rebuildLassoIsosurface(bool render = true);  ///< (re)build the green 3-D surface from m_lassoMaskBytes
    // ── Phase 2: per-channel 2-D mask refinement (draw a polygon on the channel map)
    bool m_lassoEditActive{ false };
    bool m_lassoEditAdd{ true };                  ///< true = add pixels, false = subtract
    unsigned long m_lassoEditClickTag{ 0 };
    unsigned long m_lassoEditMoveTag{ 0 };
    unsigned long m_lassoEditRightTag{ 0 };
    vtkWeakPointer<vtkRenderWindowInteractor> m_lassoEditIren;  ///< exact interactor the observers live on
    std::vector<std::array<int, 2>> m_lassoEditVerts;   ///< in-progress polygon (full-res x,y)
    vtkSmartPointer<vtkActor> m_lassoEditPolyActor;     ///< live rubber-band on the 2-D view
    QPushButton *m_lassoEditToggle{ nullptr };
    QPushButton *m_lassoEditAddBtn{ nullptr };
    QPushButton *m_lassoEditSubBtn{ nullptr };
    void setLassoEditActive(bool on);
    /// Leave the refine mode and release its button. Safe when it is not on.
    void endLassoEdit();
    void onLassoEditClick();
    void onLassoEditMove();
    void commitLassoEditPolygon();
    void refreshLassoEditPreview();
    bool mapDisplayToFullVoxel(int dx, int dy, int &outX, int &outY) const;
    vtkSmartPointer<vtkActor> m_lassoSeedActor;   ///< marker at the clicked seed
    /// SoFiA-2 source finding, requested from the host (which holds this
    /// window's backend context). Was reachable only from the Data Hub.
    /// Held from the moment Overlay is pressed until the result has been
    /// HANDLED. QFutureWatcher::isRunning() goes false when the worker ends,
    /// which is earlier, and a click in between started a second run.
    bool m_kinematicBusy{ false };
    /// The two 3-D-box tool windows, one each, re-raised rather than duplicated,
    /// with a busy flag that lives HERE so closing and reopening a window cannot
    /// start a second run of the same tool.
    /// The statistics product registered most recently, so the result-window
    /// recipe that arrives immediately after can be attached to it.
    QString m_lastStatisticsProductId;
    /// Whoever last drew the amber region overlay (see claimRegionPreview).
    QPointer<QObject> m_regionPreviewOwner;
    /// Full-res voxel indices of the amber ROI box last shown, so it can be
    /// re-placed when the display swaps between the preview and full resolution.
    std::array<int, 6> m_regionPreviewBounds{ 0, 0, 0, 0, 0, 0 };
    bool m_regionPreviewActive{ false };
    QPointer<QDialog> m_subCubeDialog;
    QPointer<QDialog> m_maskRegionDialog;
    bool m_subCubeBusy{ false };
    ToolRun *m_subCubeRun{ nullptr };      ///< shown in the dialog, or the status bar once it is closed
    ToolRun *m_maskRegionRun{ nullptr };
    bool m_maskRegionBusy{ false };
    ToolRun *m_momentToolRun{ nullptr };   ///< the angular power / skeleton run, in both blocks
    ToolRun *m_kinematicRun{ nullptr };   ///< the fit and the model build share it (one at a time)
    quint64 m_kinematicRunId{ 0 };       ///< the model build's run, for onKinematicModelReady
    // The moment FITS export under way, if any: it does not block the window, so the
    // export could otherwise be asked for again while it runs.
    ToolRun *m_momentFitsExportRun{ nullptr };
    /// Edit ▸ Undo: reverses the copilot's last batch of DISPLAY changes. Enabled
    /// only while a snapshot exists to go back to.
    QPointer<QAction> m_actUndoCopilot;

    /// Members only so regroupViewMenu() can put the View menu in a deliberate
    /// order: the entries are created all over this file, in the order the code
    /// happens to run, which is how the menu ended up with twenty-seven entries
    /// in no order at all.
    QPointer<QAction> m_actFocusMode;
    QPointer<QAction> m_actLoadFullRes;
    QPointer<QAction> m_actCropFullRes;
    QPointer<QAction> m_actDiagnostics;
    QPointer<QAction> m_actCommandPalette;
    QPointer<QMenu> m_menuCuttingPlaneOpacity;
    QPointer<QMenu> m_menuRenderMode;   ///< View ▸ Rendering: Auto / Local / Remote
    QPointer<QMenu> m_menuAnimationSpeed;
    QPointer<QMenu> m_menuAnimationMode;
    QPointer<QAction> m_actSourceFind;
    /// LTE analysis of CO isotopologues (issue #416, vtkWindowCube_Lte.cpp).
    QPointer<QAction> m_actLteCo;
    QPointer<LteInputGate> m_lteGate;   ///< greys it until the session holds two inputs (#885)
    int m_lteRuns{ 0 };
    QHash<QString, std::shared_ptr<ChannelMapsConfig>> m_channelMapsRuns;   ///< by product
    int m_channelMapsCount{ 0 };
    QPointer<QAction> m_actKinematicLasso;
    int m_lassoLastSeed[3]{ -1, -1, -1 };         ///< primary picked full-res seed (z,y,x)
    bool m_lassoHasSeed{ false };
    // ⇧-click ADDs another source (union), ⌥-click CARVEs a region out. Each is (z,y,x).
    QVector<std::array<int, 3>> m_lassoAddSeeds;
    QVector<std::array<int, 3>> m_lassoSubSeeds;
    /// Where the last click landed (z,y,x, full-res). The yellow marker follows
    /// THIS, not m_lassoLastSeed: a ⇧/⌥ click adds or carves without moving the
    /// grow's origin, and the marker must still show where the user clicked.
    std::array<int, 3> m_lassoMarkerSeed{ 0, 0, 0 };
    /// Set only while the pane-layout gate un-arms the tool: that disarm suspends
    /// the lasso, it does not close it, so the selection survives the pane change.
    bool m_lassoDisarmIsSuspend{ false };
    bool m_lassoSurfaceShown{ false };            ///< the green surface actually has geometry
    bool m_lassoDiscardResult{ false };           ///< discard the in-flight grow (cleared mid-fetch)
    bool m_lassoPendingRegrow{ false };           ///< a slider moved during a grow → re-grow on finish
    // Live refinement controls (built lazily on first selection). They live in the
    // Inspector's Parameters tab like every other live tool (see
    // InspectorPanel::setToolSettings); m_lassoPanel is the fallback dock used
    // only when this window has no workspace chrome to host them.
    QPointer<QWidget> m_lassoSettings;
    QPointer<QDockWidget> m_lassoPanel;
    QSlider *m_lassoReachSlider{ nullptr };
    QSlider *m_lassoLambdaSlider{ nullptr };
    QLabel  *m_lassoReachValue{ nullptr };
    QLabel  *m_lassoLambdaValue{ nullptr };
    QSlider *m_lassoSigmaSlider{ nullptr };
    QLabel  *m_lassoSigmaValue{ nullptr };
    QComboBox *m_lassoSmoothCombo{ nullptr };
    QLabel  *m_lassoCountLabel{ nullptr };
    QLabel  *m_lassoNoiseLabel{ nullptr };   ///< which σ the threshold is in units of
    /// Selected pixels per channel and the velocity extent: what λv changes is
    /// visible here, not only in the total.
    QPointer<class QCustomPlot> m_lassoProfilePlot;
    QPointer<QLabel> m_lassoExtentLabel;
    /// Recount the selection from the mask on screen (after a grow or a hand
    /// edit): the total, the per-channel profile and the extent.
    void refreshLassoChannelProfile();
    void refreshLassoNoiseLabel();
    QPushButton *m_lassoIsolateBtn{ nullptr };    ///< Apply buttons — disabled while a grow is in flight
    QPushButton *m_lassoRemoveBtn{ nullptr };
    void setLassoApplyEnabled(bool on);           ///< gate Apply on the displayed selection being current
    vtkSmartPointer<vtkActor> m_lassoMask2dActor; ///< selection outline on the 2-D channel map
    void updateLassoMaskOverlay(bool render = true);  ///< redraw the 2-D overlay for the current channel
    void onLassoRelease();                        ///< selection handler (bound to the left double-click)
    void onLassoSelectReady();
    void requestLassoSelection();                 ///< (re)grow from the current seeds
    void requestLassoGrow();                      ///< single-budget grow (level-field fallback)

    // ── Instant Reach scrubbing ──────────────────────────────────────────────
    // The lasso validation on two cubes showed the useful Reach depends on the
    // source's surface brightness, cannot be derived from the header, and so has
    // to stay a control the user drags (validation/README.md). Dragging it used
    // to cost one backend grow per step. Instead we fetch the geodesic LEVEL
    // FIELD once per seed/λv and threshold it locally: `add <= r` minus
    // `sub <= r`, which is exactly the voxel set a grow at r would return.
    BackendKinematicLevelsResult m_lassoLevels;   ///< cached field (invalid = none)
    // Identity the cache answers for. Tagged from the SNAPSHOT taken when the
    // request went out, never from the live members: the user can move a slider
    // or re-click while the fetch is in flight, and tagging with the live values
    // would label a stale field as current.
    double m_lassoLevelsLambdaV{ 0.0 };           ///< λv the cache was computed for
    double m_lassoLevelsNSigma{ 0.0 };            ///< …and the threshold
    double m_lassoLevelsSigma{ -1.0 };            ///< …and the σ it is in units of
    double m_lassoLevelsReqSigma{ 0.0 };
    QString m_lassoLevelsNoiseWhere;              ///< …and where that σ came from
    bool m_lassoLevelsTrimNoted{ false };         ///< the field's trim note has been shown once
    QString m_lassoLevelsReqNoiseWhere;
    int m_lassoLevelsSmooth{ -1 };                ///< …and the smoothing preset
    double m_lassoLevelsReqNSigma{ 0.0 };
    int m_lassoLevelsReqSmooth{ -1 };
    QVector<std::array<int, 3>> m_lassoLevelsSeeds;      ///< seeds it was computed for
    QVector<std::array<int, 3>> m_lassoLevelsSubSeeds;
    int m_lassoLevelsSeed[3]{ -1, -1, -1 };       ///< primary seed it was computed for
    // The same three, snapshotted at request time and carried to the handler.
    double m_lassoLevelsReqLambdaV{ 0.0 };
    QVector<std::array<int, 3>> m_lassoLevelsReqSeeds;
    QVector<std::array<int, 3>> m_lassoLevelsReqSubSeeds;
    int m_lassoLevelsReqSeed[3]{ -1, -1, -1 };
    QFutureWatcher<BackendKinematicLevelsResult> m_lassoLevelsWatcher;
    /// Drop a displayed selection: mask bytes, 3-D surface, 2-D contour, 2-D edit
    /// mode, count label and Apply. Shared by the local and the backend "nothing
    /// selected" paths so an empty answer looks the same however it was reached.
    void clearPresentedLassoSelection(bool render);
    /// True when the cache answers for the CURRENT seeds and λv, so a Reach change
    /// needs no network round trip. λv changes the cost function itself, so it
    /// invalidates; Reach does not.
    bool lassoLevelsUsable() const;
    /// True when a hand-refined mask is on screen, so a Reach change would throw
    /// the user's 2-D edits away.
    bool m_lassoMaskHandEdited{ false };
    /// Outcome of a local threshold. ``Empty`` is NOT a failure: with a carve
    /// seed, ``(add <= r) & ~(sub <= r)`` can legitimately select nothing, and
    /// conflating that with ``NoCache`` would leave the previous surface on
    /// screen — and applyable — while the slider says otherwise.
    enum class LassoLevels { Shown, Empty, NoCache };
    /// Threshold the cached field at `reach` and show it.
    LassoLevels showLassoSelectionFromLevels(int reach, bool render = true);
    void onLassoLevelsReady();
    /// Shared tail of a grow and a local threshold: store the ROI mask, place it
    /// in display space, rebuild the isosurface. Extracted so the instant path and
    /// the network path can never diverge in how they present a selection.
    void presentLassoSelection(const RemoteKinematicSelectResult &r);
    /// Recompute the ROI mask's world placement from the CURRENT cube display.
    /// False when there is no display image to place it against.
    bool updateLassoDisplayPlacement();
    /// Re-place and redraw an already-shown selection after the cube display is
    /// swapped (preview ↔ full-res ↔ ROI). Re-places the existing mask rather than
    /// re-thresholding the level field, so 2-D hand refinements survive.
    void refreshLassoAfterDisplaySwap();
    void ensureLassoPanel();
    InspectorPanel *lassoInspectorPanel() const;  ///< the Parameters host, or null with no chrome
    // Live tool settings in the Inspector's Parameters tab, one stack for every
    // tool of this window (as vtkWindowImage does): the most recent tool still on
    // is shown, and turning it off brings back the one underneath instead of
    // leaving the tab empty while that tool is still on.
    ToolSettingsStack m_toolSettings{ [this]() { return m_workspaceChrome; } };
    void claimToolSettings(const QString &toolName, QWidget *settings, bool reveal = true);
    void releaseToolSettings(const QString &toolName);
    bool toolSettingsClaimed(const QString &toolName) const;
    void refreshToolSettingsPanel(bool reveal);
    // ── Analysis tools whose parameters live in the Inspector (issue #685;
    //    vtkWindowCube_ToolParams.cpp): Moments, Channel Maps, Estimate Noise and
    //    Isosurface Levels. Each is switched on in Tools; its block is mounted in
    //    the Parameters tab until the tool is switched off.
    /// Mount a tool's block in the Parameters tab (a small tool window when this
    /// window has no Inspector) and take it out again.
    void mountToolBlock(const QString &toolName, QWidget *block);
    void unmountToolBlock(const QString &toolName, QWidget *block);
    void setupMomentTool();
    void setupNoiseTool();
    void setupChannelMapsTool();
    void setupIsoLevelsTool();
    // The spectral tools whose parameters are Inspector blocks (#685, batch 2),
    // vtkWindowCube_SpectralTools.cpp: each is a checkable Tools entry, its block
    // is made when it is first switched on and kept (so the settings stay) until
    // the window closes; the run lives here, not in the block, so it survives
    // the tool being switched off.
    void setupLinewidthTool();
    void setupBaselineTool();
    void setupStackTool();
    void setupLteTool();
    void setLinewidthToolOn(bool on);
    void setBaselineToolOn(bool on);
    void setStackToolOn(bool on);
    void setLteToolOn(bool on);
    /// The run in @p slot, made on first use, with a fallback strip in the status bar for
    /// when its block is not on screen (ToolRunStrip.h).
    ToolRun *toolRun(ToolRun *&slot);
    /// Like toolRun(), for a window action with no block of its own: the strip is the
    /// status bar's.
    ToolRun *windowRun(ToolRun *&slot);
    void runLinewidth();
    void runBaseline();
    void runStack();
    /// Output: Cube of the Stack block: the cubes combined voxel by voxel into a result cube.
    void runStackCube(const QStringList &datasetIds, const QStringList &paths,
                      const QString &method, const QString &weightBy);
    void refreshStackList();
    void showLteResult(const LteRun &run);
    /// The tab of the LTE run recorded as @p productId, built again from the run kept.
    void openLteTab(const QString &productId);
    /// The channel-map grid of the run recorded as @p productId, as a tab of the Results row.
    void openChannelMapsTab(const QString &productId);
    /// The line-width map as a product pane (a float map, as a moment is).
    void addLinewidthProduct(const QByteArray &data, int width, int height,
                             const QString &label, const QString &unit,
                             const QVariantMap &recipe, const QString &notes = {});
    /// The cube is loading: a spectral tool cannot start; the block says so.
    QString spectralToolBlocker() const;
    void setChannelMapsToolOn(bool on);
    void generateChannelMaps();
    void setIsoLevelsToolOn(bool on);
    /// Bring the Isosurface Levels block to the front, switching the tool on.
    void showIsoLevelsTool();
    /// The moment order the next switch-on of Moments starts from.
    int m_momentOrderRequest{ 0 };
    QPointer<ChannelMapsSettings> m_channelMapsBlock;
    QPointer<LinewidthBlock> m_linewidthBlock;
    QPointer<BaselineBlock> m_baselineBlock;
    QPointer<StackBlock> m_stackBlock;
    QPointer<LteParamBlock> m_lteBlock;
    QHash<QString, std::shared_ptr<LteRun>> m_lteRunRecords;   ///< by product: reopen and Remove
    bool m_linewidthRunning{ false };
    bool m_baselineRunning{ false };
    bool m_stackRunning{ false };
    /// The runs of the spectral tools, shown in their blocks (ToolRunStrip.h).
    ToolRun *m_linewidthRun{ nullptr };
    ToolRun *m_baselineRun{ nullptr };
    ToolRun *m_stackRun{ nullptr };
    /// Bumped each time the tool is switched on, so a run that ends later can tell whether the
    /// block it began in is still the one on screen (ToolRowText::runReleasesTool).
    quint64 m_linewidthSession{ 0 };
    quint64 m_baselineSession{ 0 };
    quint64 m_stackSession{ 0 };
    QPointer<IsoLevelsPanel> m_isoLevelsPanel;
    QPointer<QAction> m_actIsoLevels;
    /// Mount the controls wherever they are hosted; \a reveal also switches to the
    /// Parameters tab, and is false for results arriving in the background.
    void showLassoPanel(bool reveal = true);
    void hideLassoPanel();                        ///< release the Parameters tab when the tool is disarmed
    void placeLassoSeedMarker(const double world[3], bool render = true);
    void lassoSeedWorld(double out[3]) const;     ///< seed voxel -> current display world
    void updateLassoSeedMarkerVisibility(bool render = true);  ///< marker shows only while there is no surface
    void applyLassoMask(const QString &mode);     ///< isolate/remove the selection → new cube
    // Moment computation is delegated to MomentMapController.
    MomentMapController *momentController{ nullptr };
    // Noise estimation is delegated to NoiseController.
    NoiseController *noiseController{ nullptr };
    // PV diagram backend fetch is delegated to PvController.
    PvController *pvController{ nullptr };
    int currentRemotePreviewRequestId{ 0 };
    int currentRemoteHighResRequestId{ 0 };
    int currentRemoteSliceRequestId{ 0 };
    /// Monotonic id source. Kept apart from currentRemoteSliceRequestId, which
    /// names the wanted result and can move backwards when an in-flight fetch is
    /// adopted; ids themselves must never be reused while a watcher holds one.
    int m_remoteSliceRequestIdSeq{ 0 };
    std::array<int, 6> currentRemoteRoi{ 0, 0, 0, 0, 0, 0 };
    QString currentRemoteRefinementModeLabel{ QStringLiteral("Full") };
    bool currentRemoteRoiThicknessExpanded{ false };
    int currentRequestedRemoteSliceIndex{ 0 };
    int pendingRemoteSliceIndex{ 0 };
    int activeRemoteSliceRequests{ 0 };
    int activeRemoteIsosurfaceRequests{ 0 };
    QTimer isosurfaceDebounceTimer;
    QTimer remoteSliceDebounceTimer;
    QTimer remoteFullResolutionStateTimer;
    int currentIsosurfaceRequestId{ 0 };
    int currentFullCubeGeneration{ 0 };
    QTimer statusMessageClearTimer;
    QElapsedTimer statusMessageElapsed;
    int statusMessageMinDurationMs{ 0 };
    bool persistentStatusActive{ false };
    bool usingHighResCube{ false };
    bool useCameraRoiRefinement{ false };
    bool pendingRemoteRefinementReload{ false };
    bool probeModeActive{ false };
    /// The drawing tool armed (Box, Circle, …). The draft members below
    /// (regionAnchorVoxel, regionCurrentVoxel, …) are the region being DRAWN;
    /// once finished it joins m_regions and they are cleared.
    RegionMode regionMode{ RegionMode::None };
    bool pvModeActive{ false };
    /// The tool was switched on over a finished path (Edit path in the diagram, or Extract PV
    /// Diagram again) to edit it: it then stays on until it is switched off. Without it, the
    /// tool goes off when a result arrives and the path is idle.
    bool m_pvResumedEditing{ false };
    /// Where the PV path was drawn or last edited: the product id of the map the slice wore
    /// (empty = the channels). Unset for a path that came from elsewhere (the headset, a
    /// recipe): then it is the slice's. Other maps show nothing unless the option below is on.
    std::optional<QString> m_pvPathSurface;
    /// The slice's own surface: the map it wears, or empty for the channels.
    QString sliceSurfaceKey() const { return m_sliceBackdropProductId; }
    /// The surface a map pane shows (the channels mirror reads as the channels).
    QString paneSurfaceKey(int slot) const;
    /// The current PV has a diagram (in a pane or parked).
    bool pvDiagramOpen() const;

    // ── SAMP actions (issue #130, vtkWindowCube_Samp.cpp) ────────────────────
    /// The SAMP menu (this cube, the clicked position) and the click watch on
    /// the channel map and the moment map.
    void setupSamp();
    void fillSampMenu(QMenu *menu, MainWindow *host);
    void sampSlicePressed();
    void sampSliceReleased();
    void sampMomentPressed();
    void sampMomentReleased();
    void sampPressIn(vtkRenderWindow *win);
    void sampReleaseIn(vtkRenderWindow *win, vtkImageData *imageData);
    /// ICRS position of cube pixel (@p pixelX, @p pixelY), 0-based.
    std::optional<visivo::samp::SkyPosition> sampSkyAt(double pixelX, double pixelY) const;
    /// coord.pointAt.sky of the last pixel clicked; @p quiet: from the click.
    void sendClickedPosition(const QString &recipientId, bool quiet);
    std::array<int, 2> m_sampPressPos{ -1, -1 };   ///< display position of the left press
    /// A tool took the press (seen before the tools' own handlers run).
    bool m_sampPressTaken{ false };
    quint64 m_sampClickSerial{ 0 };   ///< the latest position asked of the backend
    int m_sampClickChannel{ 0 };      ///< the channel shown when the pixel was clicked
    /// A tool whose clicks place or pick something is on: a click there is
    /// not a position to send.
    bool isInteractionToolActive() const;
    bool m_sampHasClick{ false };
    std::array<double, 2> m_sampClickPixel{ 0.0, 0.0 };
    bool m_sampBroadcastClicks{ false };   ///< send every click (off by default)
    bool pvDragging{ false };
    bool pvValid{ false };
    bool pvCursorValid{ false };
    int pvWidthPixels{ 1 };
    bool useSexagesimalWcsFormat{ false };
    bool wcsFormatExplicitlyChosen{ false };
    bool sliceWcsOverlayInitialized{ false };
    bool momentWcsOverlayInitialized{ false };
    bool probeFrozen{ false };
    bool probeValid{ false };
    bool regionDragging{ false };
    bool regionValid{ false };
    bool catalogueOverlayLoaded{ false };
    bool ignoreNextPolygonRelease{ false };
    MomentProvenanceState momentProvenanceState;
    QVariantMap m_momentProvenanceParams;   ///< key/value recipe → Inspector › Provenance (§3.0b)
    std::array<int, 3> probeVoxel{ -1, -1, -1 };
    std::array<int, 2> regionAnchorVoxel{ -1, -1 };
    std::array<int, 2> regionCurrentVoxel{ -1, -1 };
    /// Where the drag of the draft began, on screen: a press and release on the spot is no region.
    std::array<int, 2> regionPressDisplay{ 0, 0 };
    CubeRegionGeom::OutsidePress m_regionOutsidePress;   ///< see noteRegionPressOutsideData
    std::vector<std::array<int, 2>> regionPolygonVertices;
    std::vector<CatalogueOverlayEntry> catalogueOverlayEntries;
    /// The loaded catalogue's own field names, in file order.
    QStringList catalogueOverlayExtraFields;
    std::vector<std::array<double, 2>> catalogueOverlayPixels;
    std::vector<std::vector<std::array<double, 2>>> catalogueOverlayPolylines;
    std::vector<int> catalogueOverlaySourceFirstPolyline;
    std::vector<int> catalogueOverlaySourcePolylineCount;
    std::vector<int> catalogueOverlayLabelIndices;
    QStringList catalogueOverlayLabels;
    QString catalogueOverlaySummary;
    /// Sources the user chose not to show (#967): not drawn, labelled, hovered or picked on the
    /// slice. They stay in the table (greyed) and come back with "Show all sources".
    QSet<int> catalogueOverlayHidden;
    /// What the overlay was read from (the file's full path); the same file read again keeps
    /// what was hidden. Empty for a catalogue classified in the headset.
    QString catalogueOverlaySourceKey;
    /// True while a click in the table is being answered: syncCatalogueTableSelection() then
    /// leaves the table alone, or a Cmd-click would drop the rows picked together.
    bool m_catalogueSelectionFromTable{ false };
    /// Sources picked together on the slice with Cmd-click or in the table (#974), drawn with
    /// the selection ring; empty while one source or none is selected. The table's selection is
    /// what Show only / Hide selected act on.
    QSet<int> m_cataloguePicked;
    bool m_catalogueCmdPick{ false };   ///< a Cmd-click is changing the selection
    void toggleCataloguePicked(int index);
    QPointer<QCheckBox> m_catalogueLayerCheck;   ///< the Layers row: "Catalogue sources (N of M shown)"
    int hoveredCatalogueSourceIndex{ -1 };
    int selectedCatalogueSourceIndex{ -1 };
    double regionAnnulusInnerRadius{ 0.0 };
    // PV path: control vertices in cube pixels, fractional (an edited path is
    // not snapped to the grid). With m_pvSmooth the cut follows a curve through them.
    std::array<double, 2> pvCurrentVoxel{ -1.0, -1.0 };
    std::vector<std::array<double, 2>> pvPolylineVertices;
    bool m_pvSmooth{ false };
    // A FINISHED path stays editable while PV mode is on: drag a handle to move a
    // vertex, drag the path to move it, Shift-drag to rotate it; double-click the
    // path to add a vertex, right-click a vertex to remove it. The diagram follows.
    enum class PvEdit { None, MoveVertex, Translate, Rotate };
    PvEdit m_pvEdit{ PvEdit::None };
    int m_pvEditVertex{ -1 };
    std::array<double, 2> m_pvEditAnchor{ 0.0, 0.0 };       ///< pixel where the drag began
    std::vector<std::array<double, 2>> m_pvEditStart;       ///< path when the drag began
    double m_pvEditStartAngle{ 0.0 };
    QTimer *m_pvLiveTimer{ nullptr };                       ///< debounces live recomputes
    // The path and width the DISPLAYED diagram was computed from: what Save as
    // FITS exports, whatever the user has dragged since.
    std::vector<std::array<double, 2>> m_pvShownVertices;
    int m_pvShownWidth{ 1 };
    // Pixel → sky (arcsec) matrix the backend sampled with, so the width band on
    // screen is the band it averaged, also on skewed grids. Until the first
    // result: diag(|CDELT1|, |CDELT2|).
    std::array<double, 4> m_pvSkyMatrix{ 0.0, 0.0, 0.0, 0.0 };
    double m_pvStepArcsec{ 0.0 };   ///< what one pixel of width is on the sky, from the last result
    // The part of the band the diagram covers (issue #520), as typed in the
    // panel: channels counted from 1, or values of the spectral axis; NaN = open.
    bool m_pvRangeByValue{ false };
    double m_pvRangeFrom{ std::numeric_limits<double>::quiet_NaN() };
    double m_pvRangeTo{ std::numeric_limits<double>::quiet_NaN() };
    /// Where each vertex of the shown diagram lies on its offset axis, and the
    /// step of the width on the sky, from its result.
    std::array<double, 4> pvSkyMatrixOrHeader() const;
    /// The range as the backend takes it (channels 0-based); nothing set: the whole band.
    BackendSpectralRange pvSpectralRange() const;
    /// Numbers 1..N beside the vertices of the path on the slice view.
    std::vector<vtkSmartPointer<vtkBillboardTextActor3D>> m_pvVertexLabels;
    void refreshPvVertexLabels(const std::vector<std::array<double, 2>> &vertices, bool shown);
    /// Put the shown path (and optionally its width polygon) in the region list
    /// and write it as a ds9 / CRTF file.
    void exportPvPathAsRegions();
    /// Take the selected line / polyline region as the PV path.
    void usePathFromSelectedRegion();
    RemoteCubeDisplayState remoteCubeDisplayState{ RemoteCubeDisplayState::Preview };
    // Pattern B: backend-driven size-aware loading policy.
    // ``preview_only`` suppresses the auto requestHighResCube() call that
    // fires after the preview lands; the user must explicitly opt into
    // a full-resolution load (or ROI crop) via the View menu actions
    // populated by setupLoadModeUi(). ``auto_full`` is the legacy path.
    QString recommendedLoadMode{ QStringLiteral("auto_full") };
    qint64 datasetFileSizeBytes{ 0 };
    qint64 datasetFullResThresholdBytes{ qint64(4) << 30 };
    bool userForcedFullResolution{ false };
    // True for exactly ONE upcoming applyRemoteSliceResult, set by
    // requestRemoteSlice() when the user explicitly asked for this
    // slice. Prevents cascading prefetch chains (each prefetched
    // slice triggering its own ±1 prefetches → wavefront expansion).
    bool prefetchAllowedForNextResult{ false };
    // E-07/M6: request-scoped provenance of linked-originated slice fetches. The
    // m_applyingLinkedUpdate RAII guard is destroyed before an ASYNC slice
    // result returns, so we record the requestId of every linked-driven fetch
    // here and consume it (per request, not a global one-shot) when its result
    // arrives — robust against a user cached-scrub interleaving between a linked
    // request and its late result. m_applyingLinkedResult is set (RAII) only for
    // the synchronous span of applyRemoteSliceResult for such a result.
    QSet<int> m_linkedRemoteRequestIds;
    bool m_applyingLinkedResult{ false };
    // Smart prefetch: instead of firing ±1 immediately on every
    // user-initiated slice apply, schedule it for ``idlePrefetchDelayMs``
    // later and CANCEL the timer whenever another slice request
    // arrives. End result:
    //   • Rapid scroll through many channels → zero prefetch (each
    //     new request cancels the prior schedule before it fires)
    //   • A real "stop" (user found their channel) → ±1 prefetch
    //     500 ms later, ready for fine-tuning ± a channel
    // Net win: no tunnel-saturation during scrubbing, neighbour
    // caching kicks in once the user actually settles.
    QTimer idlePrefetchTimer;
    static constexpr int idlePrefetchDelayMs = 500;
    static constexpr int remoteLoadingStateDelayMs = 250;
    // Slider drag fires QSlider::valueChanged on every pixel of motion.
    // With a 100 ms debounce, even the tiniest pauses during a normal
    // mouse drag (very common — human hand isn't perfectly steady)
    // each emit a slice POST. Empirically a 1-second drag triggers
    // 8-12 slice requests, all wasted except the last; the queue then
    // takes ~10 s to clear through the SSH tunnel (~2 MB/slice on the
    // wire), so the user perceives a multi-second lag.
    //
    // 300 ms is the human-noticed-pause threshold for direct-manipulation
    // UIs: a deliberate pause feels long, normal hand jitter does not.
    static constexpr int remoteSliceDebounceDelayMs = 300;
    bool remoteIsosurfaceRequestInFlight{ false };
    double inFlightRemoteIsosurfaceThreshold{ std::numeric_limits<double>::quiet_NaN() };

    std::array<double, 2> currentCubeVisibleRange{ 0., 0. };
    double currentCubeInvisibleSentinel{ -1.0 };
    // Fraction of NaN/inf voxels in the currently displayed cube. Populated
    // by applyCubeOpenResult from the worker-thread sanitization stats, and
    // consumed by updateSanityPanel so the panel never rescans the volume.
    double currentCubeBlankFraction{ 0. };
    float lowerBound;
    float upperBound;

    // Render Windows
    vtkNew<vtkGenericOpenGLRenderWindow> sliceWin;
    vtkNew<vtkGenericOpenGLRenderWindow> momentWin;
    vtkNew<vtkOrientationMarkerWidget> axesWidget;
    vtkNew<vtkCoordinate> coordinate;
    /// Shape (aspect and covered bottom strip) the 3-D camera is framed for: a change of pane
    /// shape moves the camera by the difference (CubeGeom::reframeForPaneShape). Aspect 0 until
    /// the first resize.
    visivo::framing::ViewShape m_cube3dShape{ 0., 0. };
    /// Pixels at the bottom of the 3-D view that the channel slider covers (0 before there is
    /// one): the box is framed in the rest, in the local, remote and ray-traced views alike.
    int cube3dBottomInset() const;
    /// After a ResetCamera, which fits the whole window: frames the box in the visible part.
    void refitCube3dToPane();
    /// Centres the 3-D camera on a cube just loaded. The first one is framed exactly as "r"
    /// frames it (issue #1081); later loads never bring a camera closer than that.
    void refitLoadedCube(vtkRenderer *renderer, vtkImageData *cube);
    bool m_cube3dDataFramed{ false };
    /// VTK's "r" key done the window's way: the box refitted to the pane with the channel strip
    /// taken into account, the viewing direction kept.
    void resetCubeViewKeepingAngle();
    static void cubeCharCallback(vtkObject *caller, unsigned long eventId, void *clientData,
                                 void *callData);
    void setupCubeRenderer();
    void setupSliceRenderer();
    void setupMomentRenderer();
    /// A Camera menu preset (CameraFraming.h presetAxes) on this window's camera, and named to
    /// the backend's.
    void setCameraPreset(double azimuth, double elevation);
    // A named camera move (preset, reset) to the backend's camera when the view on screen is
    // Remote.
    void sendCameraToRemoteSession(const QVariantMap &command);
    void mouseCallback();
    bool updateProbeFromDisplayPosition(int displayX, int displayY);
    bool updateRegionFromDisplayPosition(int displayX, int displayY);
    /// The point in the displayed voxels of the draft's view; nothing without an image.
    std::optional<CubeRegionGeom::ViewPoint> regionViewPoint(int displayX, int displayY) const;
    /// A press outside the data with a region tool armed (#1115): said at once for a
    /// click tool, kept until the release for a drag one.
    void noteRegionPressOutsideData(int displayX, int displayY);
    bool updatePvFromDisplayPosition(int displayX, int displayY);
    void refreshProbeOverlay();
    void refreshRegionOverlay();
    void refreshPvOverlay();
    void clearProbe();
    void clearRegion();
    void clearPv();
    // Region IO (CRTF/DS9) on the cube's 2-D view (vtkWindowCube_RegionIO.cpp).
    QPointer<QAction> m_actExportCubeRegion;
    QPointer<QAction> m_actImportCubeRegion;
    void exportRegionsToFile();
    /// Tools ▸ Regions ▸ Import Region; @p path skips the file dialog.
    void importRegionsFromFile(const QString &path = QString(), const QString &note = QString());

    // ── The region list (issue #341, vtkWindowCube_RegionList.cpp) ───────────
    // Regions drawn, imported, restored or typed in are kept in m_regions until
    // the user deletes them, in the cube's full-resolution 0-based pixels (x,
    // y): the world frame of the 2-D slice and of the moment window, which are
    // served at full resolution with origin 0 and spacing 1. The maps of the
    // Product panes (#355) are placed through RegionPanePlacement.h; the 3-D
    // view's preview through CubeLodGeometry::Sampling (cubeToDisplay).
    visivo::regions::RegionList m_regions;
    /// The list on the 2-D slice and on the moment window (each its own renderer).
    RegionListOverlay m_sliceRegionOverlay;
    RegionListOverlay m_momentRegionOverlay;
    /// The list on each Product pane's map (issue #355), per slot, and the
    /// region being drawn there (the slice draws its draft with its own actors).
    std::array<RegionListOverlay, 4> m_paneRegionOverlays;
    std::array<RegionListOverlay, 4> m_paneDraftOverlays;
    /// The Pane2DView each slot's overlays and edit observers were put on: a
    /// slot whose view was replaced is hooked again.
    std::array<Pane2DView *, 4> m_paneRegionHooked{ nullptr, nullptr, nullptr, nullptr };
    /// Rotation-knob distance last drawn on each Product pane (list pixels).
    std::array<double, 4> m_paneKnobOffset{ 1.0, 1.0, 1.0, 1.0 };
    /// The 2-D view the region being drawn belongs to (null: the slice). Read
    /// through regionDraftWin(), which checks it is still a region view.
    vtkRenderWindow *m_regionDraftWin{ nullptr };
    /// The 2-D view a region was last drawn, picked or edited in: Analyse
    /// measures there when the focused pane says nothing.
    vtkRenderWindow *m_regionFocusWin{ nullptr };
    /// Where the list sits in the image of @p win: the slice and the moment
    /// window (world = cube pixels), or a Product pane whose map lies on the
    /// cube's sky grid. Empty for anything else.
    std::optional<visivo::regions::MapPlacement> regionPlacement(vtkRenderWindow *win) const;
    /// The Product pane slot rendering into @p win, or -1.
    int regionPaneSlot(vtkRenderWindow *win) const;
    /// Slot @p slot is visible and shows a map of the cube's sky plane.
    bool isRegionMapPane(int slot) const;
    bool anyRegionMapPaneVisible() const;
    bool anyRegionToolArmed() const;
    /// The widget a region view renders in (focus for Delete / Cmd+Z).
    QWidget *regionViewWidget(vtkRenderWindow *win) const;
    /// Put the overlays and the edit observers on the Product panes and draw
    /// the list on those showing a sky map. The caller renders.
    void refreshPaneRegionOverlays();
    void renderRegionPanes();
    vtkRenderWindow *regionDraftWin() const;
    /// The draft was started on a Product pane that no longer shows a sky map.
    bool regionDraftOrphaned() const;
    /// Where Analyse measures: the focused pane when it shows the sky, else
    /// the view the region was last handled in, else the slice or the first
    /// sky map on screen. Null when no such view is shown.
    vtkRenderWindow *regionAnalysisWin() const;
    /// The drawing tools' press / move / release on a 2-D view (the slice's
    /// observers and the Product panes' edit callback both come here).
    void regionDraftPress(vtkRenderWindow *win, int displayX, int displayY);
    void regionDraftMove(vtkRenderWindow *win, int displayX, int displayY);
    void finishRegionDraft();
    /// The draft as it is drawn on a Product pane: the region so far, an open
    /// polygon as a line, an annulus being dragged as its outer circle.
    std::optional<visivo::regions::Region> draftDisplayRegion() const;
    /// Display position in @p win to list pixels.
    bool regionDisplayToList(vtkRenderWindow *win, int displayX, int displayY,
                             visivo::regions::Vec2 *list) const;
    /// List pixels per screen pixel in @p win at its current zoom.
    double regionListPerDisplayPixel(vtkRenderWindow *win) const;
    /// The list on the 3-D view's cutting plane (issue #343), at the channel
    /// the plane shows (m_planeChannel; -1 before the plane is placed).
    RegionListOverlay m_planeRegionOverlay;
    int m_planeChannel{ -1 };
    /// Place the plane's regions at the plane's channel and the display's
    /// sampling, shown with the plane. The caller renders.
    void refreshPlaneRegionOverlay();
    /// Put the cutting plane at @p channel with the display's sampling
    /// (RegionCubeSampling.h cuttingPlane), the regions on it too.
    void placeCuttingPlane(int channel);
    struct RegionDrag
    {
        bool active{ false };
        vtkRenderWindow *window{ nullptr };   ///< the pane the drag started in
        visivo::regions::Hit hit;
        visivo::regions::Vec2 start{ 0.0, 0.0 };
        visivo::regions::Region original;
        /// The other rings of a multi-radius annulus, as they were: a move
        /// carries them along (RegionList::ringGroup).
        std::vector<visivo::regions::Region> companions;
    };
    RegionDrag m_regionDrag;
    vtkSmartPointer<vtkCallbackCommand> m_regionEditCommand;
    /// The 3-D view's "r" key: refits the camera to the pane (resetCubeViewKeepingAngle).
    vtkSmartPointer<vtkCallbackCommand> m_cubeResetKeyCommand;
    /// Rotation-knob distance last drawn on the slice and on the moment window
    /// (list pixels): the hit test reads the one it was drawn at.
    std::array<double, 2> m_regionKnobOffset{ 1.0, 1.0 };
    QPointer<RegionPropertiesBlock> m_regionPropertiesBlock;
    /// The Regions node of Session Data (#388); made on the first change of
    /// the list once the dock is there.
    QPointer<RegionSessionController> m_regionSession;
    void refreshRegionSession();
    QPointer<QAction> m_actRegionProperties;
    QPointer<QAction> m_actAnalyseRegion;
    QPointer<QAction> m_actDeleteRegion;
    QPointer<QAction> m_actUndoRegion;
    QPointer<QAction> m_actRedoRegion;
    void setupRegionList();
    void setupRegionListActions();
    /// The voxel grid of the image shown in @p win (slice or moment window).
    visivo::DisplayGrid regionDisplayGrid(vtkRenderWindow *win) const;
    vtkImageData *regionPaneImage(vtkRenderWindow *win) const;
    /// The region being drawn, as a list region (full-resolution pixels).
    std::optional<visivo::regions::Region> draftRegion() const;
    /// The finished draft joins the list and is selected; the draft is cleared.
    /// Returns its id, or -1 when it had no area.
    int commitDraftRegion();
    /// Redraw the list and refresh the actions, the gate and the properties
    /// dialog after any change to it.
    void onRegionListChanged();
    void refreshRegionListOverlay();
    void onRegionCameraChanged(vtkObject *caller, unsigned long, void *);
    /// List pixels per screen pixel in @p win at its current zoom.
    double regionWorldPerDisplayPixel(vtkRenderWindow *win) const;
    bool regionDisplayToWorld(vtkRenderWindow *win, int displayX, int displayY,
                              visivo::regions::Vec2 *world) const;
    static void regionEditCallback(vtkObject *caller, unsigned long eventId, void *clientData,
                                   void *callData);
    /// A mouse event in @p win that selects, moves or edits a region of the
    /// list. True when it was consumed (the camera and the tools never see it).
    bool handleRegionEditEvent(vtkRenderWindow *win, unsigned long eventId);
    bool regionEditingAllowed(vtkRenderWindow *win) const;
    void showRegionContextMenu(int id, const visivo::regions::Vec2 &at = { 0.0, 0.0 },
                               double reach = 0.0);
    /// Tools > Regions > Profile Along Path (issue #494): the tool shared with the image
    /// viewer, taken in the channel on screen.
    void setupPathProfile();
    void refreshPathProfile();
    void measurePathProfile(const visivo::regions::Region &path);
    QPointer<PathProfileTool> m_pathProfile;
    void openRegionProperties(int id = -1);
    /// The Region Properties block, made when first asked for.
    RegionPropertiesBlock *ensureRegionPropertiesBlock();
    /// Take the block off the Inspector and delete it (Close, or its region gone).
    void closeRegionProperties();
    /// Show the block in the Inspector, or as a tool window without one.
    void showRegionPropertiesBlock();
    /// The style of these regions together (#583): the Properties block in its
    /// multi-selection form; one region opens its ordinary Properties.
    void openRegionStyles(const std::vector<int> &ids);
    /// Whether a region drag is running; one whose release was lost is ended.
    bool regionDragRunning();
    void deleteSelectedRegion();
    void undoRegionEdit();
    void redoRegionEdit();
    /// Statistics on the map of @p win (regionAnalysisWin() by default) and
    /// the mean spectrum over the cube of region @p id (the selected one by
    /// default). Returns the id of the spectrum product made (empty: none).
    /// @p fullResSpectrum, when given, is the region's mean spectrum at full
    /// resolution and is used as it is, instead of the 3-D view's samples;
    /// @p show false makes the product without opening a pane for it (nor a statistics tab).
    /// @p statsOnly measures the region again for its statistics tab and nothing else: the
    /// channel on screen changed, the spectrum is the same.
    /// @p asKeptCopy: Keep (+). The region's spectrum product is normally one per region, replaced
    /// by the next Analyse; when it already exists a kept copy is a product of its own ("<name>
    /// spectrum (2)"), so keeping an edited region does not take the earlier one away.
    QString analyzeRegion(int id = -1, vtkRenderWindow *win = nullptr,
                          const QVector<double> *fullResSpectrum = nullptr, bool show = true,
                          bool statsOnly = false, bool asKeptCopy = false);
    /// The statistics product of region @p id (one per region, as in the image window): its
    /// numbers are the "<region> stats" tab of the Results row, and it goes with the region.
    QString regionStatsProductId(int id) const;
    bool regionHasStatistics(int id) const;
    /// Right-click ▸ Clear Statistics: forget the numbers, keep the region.
    void clearRegionStatistics(int id);
    /// The tabs of the regions' statistics follow the shape on screen (title, stale mark), and
    /// the ones measured on a channel are measured again when the channel on screen changes.
    void refreshRegionStatsTabs();
    /// The channel on screen changed (or, with @p onlyTab, that tab came on show): the region
    /// tabs measured on a channel are measured again when shown, marked when they wait or when
    /// their surface is gone. See ResultPlotRowModel.h (staleChannelNote).
    void refreshChannelRegionStats(const QWidget *onlyTab = nullptr);
    /// Whether the slice shows the channel itself now (no map under it, on screen, drawn); else
    /// @p why says in a few words what is in the way.
    bool channelSurfaceAvailable(QString *why = nullptr) const;
    QHash<QString, QString> m_regionStatsChannelNote;   ///< by stats product: the stale-channel note
    bool m_refreshingChannelStats{ false };
    bool m_histogramResamplePending{ false };   ///< a channel arrived while a marker was dragged
    /// What follows a channel arriving on the slice, once the scrubbing pauses: the region
    /// statistics tabs and the pixel histogram.
    void scheduleChannelResults();
    QPointer<class QTimer> m_channelResultsTimer;
    /// The plots the Results menu offers beside the open ones (pixel histogram, region
    /// statistics), asked each time the menu opens.
    QList<visivo::resultrow::PlotOffer> resultOffers();
    /// The pixel histogram follows the slice on screen: its sample is read again when
    /// @p resample, its markers follow the colour range otherwise.
    void syncSliceHistogram(bool resample);
    void fillSliceHistogram(PixelHistogramWidget *panel);
    /// What the histogram reads (#1105): the slice (pane -1: the channel, or the map the
    /// slice wears) or the image of a 2-D product pane.
    struct HistogramSource
    {
        int pane{ -1 };
        QString productId;   ///< the pane's product, or the map the slice wears
        vtkImageData *image{ nullptr };
        QString mapName;     ///< empty: a channel
        QString unit;
        LutScale::Mode scale{ LutScale::Mode::Linear };
        std::array<double, 2> range{ 0., 0. };
        int gridStride{ 1 };   ///< a wide channel arrives strided (#381)
    };
    HistogramSource histogramSource() const;
    QString histogramInfo(const HistogramSource &source, double vmin, double vmax,
                          std::size_t count, int stride) const;
    /// What the sample on screen was read from: another pane or map, or new pixels of a
    /// computed map, mean it is read again. The channel's pixels are not part of it: a new
    /// channel is read once it rests (scheduleChannelResults).
    struct HistogramRead
    {
        int pane{ -1 };
        QString productId;
        QString unit;
        const void *image{ nullptr };
        vtkMTimeType pixels{ 0 };
        bool operator==(const HistogramRead &other) const
        {
            return pane == other.pane && productId == other.productId && unit == other.unit
                    && image == other.image && pixels == other.pixels;
        }
    };
    HistogramRead histogramReadOf(const HistogramSource &source) const;
    HistogramRead m_histogramRead;
    int m_lastImagePane{ -1 };   ///< the last active pane that showed the channel or a map
    /// What Analyse Region measured, in words ("channel 12 (1420.4 MHz)", a moment map's name)
    /// and the unit its numbers are in; the readout and the statistics both say them (#970).
    struct RegionSurface
    {
        QString text;
        QString unit;
    };
    RegionSurface regionSurface(const QString &paneProduct, bool onChannels) const;
    /// The beam-aware flux of @p region on the map @p image (issue #401):
    /// integrated flux in Jy (a channel) or Jy km/s (a moment 0), its error
    /// from the nearest background region or the map noise, the beam area,
    /// and the HI mass at the distance set. Nothing when the map is not per
    /// beam or the beam is unknown.
    void insertRegionFluxParams(QVariantMap &params, vtkImageData *image,
                                const visivo::DisplayGrid &grid,
                                const visivo::regions::Region &region, double sum,
                                long validCount, const QString &paneProduct,
                                bool onChannels) const;
    /// Tools ▸ Regions ▸ "HI Mass" (issues #401, #863): a panel tool, its distance in
    /// Inspector > Parameters, offered while a moment map of HI flux can be measured.
    QPointer<QAction> m_actHiDistance;
    QPointer<HiMassBlock> m_hiMassBlock;
    void setHiMassToolOn(bool on);
    /// Whether a moment map of the cube is an HI flux, as Analyse Region reads its unit.
    /// @p beamMissing is set when such a map exists but is per beam and the cube has none.
    bool haveHiFluxMap(bool *beamMissing = nullptr) const;
public:
    /// {x0, x1, y0, y1} cube pixels of the selected region's bounds, clamped
    /// to the cube; empty with no region selected. Seeds the box tools (noise,
    /// sub-cube, mask, refine, RM synthesis).
    std::optional<std::array<int, 4>> selectedRegionPixelBox() const;
protected:
    /// Tools → "Export Sub-Cube as FITS…". Opens a small dialog asking for
    /// X / Y / Z bounds (pre-filled from the current region if drawn, else
    /// full extent), then posts to /v1/cube/save_subregion. Async — uses
    /// QtConcurrent to keep the UI responsive while the backend writes.
    void exportSubCubeAsFits();
    /// Tools → "Mask 3-D Region…". Selects a 3-D box (same dialog as the sub-cube
    /// export) + an isolate/remove choice, then posts to /v1/cube/mask to blank
    /// inside/outside the box, keeping full dimensions + WCS, and registers the
    /// masked cube as a new session dataset (the van der Hulst 3-D-selection-
    /// coupled-to-analysis use case). Async; shows the box in the 3-D volume.
    void maskCubeRegion3d();
    /// Tools → "Kinematic Lasso". Toggles the click-to-select mode: a click in the
    /// 3-D view ray-casts a seed voxel and the backend grows a kinematics-aware
    /// geodesic selection, shown as a green isosurface. See vtkWindowCube_Lasso.cpp.
    void setKinematicLassoActive(bool active);
    void clearKinematicLassoSelection();
    /// Tools → "Export Current Channel as 2-D FITS…". Writes the currently
    /// displayed channel as a true 2-D FITS image (NAXIS=2, no degenerate
    /// spectral axis) — the canonical input for the Stokes / spectral-index
    /// / Faraday-RM workflows in the image viewer. Async via
    /// /v1/cube/save_channel_2d.
    void exportCurrentChannelAs2dFits();
    /// Tools → "Pixel Histogram", and the Results menu: the histogram of the **current 2-D
    /// slice** as a tab of the Results row (the image window's PixelHistogramWidget). Its two
    /// markers are the slice's colour range and clip it while they are dragged; it is read
    /// again when the channel changes — useful for identifying multi-plane RM products (peak
    /// pol intensity vs RM vs frac pol) at a glance.
    void showSliceHistogramPanel();
    /// Tools → "Export Moment Map as FITS…". Re-runs the moment with the
    /// last accepted config and persists it as a 2-D FITS via
    /// /v1/products/moment_fits. Async, same pattern as above.
    /// @param productId the moment to export; empty keeps the historical
    /// behaviour of picking the first visible moment (the action's own path).
    void exportMomentMapAsFits(const QString &productId = {});
    bool finalizePolygonRegion();
    void extractCurrentPvDiagram();
    void loadCatalogueOverlay();
    /// Puts parsed entries on the cube and in the table; false when none could be placed.
    /// @p sourceKey names what @p parsed was read from: the same key as the overlay it
    /// replaces keeps the sources the user hid (empty never does).
    bool installCatalogueOverlay(const CatalogueOverlayParseResult &parsed,
                                 const QString &sourceKey = {});
    /// "Show only selected", "Hide selected" and "Show all sources" of the table's menu (#967).
    void showOnlyCatalogueSources(const QSet<int> &keep);
    void hideCatalogueSources(const QSet<int> &hide);
    void showAllCatalogueSources();
    void catalogueHiddenSourcesChanged();
    /// The selected source gets its ring unless it is hidden (#967).
    bool catalogueSelectionDrawn() const;
    /// The sources the table has picked together (entry indices).
    QSet<int> tableSelectedCatalogueEntries() const;
    /// The Layers row says how many sources are shown once some are hidden.
    void refreshCatalogueLayerLabel();
    void clearCatalogueOverlay();
    void setCatalogueOverlayVisible(bool visible);
    void rebuildCatalogueOverlay();
    /// Moves the sky sources to where the file's projection puts them, once its
    /// header has arrived (they were placed on the linear plane until then).
    void reprojectCatalogueOverlay();
    void updateCatalogueOverlayLabels();
    void refreshCatalogueOverlayInteraction(int displayX, int displayY, bool fromClick);
    int catalogueSourceIndexNearDisplayPosition(int displayX, int displayY,
                                                vtkRenderer *renderer, double *distancePx = nullptr) const;
    /// Rings @p sourceIndex and, for the selection ring, every source picked with it (#974).
    void rebuildCatalogueHighlightOverlay(vtkPoints *points, vtkCellArray *cells, vtkPolyData *data,
                                          int sourceIndex, const QSet<int> &also = {});
    void updateCatalogueInfoPanel();
    QString catalogueSourceSummary(int sourceIndex) const;
    void ensureCatalogueDock();
    void refreshCatalogueTable();
    void setSelectedCatalogueSourceIndex(int index);
    void centerViewOnCatalogueSource(int index, double zoomFactor = 2.5);
    bool catalogueWorldToPixel(double raDeg, double decDeg, std::array<double, 2> &pixel) const;
    void updateProbeReadout(vtkImageData *imageData);
    void updateProbePlot();
    /// The line of sight under the probe from the backend, when the window's
    /// cube is a strided preview (or a region without the pixel): coalesced,
    /// one request in flight, a stale reply dropped (ProbeSpectrumFetch.h).
    void requestProbeSpectrumFromBackend();
    void startProbeSpectrumFetch(const visivo::ProbeFetchGate::Start &start);
    /// Show @p values (along @p spectral) as the probe's spectrum at @p voxel:
    /// the live pane, and what Keep (+) keeps.
    /// @p fetched: a backend reply, which may land after the probe was frozen
    /// on its pixel; it is shown all the same (it is that pixel's curve).
    void applyProbeSpectrum(const QVector<double> &spectral, const QVector<double> &values,
                            const std::array<int, 3> &voxel, bool fetched = false);
    visivo::ProbeFetchGate m_probeFetch;
    QString formatSpatialPointSummary(const std::array<int, 2> &voxel) const;
    QString formatSpatialPointSummary(const std::array<double, 2> &pixel) const;
    /// The path the cut follows: the control vertices, or the smooth curve through them.
    std::vector<std::array<double, 2>> pvEffectivePath() const;
    // The user's own vertices when the effective path is a smooth curve through
    // them; empty otherwise (see PvController::startExtraction).
    std::vector<std::array<double, 2>> pvControlForRequest() const;
    /// Display → cube pixel (fractional) on the active 2-D image; false off the image.
    bool pvPixelFromDisplay(int displayX, int displayY, std::array<double, 2> &pixel) const;
    bool pvDisplayFromPixel(const std::array<double, 2> &pixel, std::array<double, 2> &display) const;
    std::vector<std::array<double, 2>> pvDisplayPath(const std::vector<std::array<double, 2>> &pixels) const;
    /// PV mode on and the path finished: clicks edit it instead of drawing.
    bool pvEditing() const;
    bool beginPvEdit(int displayX, int displayY);
    void updatePvEdit(int displayX, int displayY);
    void endPvEdit();
    /// Double-click / right-click while editing: add or remove a vertex.
    void editPvVertexAt(int displayX, int displayY, bool insert);
    void schedulePvLiveUpdate(int delayMs);
    void startNewPvPath();
    /// A PV path is on the slice (drawn or being drawn) while PV mode is on: the
    /// Delete key removes it when no region is selected.
    bool pvPathDeletable() const;
    /// Remove the PV path, PV mode staying on for the next one.
    void deletePvPath();
    bool m_pvDeletableShown{ false };   ///< what the Delete action was last gated on
    void exportPvAsFits();
    /// isBusy() for the PV interaction handlers: the PV's OWN running
    /// computation must not freeze the path it is computing (live editing).
    bool isBusyForPvInteraction() const;
    QString selectedFrameAxisTitle(int axis) const;
    bool viewingIsosurface() const;
    bool viewingSlice() const;
    /// The 2-D render window / host widget currently shown in the 2-D slot. Since
    /// §3.0 slice and moment have SEPARATE host widgets (m_vtkImage / m_vtkMoment),
    /// so "the current 2-D window" is a function of the mode, not `ui->vtkImage`.
    vtkRenderWindow *active2dWin() const;
    QVTKOpenGLNativeWidget *active2dWidget() const;
    /// The 2-D gutter for a given view, with the colorbar column width MEASURED from
    /// the LUT's actual extremes (§3.0b) so the labels never clip. Shared by the fit,
    /// the colorbar and the WCS overlay so all three agree on where the data ends.
    CubeGeom::ImageGutter gutter2dFor(bool slice) const;
    /// The room the bars and axes keep, before the plot block is centred (#846): what the
    /// overlay reads to tell a squeezed axis column from a roomy one.
    CubeGeom::ImageGutter rawGutter2dFor(bool slice) const;
    /// The overlay measured what a 2-D view's axes draw: the layout follows when it changed.
    void noteAxesReach(bool slice, const visivo::AxisReach &measured);
    /// Device-pixel ratio of the host widget for a 2-D view — the gutter and
    /// colorbar live in device px, so every authored (logical) number scales by it.
    double dprFor(bool slice) const;

    // ── Loading placeholders (VTK 2D text actors shown while data is in flight) ─
    vtkNew<vtkTextActor> m_cube3dLoadingActor;   ///< Shown in 3D view until first preview
    vtkNew<vtkTextActor> m_slice2dLoadingActor;  ///< Shown in 2D view until first slice
    bool m_initialThresholdApplied{ false };     ///< Guard: set threshold only on first load
    /// Update UI widgets + VTK pipeline without triggering user-interaction signals.
    /// Does NOT call Render() — caller is responsible for the next render.
    void applyThreshold(float value);
    /// Update only the VTK pipeline objects (opacity TF, isovalue) for a given threshold.
    /// Requires currentCubeVisibleRange to be valid. Does NOT Render.
    void applyThresholdToPipeline(double threshold);
    /// The volume opacity ramp for ``threshold`` in the blend mode on screen (MinIP's
    /// is the mirror of the others, #1002); the blend-mode switch builds it again.
    void rebuildVolumeOpacity(double threshold);
    /// The threshold across a blend switch: MinIP starts from the top of the range, the
    /// other modes get theirs back (visivo::volramp::MinIpThreshold).
    void switchThresholdForBlend(int before, int now);
    visivo::volramp::MinIpThreshold m_minipThreshold;
    /// A blend switch put the threshold on the view (MinIP's start, or the one it gave
    /// back): the backend session holds it too, whether or not the user chose it.
    bool m_thresholdByBlend{ false };

    // Cube
    vtkNew<vtkLookupTable> lutVolume;  ///< tracks 3D color-map state; kept in sync by applyVolumeLutToPipeline
    vtkNew<vtkTrivialProducer> cubeDisplaySource;
    vtkNew<vtkFlyingEdges3D> isosurfaceFilter;
    vtkNew<vtkActor> isosurface;
    vtkSmartPointer<vtkActor> currentIsosurfaceActor;
    vtkSmartPointer<vtkActor> m_pick3dMarkerActor;        ///< where the last 3-D pick landed
    vtkSmartPointer<vtkSphereSource> m_pick3dMarkerSource;
    /// Where the marker is, in the CUBE's voxels: the 3-D view draws a strided
    /// preview in its own voxels (cube voxel / stride), so after Load full
    /// resolution the same world point is another voxel. Re-placed from this.
    std::array<double, 3> m_pick3dMarkerCubeVoxel{ 0., 0., 0. };
    /// Put the marker back on its voxel after the displayed cube changed.
    void refreshPick3dMarkerAfterDisplaySwap();
    // Kinematic-model overlay (F2). The contoured tilted-ring model actor added
    // over the cube renderer; null when no overlay is shown.
    vtkSmartPointer<vtkActor> m_kinematicModelActor;
    // Model cube + contour filter kept client-side so the live control panel can
    // re-style (level / colour / opacity / representation) without re-fetching.
    vtkSmartPointer<vtkImageData> m_kinematicModelImage;
    vtkSmartPointer<vtkFlyingEdges3D> m_kinematicContour;
    vtkSmartPointer<vtkAppendPolyData> m_kinematicWire;
    double m_kinematicModelPeak{ 0. };
    // Live display geometry (dims + origin) snapshotted when an async model
    // build is launched. The result is registered against this geometry, so if
    // the display is reloaded (preview→full-res / ROI) while the worker runs,
    // the finished handler detects the mismatch and discards the stale actor.
    std::array<int, 3> m_kinematicLaunchDim{ 0, 0, 0 };
    std::array<double, 3> m_kinematicLaunchOrigin{ 0., 0., 0. };
    // Live overlay controls, created lazily and shown while an overlay exists;
    // its widgets mutate the actor/contour directly. They live in the
    // Inspector's Parameters tab (a tool window when there is no workspace chrome).
    QPointer<QWidget> m_kinematicSettings;
    QPointer<QSlider> m_kinOpacitySlider;
    QPointer<QSlider> m_kinLevelSlider;
    QPointer<QComboBox> m_kinRepCombo;
    QPointer<QCheckBox> m_kinVisibleCheck;
    QPointer<QCheckBox> m_kinShow2dCheck;
    // Model contour drawn on the 2-D channel map (sliceWin) for the displayed
    // channel — the SlicerAstro / ³ᴰBarolo model-vs-data diagnostic.
    vtkSmartPointer<vtkActor> m_kinematic2dContourActor;
    /// The Kinematic Model tool on / off: its build parameters are a block of Inspector >
    /// Parameters while it is on (see vtkWindowCube_Kinematic.cpp).
    void setKinematicToolOn(bool on);
    /// Overlay: launch the (async) model build + contour off the GUI thread.
    void runKinematicOverlay();
    /// Fit the parameters from the lasso selection.
    void runKinematicFit();
    QPointer<KinematicModelBlock> m_kinematicBuild;   ///< the build parameters, while the tool is on
    /// The Session Data row of the built overlay (empty with none): removing it removes the overlay.
    QString m_kinematicProductId;
    /// What the build in flight is made of, for its row.
    QVariantMap m_kinematicLaunchParams;
    /// The kinematic fit of the lasso selection as products: velocity field,
    /// model velocity fields, residuals, integrated spectrum and the source's
    /// measures (Session Data), each with how it was made. @p fitCall is the
    /// fit's call as recorded for the measures' replay (LassoReplay).
    void publishKinematicFit(const BackendKinematicFitResult &r,
                             const QString &selectionDescription,
                             const ReplayStep &fitCall);
    /// Take a product this window registered (by its stable key) out of Session
    /// Data, its cache and any pane showing it.
    void removeImageProduct(const QString &stableKey);
    /// (#580) Take one product, by its full id, out of this window whatever it
    /// is (a map, a spectrum, the PV diagram, a tool window): every pane showing
    /// it, a detached pane's window, the caches and the registry. The one place
    /// that knows everything a product leaves behind in this window.
    void dropSessionProduct(const QString &productId);
    /// (#580) What "Remove from Session" does here: drop each product, delete
    /// the temporary file a baseline cube left, and save the layout so a
    /// restart does not look for the product again.
    void removeSessionProducts(const QStringList &productIds);
    /// Delete a temporary cube once no viewer other than @p except reads it;
    /// viewers still closing keep it until they are destroyed.
    static void removeTemporaryFileWhenUnused(const QString &file, const QObject *except);
    /// (#580) Hand the Session Data tree this window's removal handler.
    void setupSessionRemoval();
    /// (#580) "Remove from Session" at the end of a row's context menu.
    void appendSessionRemoveAction(QMenu &menu, const QString &productId);
    /// Enable the dialog's "Fit from the lasso selection" when there is a
    /// selection to fit and no grow in flight.
    void refreshKinematicFitAvailability();
    QPointer<QPushButton> m_kinFitBtn;
    bool m_kinFitRunning{ false };
    quint64 m_kinOverlayGeneration{ 0 };   ///< bumped per Overlay: a residual answers only the latest
    quint64 m_kinBuildGeneration{ 0 };     ///< the Overlay the model build in flight belongs to
    quint64 m_kinInstalledGeneration{ 0 }; ///< the Overlay whose model is on screen
    /// A residual that arrived before its model was installed, published once it is.
    std::function<void()> m_kinPendingResidual;
    quint64 m_kinPendingResidualGeneration{ 0 };   ///< a fit request is out (held until its result is handled)
    const void *m_kinFitRequest{ nullptr };   ///< that request's watcher, to tell it from older ones
    QPointer<QLabel> m_kinFitInfo;
    /// One line per finding of a fit, for the dialog and the status bar.
    static QString describeKinematicFit(const BackendKinematicFitResult &r);
    /// Apply a finished async kinematic-model build: add the overlay actor.
    void onKinematicModelReady();
    /// Build (once) the live overlay control panel and wire its widgets.
    void ensureKinematicPanel();
    /// Apply the panel's representation choice (wireframe/surface) to the actor.
    void applyKinematicRepresentation();
    /// Redraw the model contour on the 2-D channel map for the current channel
    /// (no-op / removed when disabled or no overlay). Called by the slice-apply
    /// path on channel change and by the panel controls.
    void updateKinematic2dContour(bool render = true);
    /// Remove the kinematic-model overlay actor and hide the panel.
    void clearKinematicModelOverlay();

    // Movie export (F3, #54): record an animation (channel scan or camera orbit) at a
    // size chosen apart from the window, without holding the viewer up: an MP4 via
    // ffmpeg, or a PNG frame sequence when ffmpeg is unavailable.
    QPointer<visivo::MovieExporter> m_movieExporter;
    QPointer<QProgressDialog> m_movieProgress;
    /// Set while a movie frame is drawn: the camera is the movie's, not the user's,
    /// so the frame is no move for the refinement or for linked windows to follow.
    bool m_movieFrameActive{ false };
    /// Set when the destructor starts: the movie's end callbacks leave the window alone.
    bool m_movieTeardown{ false };
    /// The slice's camera before a channel scan (each channel refits it), put back
    /// when the channel the user was on is shown again.
    std::optional<LinkedCameraSync::Pose> m_movieSliceCamera;
    bool m_movieSliceCameraArmed{ false };
    int m_movieSliceCameraIndex{ -1 };   ///< the reload the second restore belongs to
    /// The slice camera set to `pose` and drawn, as a refit in code (not a move to send).
    void applySliceCameraPose(const LinkedCameraSync::Pose &pose);
    /// True while a movie is being exported.
    bool movieRunning() const;
    /// Prompt for movie options and start the export (vtkWindowCube_Movie.cpp).
    void showExportMovieDialog();
    /// Stop a movie being exported, if any (the window closes).
    void cancelMovieExport();
    /// A movie frame of the 2-D Slice as it stands on screen, colour bars included
    /// (LutColourBar::frameWithBars).
    QImage renderSliceFrame(const QSize &frameSize, QString *error);
    /// The 3-D view drawn here as a picture of @p frameSize, the colour bars (when given)
    /// in a strip beside it. @p camera is renderFrame's prepare hook (empty: the view's).
    QImage renderView3dFrame(const QSize &frameSize,
                             const std::optional<ColourBarColumn::Snapshot> &bar,
                             const std::function<void(bool)> &camera, QString *error,
                             const QImage &streamed = QImage());
    /// @p scene with the colour bars' strip to its right, in a frame of @p frameSize.
    static QImage withBarStrip(const QImage &scene, const QSize &frameSize,
                               const ColourBarColumn::Snapshot &bar, int viewHeight, double scale);
    /// Save the 3-D view as an image: PNG (size, transparent background), PDF or SVG
    /// (vectors for the axes, colour bar and title over the render). vtkWindowCube_Movie.cpp.
    void saveViewAs3d();

    // Linked views (F3): sync camera / channel / colour-scale across all open
    // cube viewers that have "Link views" enabled (vtkWindowCube_Link.cpp).
    static LinkedWindowRegistry<vtkWindowCube> s_registry;   // every open cube viewer (E-04 step 2)
    bool m_linkViews{ false };
    // §5.5: Linked is a MASTER with per-facet toggles rendered as two chips in the header
    // ("channel" · "LUT"). Each gates one propagation kind; both grey out when the master
    // is off.
    bool m_linkCamera{ true };   // STEP6-P5: gates ALL camera sync (2D panes + 3D, intra + cross)
    bool m_linkChannel{ true };
    bool m_linkLut{ true };
    bool m_linkRender{ true };    // gates the Volume↔Isosurface representation sync
    bool m_linkBlend{ true };     // gates the volume blend-mode (Composite/MIP/MinIP) sync
    bool m_linkNoReceiverHintShown{ false };   // "nothing to link" is one-shot per layout
    // STEP6-P2/P3: the shared Linked-2D view, stored GUTTER-INDEPENDENTLY (world point at the
    // data-area centre + world height filling it — see Pane2DView::cameraStateNormalized) so
    // panes with different colorbar gutters stay aligned. A pane that re-fits (range/LUT/resize)
    // re-adopts THIS instead of resetting to full-frame. Set from the pane last panned/zoomed.
    double m_linked2DCenter[2]{ 0., 0. };
    double m_linked2DWorldHeight{ 0. };
    bool   m_linked2DValid{ false };
    void reassertLinked2DCamera(int slot);     // re-apply the shared camera after a pane fit()
    // STEP6-P1: the singular 2-D SLICE viewport (ui->vtkImage) participates in the Linked-2D
    // camera too — it uses the SAME CubeGeom letterbox, so the gutter-independent math transfers.
    int  sliceSlot() const;                    // the visible slot showing Slice2D, or -1
    bool sliceCameraNormalized(double dataCenterXY[2], double &worldHeight) const;
    // The viewport and data area of 2-D pane @p slot (-1: the slice, else the first visible 2-D
    // pane), the frame that turns the gutter-independent view into the viewport's, which is
    // what an image window shares (LinkedViewFrame.h).
    bool linkFrame(int slot, visivo::linkview::Frame &frame) const;
    // refit: the shared view is being put back after this slice's own letterbox, not taken
    // from another view, so a send the user's move left waiting is kept (#358).
    void applySliceCameraNormalized(const double dataCenterXY[2], double worldHeight,
                                    bool render = true, bool refit = false);
    // Issue #358: the slice camera is sent to the linked 2-D views when a drawn frame shows it
    // moved, whatever moved it (wheel, drag, the Shift+R reset, a catalogue centring). The pose
    // is compared, not the camera's MTime, so a window/level drag or a bare
    // ResetCameraClippingRange (overlays) is not a move. Refits made in code (a new channel, a
    // resized pane) and a camera taken from a linked view are adopted, so they are not sent.
    void onSliceCameraFrame();                 // slice EndEvent → schedule a send if it moved
    void adoptSliceCamera();                   // camera taken from a linked view: not news
    void refitSliceCamera();                   // camera refitted in code: not news either
    LinkedCameraSync::Pose sliceCameraPose() const;
    LinkedCameraSync::Tracker m_sliceCameraTracker;
    // Issue #362: the 2-D axis labels (and the catalogue labels) are recomputed by EndEvent
    // observers, after the frame is drawn, so a frame that moved the camera is drawn once more
    // when the camera settles: Shift+R, a fit, a zoom to a region or a camera taken from a linked
    // view left the old labels up until the next interaction. The redraw is at the same camera,
    // so it asks for no other. The slice's check runs in onSliceCameraFrame.
    void onMomentCameraFrame();                // moment EndEvent → redraw if the camera moved
    // A resize reaches the 2-D panes' fit before their render windows have adopted the new size,
    // so the fit reads the old one and keeps the image where it was while the axes (laid out at
    // the size the frame drew) move to the new gutter. The frame is where the drawn size is
    // known: when it is not the size of the last fit, the pane is fitted again (issue #747).
    void refitIfViewportChanged(bool slice);
    void onSliceViewportFrame() { this->refitIfViewportChanged(true); }
    void onMomentViewportFrame() { this->refitIfViewportChanged(false); }
    visivo::ViewportRefitGate m_sliceRefitGate;
    visivo::ViewportRefitGate m_momentRefitGate;
    LinkedCameraSync::OverlayFollow m_sliceOverlayFollow;
    LinkedCameraSync::OverlayFollow m_momentOverlayFollow;
    QTimer m_sliceOverlayRedraw;
    QTimer m_momentOverlayRedraw;
    // Tags of this window's EndEvent observers on sliceWin / momentWin. The member-function
    // AddObserver overload is not removed with this object, and the QVTK widgets holding the
    // render windows outlive the members above: the destructor removes them.
    std::vector<unsigned long> m_sliceFrameTags;
    std::vector<unsigned long> m_momentFrameTags;
    QPointer<QToolButton> m_linkCameraChip;    // per-facet toggle (camera)
    QPointer<QToolButton> m_linkChannelChip;   // per-facet toggle
    QPointer<QToolButton> m_linkLutChip;       // per-facet toggle
    QPointer<QToolButton> m_linkRenderChip;    // per-facet toggle (Volume/Isosurface)
    QPointer<QToolButton> m_linkBlendChip;     // per-facet toggle (blend mode)
    void refreshLinkedFacetChips();            // enabled/checked state follows the master
    void showLinkNoReceiverHint(int srcSlot);  // §5.5 one-shot hint near the chip
    bool m_applyingLinkedUpdate{ false };                  // echo guard
    int m_lastLinkedChannel{ -1 };                         // dedup for channel broadcasts
    // Issue #338: the 3-D camera is sent to linked peers when a frame shows it
    // moved, whatever moved it (mouse, Camera menu, R key, code). The EndEvent
    // observer sits on the 3-D render window, kept weakly so the destructor
    // removes it from the right object, and only if it is still alive.
    unsigned long m_cubeCameraFrameTag{ 0 };
    vtkWeakPointer<vtkRenderWindow> m_cubeCameraRenderWindow;
    LinkedCameraSync::Tracker m_linkCameraTracker;
    QPointer<QAction> m_actLinkViews;
    /// Toggle this viewer's participation in the linked-views group. Turning it on also
    /// brings the other open cube windows that are off into the group (issue #753): the
    /// toolbar button and Tools > Views > Link Views are this one state, and one press links.
    void setLinkViews(bool on);
    /// The state change behind setLinkViews. @p broadcast false: join the group without
    /// sending this window's camera and channel (a window brought in by another one).
    void applyLinkViews(bool on, bool broadcast);
    /// After each 3-D frame: schedule a send to linked peers if the camera moved.
    void onCubeCameraFrame();
    /// The 3-D camera's pose, as linked peers see it (no camera: a default pose).
    LinkedCameraSync::Pose cubeCameraPose() const;
    void broadcastLinkedCamera();
    // Camera is shared RELATIVE to each cube's own data bounds (direction,
    // view-up, and zoom/pan as fractions of the data diagonal), so cubes of
    // different size/extent stay correctly framed on their own data.
    void applyLinkedCamera(const double dir[3], const double up[3], const double relOffset[3],
                           double relDist, double relScale, double viewAngle, bool render = true);
    void broadcastLinkedChannel(int channel0);
    // Channel sync for heterogeneous cubes: match by SPECTRAL VALUE (velocity)
    // when the units match AND the velocity falls within the peer's range (same
    // object → physical alignment); otherwise map PROPORTIONALLY by channel
    // fraction (unrelated cubes → both scan their full range together).
    void applyLinkedChannel(int channel0, double fraction, double spectralValue,
                            bool hasSpectral, const QString &spectralUnit);
    // Shared colour: colormap name + volume stretch (scale mode + gamma). The
    // table RANGE is intentionally NOT shared — it is data-dependent and each
    // cube is auto-ranged to its own data.
    void broadcastLinkedColour();
    void applyLinkedColour(const QString &name, int scaleMode, double gamma);
    // STEP6-P4: cross-window 2-D camera sync. The 2-D view is copied GUTTER-INDEPENDENTLY (world
    // point at the data-area centre + world height, STEP6-P3) — this only makes sense between cubes
    // that share the spatial WORLD grid, so it is gated on sameSpatialGrid2D (D1: same-grid only).
    void broadcastLinked2DCamera(const double dataCenterXY[2], double worldHeight, int srcSlot = -1);
    void applyLinked2DCamera(const double dataCenterXY[2], double worldHeight);
    // STEP6-P4: cross-window 2-D SLICE colour sync — colormap name + stretch (scale mode + gamma)
    // + invert. Like broadcastLinkedColour (the 3-D volume path) the table RANGE is NOT shared
    // (data-dependent), so this needs no same-grid gate — colormap/stretch transfer to any cube.
    void broadcastLinked2DSliceLut();
    void applyLinked2DSliceLut(const QString &name, int scaleMode, double gamma, bool invert);
    // STEP6-P4: cross-window MOMENT / image-product colour sync. Product ids are per-window
    // scoped ("<stem>@<dataset>#<win>"), so peers are matched by the WINDOW-INDEPENDENT stem
    // (e.g. "moment0", "linewidth_fwhm") — deterministic for moments + line-width. Colormap +
    // scale + gamma + invert transfer (range is NOT shared, like the slice/volume paths).
    static QString productStem(const QString &productId);   // the part before '@'
    void broadcastLinked2DImageLut(const QString &stem, const QString &name, int scaleMode,
                                   double gamma, bool invert);
    void applyLinked2DImageLut(const QString &stem, const QString &name, int scaleMode,
                               double gamma, bool invert);
    // Apply a normalized 2-D view to every visible 2-D pane in THIS window (slice + image
    // products); @p skipSlot excludes the source pane (−1 = none). Shared by the intra-window
    // propagate and the cross-window apply.
    void applyNormalizedTo2DPanes(const double dataCenterXY[2], double worldHeight, int skipSlot);
    // True when @p peer shares this cube's 2-D spatial world grid (dimensions + x/y spacing +
    // x/y origin), so a world-coordinate camera transfers directly (STEP6-P4 / D1).
    bool sameSpatialGrid2D(const vtkWindowCube *peer) const;
    // Shared volume blend mode (0=Composite, 1=MIP, 2=MinIP).
    int m_volumeBlendMode{ 0 };
    void broadcastLinkedBlendMode();
    void applyLinkedBlendMode(int idx);
    // Linked 3-D representation (Volume ↔ Isosurface). Like the blend mode this is
    // gated only by the Link-views master (no per-facet chip).
    void broadcastLinkedRenderMode();
    void applyLinkedRenderMode(bool isosurface);

public:
    // ── Link Views with an image window (issue #522, vtkWindowCube_LinkImage.cpp) ──
    // An image window joins the same Link Views group as an "other-kind" peer:
    // its pan and zoom and the cube slice's follow each other by sky centre and
    // angular scale (through AstroUtils, whatever the two grids), the cursor of
    // one is a crosshair in the other, and regions and PV paths go across.
    /// The cube windows that have Link Views on (the peers an image window reaches).
    static QList<QPointer<vtkWindowCube>> linkedPeers();
    /// A window opened or closed: re-gate Link Views on every cube window.
    static void refreshLinkTargets();
    /// Every open cube window, linked or not: an image's Link Views needs a target.
    static int openCount();
    /// The context of this window's dataset for the region routes.
    visivo::regions::ExportContext regionContext() const;
    /// An image's view, in its own pixels (@p from is its sky), on this slice.
    void applyLinkedImageView(AstroUtils &from, const AstroUtils::View &view);
    /// The cursor of an image, at pixel (px, py) of @p from, as a crosshair here.
    void showLinkedCursor(AstroUtils &from, double px, double py);
    void hideLinkedCursor();
    /// Regions read from a file or sent from an image: put in the list as one change, select
    /// the first, and analyse the first with an area.
    void applyImportedRegions(const visivo::regions::ImportResult &result);
    /// Cut a PV along a path in this cube's pixels (a line drawn on an image).
    bool startPvAlongPath(const std::vector<std::array<double, 2>> &path);
    /// This cube's sky; null without a celestial WCS.
    AstroUtils *linkSky();

protected:
    void setupLinkImageActions();
    /// The linked images' list of cursors: the slice cursor at display (x, y).
    void sendLinkedCursor(int displayX, int displayY);
    /// Send the selected region (with its rings) or all of them to the linked images.
    void sendRegionsToImages(bool selectedOnly);
    LinkedDatasetSky m_linkSky;
    SkyCursorOverlay m_linkCursor;
    QElapsedTimer m_linkCursorClock;
    QPointer<QAction> m_actSendSelectedRegion;
    QPointer<QAction> m_actSendAllRegions;

    // ── Copilot actions ─────────────────────────────────────────────────────
    // Apply the scientific copilot's visualisation directives (from the Copilot
    // panel's `actionsRequested` signal) to this viewer, in order. Display-only
    // and reversible: a snapshot of the affected state is taken before the batch
    // so undoCopilotActions() can restore it. See docs/technical/design/copilot-backend.md.
    void applyCopilotActions(const QList<QJsonObject> &actions);
    void undoCopilotActions();
    void setCopilotRenderMode(bool iso);   ///< flip Volume↔Isosurface + resync sidebar/menu
    void applyCopilotBlendMode(int idx);   ///< blend mode + resync sidebar AND menu actions
    struct CopilotSnapshot
    {
        bool valid{ false };
        QString colormap;
        QString threshold;
        bool isosurface{ false };
        int blendMode{ 0 };
        int channel0{ 0 };   // 0-based
        // Camera is captured/restored only when a batch includes reset_camera, so
        // Undo reverts a copilot reset without clobbering the user's own moves.
        bool cameraCaptured{ false };
        double camPos[3]{ 0, 0, 0 };
        double camFoc[3]{ 0, 0, 0 };
        double camUp[3]{ 0, 0, 0 };
        double camScale{ 1.0 };
        // The ray-traced view's, when it is the one shown; in the cube's own voxels, as
        // the view may be entered again from the other side (preview or backend) before Undo.
        QJsonObject rayCamera;
    };
    CopilotSnapshot m_copilotUndo;
    vtkNew<vtkVolume> volume;
    vtkNew<vtkColorTransferFunction> volumeColorTransferFunction;
    vtkNew<vtkPiecewiseFunction> volumeOpacity;
    vtkSmartPointer<vtkGPUVolumeRayCastMapper> volumeMapper;  // stored for blend-mode changes
    vtkNew<vtkPlaneSource> remoteCuttingPlaneSource;
    vtkNew<vtkActor> remoteCuttingPlaneActor;
    // The plane's border, as its own untextured actor. The textured plane's
    // own EdgeVisibility is modulated by that texture, so on an empty channel
    // — where the slice maps to the bottom of the colormap, which is black —
    // the plane and its edges both vanished into the background and the plane
    // looked as though it had been switched off.
    vtkNew<vtkActor> remoteCuttingPlaneEdgeActor;
    // Texture sampling the 2D slice colors (sliceColors output) mapped onto
    // the cutting plane in the 3D view, so the plane shows the actual slice
    // content instead of a plain green fill.
    vtkSmartPointer<vtkTexture> remoteCuttingPlaneTexture;

    // ── 3D View options (configurable via the View menu) ─────────────────────
    QPointer<QAction> actionShowCuttingPlane;       // toggle plane visibility
    QPointer<QAction> actionShow3dWcsAxes;          // toggle WCS axis labels
    QPointer<QAction> actionPlaySlices;             // play/pause slice loop
    QPointer<QAction> actionPickSpectrum3d;         // pick spectrum on plane click
    QActionGroup    *cuttingPlaneOpacityGroup{ nullptr };
    QActionGroup    *animationFpsGroup{ nullptr };
    QActionGroup    *animationModeGroup{ nullptr };
    enum class AnimationMode { Loop, Bounce, Once };
    AnimationMode animationMode{ AnimationMode::Loop };
    int animationFps{ 5 };
    int animationDirection{ +1 };
    QTimer sliceAnimationTimer;
    /// Closed while still loading or computing: the window is hidden at once
    /// and the close completes when the work ends (polled by this timer).
    QTimer m_closeWhenIdleTimer;
    bool m_closeWhenIdle{ false };
    void setCuttingPlaneOpacity(double opacity);
    void advanceSliceAnimation();
    void setSliceAnimationActive(bool active);
    void apply3dWcsAxesVisibility(bool visible);
    void refresh3dWcsAxes();   // re-fits ranges/labels from current cube + WCS
    void refresh3dWcsAxesIfShown();   // after the frame, the label format or the spectral axis changes
    void hideEdgeOn3dWcsAxes();   // before a render: leave out an axis the camera looks along
    vtkSmartPointer<vtkCubeAxesActor> wcs3dAxesActor;
    // The render hook that does it, and the renderer it is on.
    unsigned long m_wcs3dAxesStartTag{ 0 };
    std::array<bool, 3> m_wcs3dAxisShown{ true, true, true };   // false: looked along, blanked
    unsigned m_wcs3dRefreshCount{ 0 };   // see visivo::boxAxisRangeTop
    vtkWeakPointer<vtkRenderer> m_wcs3dAxesRenderer;
    // What the box prints (title and five labels per axis), kept for the vector
    // export, whose corner labels are the first and last.
    std::array<QString, 3> m_wcs3dAxisTitle;
    // Per axis, the labels of its two sides (a sky axis reads a little differently on each).
    std::array<std::array<QStringList, 2>, 3> m_wcs3dAxisLabels;
    // Pick handler tag on the cube interactor (so we can disconnect cleanly).
    unsigned long cube3dPickObserverTag{ 0 };
    unsigned long cube3dPickPressTag{ 0 };
    unsigned long cube3dPickMoveTag{ 0 };
    bool m_pick3dDragged{ false };   ///< the press left the click radius (a rotation, not a pick)
    std::array<int, 2> m_pick3dPressPos{ -1, -1 };   ///< where the left press began (a drag is no pick)
    void install3dPickObserver();
    void remove3dPickObserver();
    void handle3dPickEvent(const std::array<int, 2> &pos);
    /// The isosurface is what the 3-D view draws (setCubeRenderModeLocally):
    /// Isosurface can be checked while the volume stays up, waiting for a mesh.
    bool m_isosurfaceDrawn{ false };
    /// The surface on screen belongs to the data before a swap (full resolution, a new
    /// unit): hidden, not replaced by the volume, until the new one arrives.
    bool m_isoStale{ false };
    bool m_isoHeld{ false };           ///< a surface made from this cube is in the scene
    std::array<int, 3> m_isoStride{ 1, 1, 1 };   ///< that surface's voxels per sample (z, y, x)
    QStringList m_isoSampledFor;                 ///< and why it is above 1 (#1124)
    bool isosurfaceMeshHeld() const;   ///< a surface (maybe stale) is there to draw
    void cancelIsosurfaceCompute();    ///< what is in flight is stale, and not a duplicate of the next
    void discardIsosurface();          ///< no surface to wait for: out of the scene, volume stands in
    /// THE place that makes the scene follow the mode: in Isosurface mode the volume and
    /// its bar never show once there is a surface, whichever path just touched the
    /// colours, the unit, the threshold or the data. Cheap when nothing has to change.
    void applyCube3dMode();
    void applyCubeOpenResult(const CubeOpenStageResult &result);
    void applyIsosurfaceResult(const AsyncIsosurfaceResult &result);
    void startAsyncIsosurface(double isoValue);

    // ── Isosurfaces at several levels (issue #526; vtkWindowCube_IsoLevels.cpp) ──
    /// The levels, each with its colour and opacity; empty: ONE surface at the
    /// threshold, as before. With levels the threshold no longer moves the
    /// surfaces (it still drives the volume).
    QVector<visivo::isolevels::Level> m_isoLevels;
    /// The opacity ramp the Isosurface Levels block last chose, kept for the next switch-on.
    visivo::isolevels::Ramp m_isoRamp{ visivo::isolevels::Ramp::Increasing };
    visivo::isolevels::OpacityRange m_isoOpacityRange;
    /// The surfaces of the levels beyond the first, drawn with
    /// currentIsosurfaceActor (the first, the lowest level).
    QVector<vtkSmartPointer<vtkActor>> m_isoExtraActors;
    QVector<double> m_isoInFlightLevels;   ///< the levels of the request in flight
    int m_isoSavedMultiSamples{ 0 };       ///< the window's samples, restored when peeling ends
    bool m_isoThroughMask{ false }; ///< the surface last asked for is of the masked voxels
    bool m_isoRerunPending{ false };       ///< asked again while the local (ROI) compute ran
    QVector<double> m_isoDrawnValues;      ///< the level of each drawn surface, ascending
    /// The single surface's colour (*Surface color*), kept while levels are in use and sent to
    /// the Remote session, which draws that one surface.
    QColor m_isoSingleColour{ 255, 128, 255 };
    void pushIsoColourToRemote();
    QPointer<IsoLegend> m_isoLegend;
    QPointer<QWidget> m_isoLevelsRow;
    bool isoLevelsActive() const { return !m_isoLevels.isEmpty(); }
    /// Every surface the 3-D view draws: the first, then the extras.
    QVector<vtkActor *> isoSurfaceActors() const;
    /// The editor of the levels, filled from what the window has now.
    IsoLevelsPanel *buildIsoLevelsPanel();
    void setIsoLevels(const QVector<visivo::isolevels::Level> &levels);
    void clearIsoLevels();
    /// The colour map's colour at a data value (the default of a level).
    QColor isoColourAt(double value) const;
    /// Colour and opacity of each level onto its surface, depth peeling when a
    /// surface is translucent, the legend.
    void applyIsoLevelStyle();
    void refreshIsoLegend();
    void removeIsoExtraActors();
    void scheduleIsosurfaceRecompute();
    void setCubeRenderModeLocally(bool isosurfaceMode);
    void updateCube();
    std::array<int, 6> computeVisibleROI();
    bool requestHighResCube();
    void updateRemoteCuttingPlane(int sliceIndex);
    /// Fill and border in one call: they are one plane to the user. The
    /// successful-update path used to turn the fill on unconditionally, so
    /// switching the plane off and then changing channel brought it back.
    void setRemoteCuttingPlaneVisible(bool visible);
    int remoteSliceCount() const;
    int clampRemoteSliceIndex(int sliceIndex) const;
    double remoteSliceCoordinate(int sliceIndex) const;
    SpectralAxisDescriptor spectralAxisDescriptor() const;
    double spectralAxisValue(double datasetVoxelIndex, bool *ok = nullptr) const;
    QString formatSpectralAxisValue(double datasetVoxelIndex, int precision = 12) const;
    /// The value as the channel strips show it (visivo::spectral::stripValueText): the digits the
    /// channel's width needs, the same text for the 2-D and the 3-D strip (#980).
    QString formatSpectralStripValue(double datasetVoxelIndex) const;
    /// The text the channel strips read (the hidden lineSpectral): the strip value of a channel,
    /// with its full-precision value kept for the tooltip; or any other text (a simulation's
    /// coordinate). pushSpectralReadout hands it to a strip.
    void setSpectralReadout(double datasetVoxelIndex);
    void setSpectralReadoutText(const QString &text);
    void pushSpectralReadout(ChannelOverlay *strip) const;
    QString spectralAxisTitle() const;
    /// Give @p plot the spectral-axis context the line overlay needs (CTYPE,
    /// unit, rest frequency).
    void pushSpectralAxisContext(ProfileWidget *plot) const;
    double m_restFreqHz{ 0.0 };
    double m_headerRestFreqHz{ 0.0 };   ///< the header's; a Spectral Axis choice leaves it
    /// Backend-declared server-side rendering capability. Defaults to TRUE so a
    /// backend that predates the flag keeps the old behaviour (offer it, and let
    /// the request fail with its own message) rather than losing the option.
    bool m_serverSideRenderingAvailable{ true };
    QString spectralAxisTooltip() const;
    void refreshSpectralAxisUi();
    /// The spectral axis as shown (issue #496): the file's linear WCS, or a
    /// table from /v1/spectral/axis in another quantity and frame.
    struct SpectralAxisChoice
    {
        QString quantity{ QStringLiteral("native") };   ///< native, frequency, vrad, vopt
        QString frame{ QStringLiteral("native") };      ///< native or a SPECSYS name
        double restFreqHz{ 0.0 };                       ///< 0: the header's
        bool tableActive{ false };
        QVector<double> values;                         ///< one per channel
        QString unit, ctype, frameName, note;
        /// The unit the axis is shown in (issue #582): native, or m/s, km/s, Hz,
        /// kHz, MHz, GHz. `shownUnit` is the unit the last answer was in (also
        /// for the file's own axis), `unitOptions` what the axis can be shown in.
        QString displayUnit{ QStringLiteral("native") };
        QString shownUnit;
        QStringList unitOptions;
        QString nativeFrame;                            ///< the file's SPECSYS
        /// The choice last ASKED for: a second pick before the first answer
        /// builds on it, and only the latest request's answer is applied.
        QString askedQuantity{ QStringLiteral("native") };
        QString askedFrame{ QStringLiteral("native") };
        double askedRestFreqHz{ 0.0 };
        QString askedUnit{ QStringLiteral("native") };
        quint64 requestSeq{ 0 };
    };
    SpectralAxisChoice m_spectralAxis;
    /// The axis the window shows, as products computed on the backend (moments,
    /// PV) are asked for it: the file's own unless Spectral Axis changed it.
    BackendSpectralChoice spectralChoiceForProducts() const;
    QPointer<QMenu> m_menuSpectralAxis;
    void setupSpectralAxisMenu();
    void requestSpectralAxis(const QString &quantity, const QString &frame, double restFreqHz,
                             const QString &unit, bool quiet = false, bool failQuietly = false);
    /// The Unit submenu of Spectral Axis: what the axis answered it can be shown in.
    QPointer<QMenu> m_menuSpectralUnit;
    void rebuildSpectralUnitMenu();
    /// The spectral axis is shown in @p newUnit instead of @p oldUnit (issue #582):
    /// the PV's typed limits (m_pvRangeFrom/To, values of the axis) are converted
    /// when the units measure the same thing, cleared when they do not (velocity
    /// to frequency), and the diagram recomputed over the same part of the band.
    void convertPvRangeForUnit(const QString &oldUnit, const QString &newUnit);
    void applySpectralAxisChange();
    bool remoteHasWcsAxis(int axis) const;
    double remoteVoxelToWcs(int axis, double voxelIndex, bool *ok = nullptr) const;
    /// The same in the file's own units (what the header says), before the
    /// axis-unit table.
    double remoteVoxelToNative(int axis, double voxelIndex, bool *ok = nullptr) const;
    QString remoteFormatAxisCoordinate(int axis, double voxelIndex) const;
    QString remoteAxisTitle(int axis) const;
    void updateWcsStatusIndicator();
    int selectedWcsFrame() const;
    int remoteNativeCelestialFrame() const;
    visivo::SkyFrame remoteNativeSkyFrame() const;
    bool remoteHasCelestialAxes() const;
    /// The sky position of file pixel (x, y), as the probe readout writes it (empty: none).
    QString worldLabelAtPixel(double x, double y) const;
    /// True, after saying so, when the file is in FK4-NO-E: its sky is never
    /// converted, so a catalogue cannot be placed on it (issue #575).
    bool catalogueBlockedByFrame(const QString &title);
    bool convertRemoteCelestialCoordinates(double nativeX, double nativeY, double &frameX,
                                           double &frameY) const;
    /// The sky position of cube pixel (@p voxelX, @p voxelY) (0-based, full
    /// resolution) in the file's own frame, through its projection once the header
    /// has arrived (requestSkyHeader), the linear plane about CRPIX until then
    /// (SkyProjection.h). False without celestial axes or off the projection.
    bool remoteNativeSkyAt(double voxelX, double voxelY, double &lon, double &lat) const;
    /// The same in the frame the menu selects (convertRemoteCelestialCoordinates).
    bool remoteFrameSkyAt(double voxelX, double voxelY, double &frameX, double &frameY) const;
    /// The cube pixel at (@p lon, @p lat) in the file's own frame: the inverse.
    bool remoteNativePixelAt(double lon, double lat, double &voxelX, double &voxelY) const;
    visivo::skyproj::LinearPlane remoteLinearSkyPlane() const;
    /// Starts reading the header the projection comes from, off the GUI thread
    /// (LinkedDatasetSky::request); the axes and readouts redraw when it arrives.
    void requestSkyHeader();
    // Coordinate @p axis (0 or 1) of voxel (@p voxelX, @p voxelY) in the selected
    // frame: both pixel axes feed both sky coordinates once the frame differs
    // from the native one. Without WCS, the voxel index (as remoteVoxelToWcs).
    double remoteFrameCoordinate(int axis, double voxelX, double voxelY) const;
    QString formatRemoteOverlayCoordinate(int axis, double value, double axisSpan = -1.0) const;
    QString remoteOverlayAxisTitle(int axis) const;
    QString formatDegreeCoordinate(double value, double axisSpan = -1.0) const;
    void updateDataStatePanel();
    QString currentWcsFrameLabel() const;
    QPointer<QLabel> m_wcsFrameValue;   ///< Properties > WCS > Frame, kept in step with the menu
    void setRegionMode(RegionMode mode, bool active);
    void updateSliceWcsOverlay();
    void updateMomentWcsOverlay();
    void set2dWcsOverlayVisible(bool visible);
    void ensureOverlayTickActors(vtkRenderer *renderer,
                                 std::vector<vtkSmartPointer<vtkTextActor>> &xActors,
                                 std::vector<vtkSmartPointer<vtkTextActor>> &yActors);
    void invalidateWcsOverlayCache();
    void applyDefaultWcsFormatForSelectedFrame();
    void requestWcsOverlayRender();
    void updateMomentProvenancePanel();
    void updateSanityPanel();

    // The pixel histogram, a tab of the Results row (one at a time; the row deletes it)
    QPointer<PixelHistogramWidget> m_histogramWindow;

    // Colour-scale stretch (Linear/Log/Sqrt/Square/Power) tracked per display so
    // it survives reopening the LUT dialog and colormap swaps.
    LutScale::Mode m_sliceScaleMode{ LutScale::Mode::Linear };
    // Channel maps compared by eye need ONE colour scale: when set, a new channel
    // keeps the slice's range instead of stretching to its own min/max. Set by
    // the user, and automatically by any range they choose explicitly (a percentile
    // preset, the clip fields, the histogram), which a channel change used to undo.
    bool m_sliceRangeLocked{ false };
    void setSliceRangeLocked(bool locked);
    // The 2D Slice's BACKGROUND: empty = the current channel; else the id of a
    // full-field 2-D product (a moment map) shown in its place, on the same pixel
    // grid, so the slice tools — the PV path first of all (Serra: draw the cut on
    // a moment 0/1 map) — work on it unchanged. Channels keep loading into the
    // cache meanwhile and come back when the background returns to "Channel".
    QString m_sliceBackdropProductId;
    std::array<double, 2> m_sliceRangeBeforeBackdrop{ 0.0, 0.0 };
    bool m_sliceRangeLockedBeforeBackdrop{ false };
    // The slice's own colour map, kept while it wears the map's (the map shows
    // with the same colours as in its own pane).
    QString m_sliceLutNameBeforeBackdrop;
    LutScale::Mode m_sliceScaleBeforeBackdrop{ LutScale::Mode::Linear };
    double m_sliceGammaBeforeBackdrop{ 2.0 };
    bool m_sliceInvertBeforeBackdrop{ false };
    /// The pane the slice wears the map in. Any explicit view change there (or a
    /// relayout that moves the slice away) clears the background.
    int m_sliceBackdropSlot{ -1 };
    /// How the map looked in its own pane at the moment it became the slice's
    /// background — the user may have changed its colours there.
    struct BackdropLook
    {
        bool valid{ false };
        QString lutName;
        LutScale::Mode scale{ LutScale::Mode::Linear };
        double gamma{ 2.0 };
        bool invert{ false };
        bool clamp{ false };
        double lo{ 0.0 };
        double hi{ 0.0 };
        bool userRange{ false };   ///< lo/hi were chosen in the map's pane
    };
    BackdropLook m_pendingBackdropLook;
    /// The map's range as put on the slice: while the user has chosen none (in the map's pane
    /// or on the slice), a recompute of the map brings its new one, as in that pane.
    std::array<double, 2> m_backdropInstalledRange{ 0.0, 0.0 };
    bool m_backdropRangeFollows{ false };
    void installBackdropRange(vtkImageData *map, double lo, double hi);
    /// The slice's background map was computed again: its new pixels, title and range.
    void showBackdropPixels(const Product2D &map);
    /// The one place that titles the slice's colour bar, from what the slice shows.
    void refreshSliceBarTitle();
    /// @p cubeTitle for a channel on the slice, the map's unit while the slice wears one
    /// (issues #1094, #1099): the colour bar's title, and with the cube's unit the histogram's.
    QString sliceTitle(const QString &cubeTitle) const;
    QString sliceValueUnit() const { return sliceTitle(m_brightnessUnit); }
    /// The slice's colour map for the channels, also while the slice wears a map.
    QString channelLutName() const
    {
        return m_sliceBackdropProductId.isEmpty() ? m_activeSliceLutName
                                                  : m_sliceLutNameBeforeBackdrop;
    }
    // While the slice wears a map, the pane that showed the slice keeps showing the
    // CHANNELS: a display-only "Channels" product (this id, not in the registry),
    // fed by every channel the slice receives, with the channel bar on it.
    QString channelMirrorId() const { return scopedProductId(QStringLiteral("channels")); }
    int channelMirrorSlot() const;
    void updateChannelMirror(vtkImageData *img, double lo, double hi);
    /// The range last installed on the Channels pane: a pane range that differs
    /// from it was set by the user there, and is kept across channels.
    std::array<double, 2> m_channelMirrorInstalledRange{ 0.0, 0.0 };
    bool m_channelMirrorUserRange{ false };   ///< sticky once the user set one
    /// The PV paths on the map panes of the slice's field (channels, moments): the current PV's
    /// where its rule says (SliceToolRules.h), and the thin line of any PV set to "Show path
    /// on all maps".
    void refreshPaneOverlayPaths();
    void setSliceBackdrop(const QString &productId);
    /// Products that can be the slice background: image products covering the
    /// whole field on the slice's pixel grid. Pairs of (product id, label).
    QList<QPair<QString, QString>> sliceBackdropCandidates() const;
    /// One product of that list, without building it (the pane rules ask on every event).
    bool isSliceBackdropCandidate(const QString &productId) const;
    /// The slice's pixel grid the candidates are compared with.
    void sliceGridDims(int dims[3]) const;
    bool fitsSliceGrid(const QString &key, const Product2D &p, const int dims[3]) const;
    /// Drops the background if its product is gone.
    void refreshSliceBackdropCombo();
    /// A visible pane showing a map the slice can take as background (active
    /// pane preferred), or -1.
    int momentPaneForSliceTools() const;
    /// Before a slice tool arms: when the 2-D Slice is not on screen but a
    /// moment map is, turn that pane into the slice with the map as background.
    /// False when there is neither.
    bool ensureSliceForTools();
    double m_sliceScaleGamma{ 2.0 };
    LutScale::Mode m_volumeScaleMode{ LutScale::Mode::Linear };
    double m_volumeScaleGamma{ 2.0 };
    // ── The 3-D volume's scale (issue #83) ───────────────────────────────────
    // Colours, opacity ramp and threshold slider follow one scale: Linear, Log,
    // Sqrt, Square, Power. A field spanning orders of magnitude (a simulation
    // density) is unreadable in linear. A remote view gets the functions point
    // by point (set_transfer_functions), as its own ramp is linear. Chosen in
    // the LUT editor (Edit), the one place for the volume's colour range and scale.
    /// Under the Threshold slider: the share of voxels above it (ThresholdShare.h).
    QPointer<QLabel> m_thresholdShareLabel;
    void updateThresholdShare(double threshold);
    /// The share of all voxels that are drawn above ``threshold`` through the
    /// default mask (None without the mask's voxels on this grid).
    std::optional<double> maskedThresholdShare(vtkImageData *image, double threshold,
                                               bool *someAbove = nullptr, bool below = false) const;
    /// After a scale change: colour map (unless ``rebuildColours`` is false:
    /// the LUT editor has built it, over its own range), opacity, slider,
    /// remote and linked views again.
    void onVolumeScaleChanged(bool rebuildColours = true);
    /// The Scale row of Display > 3-D View: one stretch for the volume, applied as the LUT
    /// editor applies it. Square/Power (editor-only) show as Linear, as on the slice.
    void setVolumeScale(LutScale::Mode mode);
    void syncVolumeScaleRow();   ///< show m_volumeScaleMode in the row, without applying it
    /// The opacity ramp over [lower, upper] for ``threshold``, on the scale; from
    /// the mask's opacity floor while the volume is drawn through the mask.
    void fillVolumeOpacity(vtkPiecewiseFunction *f, double threshold, double lower,
                           double upper) const;
    /// True while the volume is drawn through the default mask: here (Local, the
    /// masked copy is the volume) or on the session (Remote, the switch is on).
    bool volumeThroughMask() const;
    /// The data range the volume's functions span: the local preview's, or
    /// for a view drawn only on the backend, the range the backend reported.
    std::optional<std::pair<double, double>> volumeDataRange() const;
    /// The Min..Max the volume's colours span: the LUT editor's when set there,
    /// else the data's (the backend's full range for a remote view in Linear).
    std::pair<double, double> volumeColourRange() const;
    /// A live remote view in Linear with no editor range: the backend draws with
    /// its own LUT and ramp over the full cube's range.
    bool remoteDrawsOwnLut() const;
    /// Min..Max were typed in the LUT editor (reset by a new map or new data).
    bool m_volumeLutUserRange{ false };
    /// The Min..Max behind m_volumeLutUserRange, as typed: a Log table floors a Min <= 0, so
    /// the table cannot give it back when the stretch returns to Linear.
    std::array<double, 2> m_volumeTypedRange{ 0.0, 0.0 };
    /// The scale a cube opens with, chosen once from its first known range:
    /// Log for values all positive over three decades or more (a simulation
    /// density, an emission measure), in 3-D and on the slice; Sqrt in 3-D for a
    /// cube drawn through its default line mask; else linear.
    void chooseDefaultScale(double minValue, double maxValue);
    /// A view that opened Linear because its default line mask had not come yet
    /// takes the masked default (Sqrt) when it does; once, and never over a
    /// scale the user or a linked view set.
    void adoptMaskedDefaultScale();
    /// The volume's colours in another stretch over the range on screen; the data's
    /// range where the view has none of its own.
    void restretchVolume(LutScale::Mode mode);
    /// The volume's colours (map and stretch) over the range the view holds, its
    /// flags untouched. False with no range of its own: nothing is done.
    bool buildVolumeLutOverOwnRange(const QString &name);
    /// The same over the backend's full range, where the remote view draws with its own
    /// LUT (remoteDrawsOwnLut()). Else nothing is done.
    void buildVolumeLutOverRemoteRange(const QString &name);
    bool m_defaultScalePlain{ false };
    /// The colour range (and with it the scale) was set in the LUT editor, not
    /// started by a default.
    bool volumeRangeTypedByUser() const;
    /// The volume's colour map over ``low``..``high`` as the backend chose it
    /// (issue #755), as if typed in the LUT editor (local and remote views
    /// draw with it, a new map or new data goes back to the data's range).
    /// Nothing once a range was typed or a default was applied.
    void applyDefaultVolumeRange(double low, double high, bool reapply = false);
    bool m_defaultVolumeRangeApplied{ false };
    std::pair<double, double> m_defaultVolumeRange{ 0., 0. };
    bool m_defaultScaleChosen{ false };

    // ── The default line mask of a spectral-line cube (#755) ─────────────────
    /// The window's "Default mask" switch: the user's wish, kept across Local
    /// and Remote. On unless turned off; it acts only where a mask exists.
    bool m_defaultMaskWanted{ true };
    /// The mask the preview came with, on the preview's grid (x fastest), and
    /// where that grid sits in the cube; a remote session's numbers of it.
    std::optional<visivo::defmask::Info> m_defaultMaskLocal;
    QByteArray m_defaultMaskData;
    std::array<int, 3> m_defaultMaskDims{ 0, 0, 0 };
    CubeLodGeometry::Sampling m_defaultMaskSampling;
    std::optional<visivo::defmask::Info> m_defaultMaskRemote;
    /// What was sent to the session about the switch since its mask appeared.
    visivo::defmask::MaskPush m_defaultMaskPush;
    /// The volume drawn through the mask (a copy for the volume only: the 2-D
    /// panes, the picker and the statistics read the cube), while it is on.
    vtkNew<vtkTrivialProducer> m_maskedVolumeSource;
    vtkSmartPointer<vtkImageData> m_maskedVolume;
    /// Set while the copy holds its excluded voxels above the data (MinIP): the
    /// opacity is closed there (applyThresholdToPipeline).
    std::optional<visivo::defmask::Excluded> m_maskedAbove;
    /// Whether the opacity ramp on screen starts from the mask's floor: the ramp
    /// is built again when the volume goes through the mask or leaves it.
    bool m_rampThroughMask{ false };
    QPointer<QCheckBox> m_defaultMaskCheck;
    /// The colour range the volume has is the one the mask or the plain view
    /// started it with (a range typed in the LUT editor is not).
    bool m_volumeRangeIsDefault{ false };
    /// The mask of the view on screen: the session's in Remote, the preview's
    /// in Local; none when that view has no mask.
    const visivo::defmask::Info *activeDefaultMask() const;
    /// Show the switch where the view on screen has a mask.
    void refreshDefaultMaskSwitch();
    /// Draw the local volume through the mask, or from the cube when there is
    /// none, the switch is off or the view is Remote (the copy is released).
    void refreshMaskedVolume();
    /// Whether the Local 3-D view draws through the default mask now.
    bool defaultMaskDrawsLocally() const;
    /// The preview's mask with its grid.
    visivo::defmask::GridMask defaultMaskGrid() const;
    void onDefaultMaskToggled(bool on);
    /// The threshold and colour range the view takes from ``mask`` for the switch
    /// as it stands; a typed one stays.
    void adoptDefaultMaskView(const visivo::defmask::Info &mask);
    /// With the mask on and the threshold not the user's, put the mask's start
    /// back if another default replaced it (after a blend switch, a reload, a
    /// session's answer).
    void reconcileMaskStart();
    /// The mode the view draws in now; the mask of that mode's view is the one
    /// the switch and the local volume follow.
    void setEffectiveRenderMode(RenderMode mode);
    /// Tell the backend's session the switch and the view it shows: when the
    /// stream connects and when the view comes back to Remote.
    void pushDefaultMaskToRemote();
    /// Position of ``value`` on the volume scale over [lo, hi], 0..1, and back.
    double volumeScalePosition(double value, double lo, double hi) const;
    double volumeScaleValue(double position, double lo, double hi) const;
    /// The span the threshold slider and field cover: [lowerBound, upperBound]
    /// in linear (its floor 3 % above the minimum); down to the data's minimum
    /// on another scale, where that floor would cut away orders of magnitude.
    std::pair<float, float> thresholdSpan() const;
    /// Send the volume's colour and opacity functions to a remote view when
    /// the scale is not linear (its own threshold ramp is linear).
    void pushVolumeTransferFunctionsToRemote();

    // Slice
    vtkNew<vtkImageMapToColors> sliceColors;
    vtkNew<vtkLookupTable> lutSlice;
    CuttingPlaneColours m_planeColours;   ///< the 3-D cutting plane's: the channel (#1094)
    vtkNew<vtkTrivialProducer> remoteSliceDisplaySource;
    vtkNew<vtkLegendScaleActorWCS> legendSlice;
    vtkNew<vtkAxisActor2D> sliceOverlayXAxis;
    vtkNew<vtkAxisActor2D> sliceOverlayYAxis;
    vtkNew<vtkTextActor> sliceOverlayXTitleActor;
    vtkNew<vtkTextActor> sliceOverlayYTitleActor;
    vtkNew<vtkLineSource> sliceProbeHorizontalLine;
    vtkNew<vtkLineSource> sliceProbeVerticalLine;
    vtkNew<vtkActor> sliceProbeHorizontalActor;
    vtkNew<vtkActor> sliceProbeVerticalActor;
    vtkNew<vtkActor> sliceCatalogueOverlayActor;
    vtkNew<vtkActor> sliceCatalogueHoverOverlayActor;
    vtkNew<vtkActor> sliceCatalogueSelectionOverlayActor;
    vtkNew<vtkLineSource> sliceRegionTopLine;
    vtkNew<vtkLineSource> sliceRegionBottomLine;
    vtkNew<vtkLineSource> sliceRegionLeftLine;
    vtkNew<vtkLineSource> sliceRegionRightLine;
    // Noise-region preview overlay: separate set of line sources / actors so
    // it doesn't collide visually with an active Box-region drawing (which
    // uses sliceRegion*). Same pixel-coord convention; drawn in amber.
    // Two layers:
    //   * 2D slice  → four line sources outlining the (x,y) rectangle
    //   * 3D volume → vtkCubeSource bounded by (x,y, channels) plus a
    //                  semi-transparent face actor and a wireframe edge
    //                  actor that share the same data.
    vtkNew<vtkLineSource> noisePreviewTopLine;
    vtkNew<vtkLineSource> noisePreviewBottomLine;
    vtkNew<vtkLineSource> noisePreviewLeftLine;
    vtkNew<vtkLineSource> noisePreviewRightLine;
    vtkNew<vtkActor> noisePreviewTopActor;
    vtkNew<vtkActor> noisePreviewBottomActor;
    vtkNew<vtkActor> noisePreviewLeftActor;
    vtkNew<vtkActor> noisePreviewRightActor;
    vtkNew<vtkCubeSource> noisePreviewCubeSource;
    vtkNew<vtkActor>      noisePreviewCubeFaceActor;
    vtkNew<vtkActor>      noisePreviewCubeEdgeActor;
    vtkNew<vtkActor> sliceRegionTopActor;
    vtkNew<vtkActor> sliceRegionBottomActor;
    vtkNew<vtkActor> sliceRegionLeftActor;
    vtkNew<vtkActor> sliceRegionRightActor;
    vtkNew<vtkRegularPolygonSource> sliceRegionCircleSource;
    vtkNew<vtkActor> sliceRegionCircleActor;
    vtkNew<vtkRegularPolygonSource> sliceRegionAnnulusOuterSource;
    vtkNew<vtkRegularPolygonSource> sliceRegionAnnulusInnerSource;
    vtkNew<vtkActor> sliceRegionAnnulusOuterActor;
    vtkNew<vtkActor> sliceRegionAnnulusInnerActor;
    vtkNew<vtkPoints> sliceRegionAnnulusFillPoints;
    vtkNew<vtkCellArray> sliceRegionAnnulusFillCells;
    vtkNew<vtkPolyData> sliceRegionAnnulusFillData;
    vtkNew<vtkActor> sliceRegionAnnulusFillActor;
    vtkNew<vtkPoints> sliceRegionPolygonPoints;
    vtkNew<vtkCellArray> sliceRegionPolygonCells;
    vtkNew<vtkPolyData> sliceRegionPolygonData;
    vtkNew<vtkActor> sliceRegionPolygonActor;
    vtkNew<vtkPolyData> sliceRegionPolygonFillData;
    vtkNew<vtkActor> sliceRegionPolygonFillActor;
    vtkNew<vtkPoints> slicePvPoints;
    vtkNew<vtkCellArray> slicePvCells;
    vtkNew<vtkPolyData> slicePvData;
    vtkNew<vtkActor> slicePvActor;
    vtkNew<vtkPoints> slicePvUpperPoints;
    vtkNew<vtkCellArray> slicePvUpperCells;
    vtkNew<vtkPolyData> slicePvUpperData;
    vtkNew<vtkActor> slicePvUpperActor;
    vtkNew<vtkPoints> slicePvLowerPoints;
    vtkNew<vtkCellArray> slicePvLowerCells;
    vtkNew<vtkPolyData> slicePvLowerData;
    vtkNew<vtkActor> slicePvLowerActor;
    vtkNew<vtkPoints> slicePvHandlePoints;    ///< editable vertices (shown while editing)
    vtkNew<vtkCellArray> slicePvHandleCells;
    vtkNew<vtkPolyData> slicePvHandleData;
    vtkNew<vtkActor> slicePvHandleActor;
    vtkNew<vtkPoints> catalogueHoverOverlayPoints;
    vtkNew<vtkCellArray> catalogueHoverOverlayCells;
    vtkNew<vtkPolyData> catalogueHoverOverlayData;
    vtkNew<vtkPoints> catalogueSelectionOverlayPoints;
    vtkNew<vtkCellArray> catalogueSelectionOverlayCells;
    vtkNew<vtkPolyData> catalogueSelectionOverlayData;
    std::vector<vtkSmartPointer<vtkTextActor>> sliceCatalogueOverlayLabelActors;
    std::vector<vtkSmartPointer<vtkTextActor>> sliceOverlayXTickActors;
    std::vector<vtkSmartPointer<vtkTextActor>> sliceOverlayYTickActors;
    std::array<double, 4> lastSliceOverlayVisibleBounds{ std::numeric_limits<double>::quiet_NaN(),
                                                         std::numeric_limits<double>::quiet_NaN(),
                                                         std::numeric_limits<double>::quiet_NaN(),
                                                         std::numeric_limits<double>::quiet_NaN() };
    std::array<int, 2> lastSliceOverlayViewportSize{ -1, -1 };
    unsigned long lastSliceOverlayCameraMTime{ 0 };   ///< re-run overlay on 2D zoom/pan
    // LRU cache of decoded remote slices (E-04 step 1: RemoteSliceCache owns the
    // cache/LRU/capacity that were three inline members). remoteSliceFetchesInFlight
    // is fetch-orchestration state and deliberately stays on the window.
    static constexpr int remoteSliceCacheCapacity = 8;
    RemoteSliceCache<RemoteCubeSliceResult> remoteSliceCache{ remoteSliceCacheCapacity };
    /// Slice cache key -> the requestId of the fetch already running for it, so
    /// a second ask for the same channel can adopt that fetch instead of being
    /// deduped into a request whose result nothing will accept.
    /// Slice cache key -> the watcher of the fetch already running for it. A
    /// second ask for the same channel PROMOTES that fetch (see
    /// requestRemoteSlice) instead of being deduped into a request whose result
    /// nothing will accept - which is also why the value is the watcher and not
    /// just its id: a prefetch has to stop being a prefetch when adopted.
    QHash<QString, QPointer<QObject>> remoteSliceFetchesInFlight;
    /// The channel currently ON SCREEN (set where a slice is actually applied).
    /// The spin box also shows channels that are still being fetched.
    int m_displayedSliceIndex{ -1 };
    void updateSlice();
    void updateRemoteSliceDragFeedback(int sliceIndex);
    void requestRemoteSlice(int sliceIndex);
    void setSlice2dPlaceholder(const QString &text);  ///< text in the empty 2-D pane ("" hides it)
    void applyRemoteSliceResult(const RemoteCubeSliceResult &result);
    QString remoteSliceCacheKey(int sliceIndex) const
    {
        return this->remoteSliceCacheKey(sliceIndex, m_sliceAxis);
    }
    QString remoteSliceCacheKey(int sliceIndex, visivo::simvol::SliceAxis axis) const;
    void cacheRemoteSliceResult(const RemoteCubeSliceResult &result);
    bool tryApplyCachedRemoteSlice(int sliceIndex);
    void startRemoteSliceFetch(int sliceIndex, bool isPrefetch, int requestId = 0);
    void prefetchNeighborRemoteSlices(int sliceIndex);

    // Issue #381: a wide channel is shown every few pixels (SliceDetailPlan.h). Zoomed in, the
    // part on screen is asked again at a finer stride and drawn over it, through the same colour
    // table, as the top layer of the slice's image stack. Only pixels on screen: the channel
    // under it stays what statistics, regions and the probe read.
    vtkNew<vtkImageMapToColors> m_sliceDetailColors;
    vtkNew<vtkImageSlice> m_sliceDetailActor;
    QTimer m_sliceDetailTimer;
    /// The channel on screen as the backend sampled it: plane size and stride.
    std::array<int, 3> m_displayedSliceGrid{ 0, 0, 1 };
    /// The axis the plane on screen was cut along: m_sliceAxis moves at once when the axis is
    /// changed, the plane on screen only when the new one arrives.
    visivo::simvol::SliceAxis m_displayedSliceAxis{ visivo::simvol::SliceAxis::Z };
    /// The frame of the slice framed last (full width, height, axis): a new channel of the
    /// same cube keeps the user's zoom (ViewportRefitGate::newFrameNeedsFit).
    std::array<int, 3> m_sliceFramedGrid{ -1, -1, -1 };
    /// The detail drawn (or being fetched): dataset, channel and window.
    struct SliceDetailState
    {
        QString datasetId;
        int index{ -1 };
        visivo::SliceDetailWindow window;
    };
    std::optional<SliceDetailState> m_sliceDetailShown;
    std::optional<SliceDetailState> m_sliceDetailPending;
    int m_sliceDetailSeq{ 0 };
    /// Set while a channel movie is captured: a detail landing mid-movie would
    /// change the resolution between frames.
    bool m_sliceDetailSuspended{ false };
    /// The plane pixel of sample (i, j) of a 2-D image, and the sample of a
    /// plane pixel (false off the image). The slice's samples sit on the plane
    /// every stride pixels (issue #381); any other image is indexed as it is.
    std::array<int, 2> probePixelOfSample(vtkImageData *image, int i, int j) const;
    bool probeSampleOfPixel(vtkImageData *image, int x, int y, int &i, int &j) const;
    void scheduleSliceDetail();
    void refreshSliceDetail();
    void hideSliceDetail();

    // The probe's value on a strided channel (issue #381): a pixel between the samples is read
    // from the detail when it holds it, else asked of the backend as a one-pixel region. The
    // readout shows "…" meanwhile, never the neighbouring sample's value.
    struct ExactProbe
    {
        enum State { NotNeeded, Loading, Ready, Failed } state{ NotNeeded };
        float value{ 0.f };
    };
    struct ExactProbeValue
    {
        QString datasetId;
        std::array<int, 3> voxel{ 0, 0, 0 };
        bool valid{ false };
        float value{ 0.f };
    };
    std::optional<ExactProbeValue> m_probeExact;
    std::optional<ExactProbeValue> m_probeExactPending;
    QTimer m_probeExactTimer;
    int m_probeExactSeq{ 0 };
    void updateSliceStatsCaption();   ///< "sampled every N px" beside a strided channel's stats
    ExactProbe exactSliceProbeValue(vtkImageData *image);
    void fetchExactProbeValue();

    // Contours of the 2-D slice (also the simulation slices) and of the 2-D maps in
    // the panes (issues #519, #681): ContourLayers, styled by the same
    // ContourSettingsPanel as the image viewer's, in the same ContourToolBlock
    // ("Contours of" box + panel). Show Contours is a Tools entry; the block is
    // mounted in the Inspector's Parameters tab while it is on.
    int level;
    /// The slice's own set: always built on the slice pipeline, drawn once started.
    std::unique_ptr<ContourLayer> m_contourLayer;
    bool m_sliceContoursStarted{ false };
    QPointer<QAction> m_actContours;
    QPointer<QAction> m_actExportContours;   ///< Tools ▸ Export Contour Lines…
    QPointer<ContourToolBlock> m_contourBlock;
    QPointer<ContourSettingsPanel> m_contourPanel;   ///< m_contourBlock's panel
    /// The set of one 2-D map: drawn on the pane that shows it and, when the map
    /// is on the slice's own pixel grid, on the slice as well (the same settings).
    struct ProductContourSet {
        QString productId;
        std::shared_ptr<ContourLayer> layer;        ///< on the pane
        std::shared_ptr<ContourLayer> sliceLayer;   ///< on the slice, or null
        vtkSmartPointer<vtkImageData> data;         ///< what the layers draw
        QString note;                               ///< why the levels are what they are
    };
    QVector<ProductContourSet> m_productContours;
    /// The sets that Show Contours hid when it was turned off ("" is the slice's),
    /// to show again when it is turned on.
    QStringList m_contourSetsHiddenByTool;
    /// Every contour layer of the slice and the panes brought up to date now, before a
    /// movie frame is read (ContourLayer::finish).
    void finishContours();
    /// Make the slice's layer on the slice pipeline (vtkWindowCube_Contours.cpp).
    void setupContours(vtkRenderer *renderer);
    /// Make the Tools entry and the Parameters block.
    void setupContourTool();
    /// Show Contours turned on or off.
    void setContoursToolOn(bool on);
    /// The entry was toggled: a press while it is on but the source in use has no
    /// set shown starts that source's set instead of turning the tool off.
    void onContoursActionToggled(bool on);
    bool m_contoursActionGuard{ false };   ///< the entry is being put back by the handler
    bool m_contoursOnBeforeGate{ false };  ///< the view gate switched the tool off while it was on
    bool m_contoursGateUnarm{ false };     ///< the view gate is unchecking the entry (not a press)
    /// How many contour sets exist (the slice's, the maps', the added maps', the PV
    /// diagram's), drawn or hidden.
    int contourSetCount() const;
    /// Whether Export Contour Lines… has lines to write: the tool is on and the set in the
    /// "Contours of" box is drawn.
    bool contoursToExport();
    /// After a set was deleted or its map removed: when no set is left and the box is not on
    /// another source being set up, the tool goes off with its block (queued, the caller may be
    /// walking the sets; ContourSets.h has the rule). The image window does the same
    /// (releaseContourToolIfIdle).
    void releaseContoursToolIfIdle(visivo::contours::Target::Kind removedKind,
                                   const QString &removedId);
    /// The source Show Contours works on: the map of the active pane (or the PV
    /// diagram), else the slice when it is on screen, else the first map a pane shows.
    struct ContourSource
    {
        QString product;
        bool slice{ false };
        bool pv{ false };   ///< a PV diagram's own set (pvId says which)
        QString pvId;
        bool any() const { return slice || pv || !product.isEmpty(); }
    };
    ContourSource activeContourSource() const;
    bool contourSourceShown(const ContourSource &source) const;
    void startContourSource(const ContourSource &source);
    const visivo::contours::Target *editedContourTarget() const;
    ContourLayer *editedContourLayer();
    ProductContourSet *productContourSet(const QString &productId);
    vtkImageData *contourDataOf(const ContourLayer *layer) const;
    /// A change in the panel: apply it to the edited set and say why nothing is drawn.
    void onContourPanelChanged();
    /// Hand @p s to the copies of an added map's set when @p layer is that set.
    void applyAddedMapSettings(const ContourLayer *layer, const visivo::contours::Settings &s);
    /// Put the noise (1.4826 x MAD of the pixels) of the edited set in the sigma field.
    void estimateContourNoise();
    /// Save the contours of the edited set as a ds9 file or a table of vertices.
    void exportContours();
    /// Tell the slice's layer the world size of a cube pixel and its size on the
    /// sky, which the smoothing is converted with.
    void applyContourPixelScale();
    /// Start (or show again) the contours of the slice / of a map, with the usual levels.
    void startSliceContours();
    void startProductContours(const QString &productId);
    void startPvContours(const QString &productId);
    /// Remove the PV diagram's set: the lines come off the diagram, which is drawn
    /// again, and the set's engine, image and cached lines are freed.
    void dropPvContourSet(const QString &productId);
    /// The visible pane that holds the PV diagram, or -1; whether it is the one
    /// being worked in. The diagram's set lives in PvDiagramWidget.
    int pvPaneSlot(const QString &productId) const;
    /// The PV whose diagram owns this contour layer, or null.
    PvDiagramWidget *pvOwningContourLayer(const ContourLayer *layer) const;
    int pvPaneSlot() const { return pvPaneSlot(m_pvProductId); }
    bool pvPaneActive() const;
    /// What the "Contours of" box lists and where it stands; @p standOnSlice or
    /// @p standOnProduct move it.
    void refreshContourTargets(bool standOnSlice = false,
                               const QString &standOnProduct = QString());
    void showEditedContourSet();
    void setEditedContoursShown(bool on);
    void deleteEditedContourSet();
    /// Put every map's set on the pane that shows it (or take it off when none
    /// does), follow a map whose pixels were replaced, and keep the copies on the
    /// slice for the maps on its grid.
    void syncProductContours();
    /// Remove the set at @p index of m_productContours with every placed copy of it
    /// (on its pane and on the slice) and draw those views again.
    void dropProductContourSet(int index);
    /// The visible pane that shows map @p productId, or -1.
    int contourPaneSlot(const QString &productId) const;
    /// The map of the active pane, when it is one a set can be started from.
    QString activeContourProduct() const;
    void renderContourViews(const QString &productId = QString());
    /// Point the contour levels at the data once the backend reports the cube's
    /// real range. Until this runs the levels are the 0..1 placeholder set in the
    /// constructor, which for any real radio cube lies entirely outside the data
    /// - Show Contours then toggles an empty actor and looks broken.
    void refreshContourBoundsFromData();
    bool m_contourBoundsInitialised{ false };
    bool m_contourBoundsTyped{ false };   ///< the levels' bounds were typed (not the data's)

    // 2-D maps from other files in Session Data (issue #584,
    // vtkWindowCube_ExternalMap.cpp). The backend reprojects each onto the
    // cube's sky grid, so it is a product like a moment map (regions and PV
    // paths drawn on it are the cube's), and its contours are a source of the
    // Contours tool (Target::Kind::AddedMap): drawn on the pane that shows the
    // map, on the other maps' panes and on the slice.
    struct ExternalMap
    {
        visivo::externalmap::Record record;
        vtkSmartPointer<vtkImageData> image;     ///< the cube's width x height, NaN off the file's sky
        QString unit;                            ///< BUNIT, for the first levels
        int colourIndex{ 0 };                    ///< which of a few colours its lines start in
        /// The set: its levels and colours (the views draw copies of it) and the
        /// lines to export, built on image. Null until the contours are first
        /// started, and again after Delete.
        std::shared_ptr<ContourLayer> layer;
        QString styleNote;                       ///< why the levels are not sigma ones, when so
        bool contoursOn{ false };
        /// One layer per view the contours are drawn in (-1 the slice, 0..3 the
        /// panes) with the map-to-world transform it was last given.
        struct Placed
        {
            std::shared_ptr<ContourLayer> layer;
            visivo::externalmap::Affine affine;
        };
        std::map<int, Placed> placed;
    };
    QHash<QString, ExternalMap> m_externalMaps;
    QAction *m_actAddExternalMap{ nullptr };
    /// The Data menu of the window with Add 2-D Map to Session.
    void setupExternalMapActions();
    /// Pick FITS images on the backend and add each (Data > Add 2-D Map to Session...).
    void addExternalMapsFromPicker();
    /// Reproject one file onto the cube's grid on the backend and add it.
    void addExternalMap(const QString &path);
    void registerExternalMap(const visivo::externalmap::Record &record, vtkImageData *image,
                             const QString &unit, const QString &note, double coverage,
                             const QString &blankNote = QString());
    /// The added map of product @p productId, or null.
    ExternalMap *externalMap(const QString &productId);
    /// The map's set of contours (Contours tool): start it with the usual
    /// levels, show or hide it, or delete it. Each draws what it changed.
    void startExternalMapContours(const QString &productId);
    void setExternalMapContoursShown(const QString &productId, bool on);
    void deleteExternalMapContours(const QString &productId);
    /// Remove the map's set with every placed copy of it (own pane, other panes,
    /// slice) and draw those views again; the map stays.
    void dropAddedMapContourSet(const QString &productId);
    /// Put the layers where the panes are now: after a pane changes what it shows.
    void refreshExternalContours(bool renderNow = false);
    /// Forget a map that left the session (its contours go with it).
    void dropExternalMap(const QString &productId);

    // Moment
    vtkNew<vtkTrivialProducer> momentDisplaySource;
    vtkNew<vtkImageMapToColors> momentColors;
    vtkNew<vtkLookupTable> lutMoment;
    vtkNew<vtkLegendScaleActorWCS> legendMoment;
    vtkNew<vtkAxisActor2D> momentOverlayXAxis;
    vtkNew<vtkAxisActor2D> momentOverlayYAxis;
    vtkNew<vtkTextActor> momentOverlayXTitleActor;
    vtkNew<vtkTextActor> momentOverlayYTitleActor;
    vtkNew<vtkLineSource> momentProbeHorizontalLine;
    vtkNew<vtkLineSource> momentProbeVerticalLine;
    vtkNew<vtkActor> momentProbeHorizontalActor;
    vtkNew<vtkActor> momentProbeVerticalActor;
    vtkNew<vtkActor> momentCatalogueOverlayActor;
    vtkNew<vtkActor> momentCatalogueHoverOverlayActor;
    vtkNew<vtkActor> momentCatalogueSelectionOverlayActor;
    vtkNew<vtkLineSource> momentRegionTopLine;
    vtkNew<vtkLineSource> momentRegionBottomLine;
    vtkNew<vtkLineSource> momentRegionLeftLine;
    vtkNew<vtkLineSource> momentRegionRightLine;
    vtkNew<vtkActor> momentRegionTopActor;
    vtkNew<vtkActor> momentRegionBottomActor;
    vtkNew<vtkActor> momentRegionLeftActor;
    vtkNew<vtkActor> momentRegionRightActor;
    vtkNew<vtkRegularPolygonSource> momentRegionCircleSource;
    vtkNew<vtkActor> momentRegionCircleActor;
    vtkNew<vtkRegularPolygonSource> momentRegionAnnulusOuterSource;
    vtkNew<vtkRegularPolygonSource> momentRegionAnnulusInnerSource;
    vtkNew<vtkActor> momentRegionAnnulusOuterActor;
    vtkNew<vtkActor> momentRegionAnnulusInnerActor;
    vtkNew<vtkPoints> momentRegionAnnulusFillPoints;
    vtkNew<vtkCellArray> momentRegionAnnulusFillCells;
    vtkNew<vtkPolyData> momentRegionAnnulusFillData;
    vtkNew<vtkActor> momentRegionAnnulusFillActor;
    vtkNew<vtkPoints> momentRegionPolygonPoints;
    vtkNew<vtkCellArray> momentRegionPolygonCells;
    vtkNew<vtkPolyData> momentRegionPolygonData;
    vtkNew<vtkActor> momentRegionPolygonActor;
    vtkNew<vtkPolyData> momentRegionPolygonFillData;
    vtkNew<vtkActor> momentRegionPolygonFillActor;
    vtkNew<vtkPoints> momentPvPoints;
    vtkNew<vtkCellArray> momentPvCells;
    vtkNew<vtkPolyData> momentPvData;
    vtkNew<vtkActor> momentPvActor;
    vtkNew<vtkPoints> momentPvUpperPoints;
    vtkNew<vtkCellArray> momentPvUpperCells;
    vtkNew<vtkPolyData> momentPvUpperData;
    vtkNew<vtkActor> momentPvUpperActor;
    vtkNew<vtkPoints> momentPvLowerPoints;
    vtkNew<vtkCellArray> momentPvLowerCells;
    vtkNew<vtkPolyData> momentPvLowerData;
    vtkNew<vtkActor> momentPvLowerActor;
    vtkNew<vtkPoints> catalogueOverlayPoints;
    vtkNew<vtkCellArray> catalogueOverlayCells;
    vtkNew<vtkPolyData> catalogueOverlayData;
    std::vector<vtkSmartPointer<vtkTextActor>> momentCatalogueOverlayLabelActors;
    std::vector<vtkSmartPointer<vtkTextActor>> momentOverlayXTickActors;
    std::vector<vtkSmartPointer<vtkTextActor>> momentOverlayYTickActors;
    std::array<double, 4> lastMomentOverlayVisibleBounds{ std::numeric_limits<double>::quiet_NaN(),
                                                          std::numeric_limits<double>::quiet_NaN(),
                                                          std::numeric_limits<double>::quiet_NaN(),
                                                          std::numeric_limits<double>::quiet_NaN() };
    std::array<int, 2> lastMomentOverlayViewportSize{ -1, -1 };
    unsigned long lastMomentOverlayCameraMTime{ 0 };   ///< re-run overlay on 2D zoom/pan
    bool showWcsAxes{ true };

    LutColourBar *m_sliceBar{ nullptr };    ///< 2D slice colour bar (right gutter, #682)
    /// How much denser than the screen the slice is being drawn, for a movie frame (dprFor).
    double m_sliceExportScale{ 1.0 };
    LutColourBar *m_momentBar{ nullptr };   ///< moment-map colour bar (right gutter)
    std::array<int, 2> m_slice2dFitSize{ -1, -1 };
    std::array<int, 2> m_moment2dFitSize{ -1, -1 };
    double m_slice2dFitRight{ -1. };    ///< gutter.right the slice was last fit for (§3.0b)
    double m_moment2dFitRight{ -1. };
    double m_slice2dFitBottom{ -1. };   ///< gutter.bottom of that fit (the channel bar's room)
    double m_moment2dFitBottom{ -1. };
    /// left and top of those fits: the gutter's whole shape, to read the zoom back against it
    double m_slice2dFitLeft{ -1. }, m_slice2dFitTop{ -1. };
    double m_moment2dFitLeft{ -1. }, m_moment2dFitTop{ -1. };
    /// The camera of each view's last fit: a resize refits only a view still there (#1085).
    CubeGeom::FittedView m_slice2dFitted;
    CubeGeom::FittedView m_moment2dFitted;
    /// What each 2-D view's axes draw beyond the picture, measured from the text actors as the
    /// overlay placed them (device px; bottom 0 until measured): the plot block is centred on it
    /// (#846).
    visivo::AxisReach m_slice2dReach;
    visivo::AxisReach m_moment2dReach;
    QString m_brightnessUnit;   ///< BUNIT as read on screen (prettyUnit; may be empty)
    QString m_intensityUnitNote;   ///< how the unit was inferred without BUNIT, or empty
    QString m_intensityUnitSource; ///< "header", "user", "inferred", "none", or empty (older backend)
    QString m_beamSource;          ///< "header", "user", "none", or empty (older backend)
    QPointer<QLabel> m_unitValueLabel;
    QPointer<DatasetBeamControl> m_beamControl;
    QPointer<DatasetUnitControl> m_unitControl;
    void refreshUnitAndBeamRows();

    // ── Simulation volumes (issue #524; vtkWindowCube_Simulation.cpp) ────────
    bool m_simulationVolume{ false };
    visivo::simvol::SliceAxis m_sliceAxis{ visivo::simvol::SliceAxis::Z };
    visivo::units::PhysicalUnits m_physicalUnits;
    bool m_showPhysical{ true };
    QString m_codeBunit;   ///< the header's own unit, shown when physical units are off
    QPointer<QComboBox> m_sliceAxisCombo;
    QPointer<QLineEdit> m_sliceCoordEdit;
    QPointer<PhysicalUnitsControl> m_unitsControl;
    /// View > Units (simulation volumes): the same two controls as the
    /// Inspector's units row, where a user looks first.
    QPointer<QMenu> m_menuUnits;

    // ── The brightness unit shown (issue #582; vtkWindowCube_DisplayUnits.cpp) ──
    /// The choice, its UNITS row and View menu, and the file's memory of it: the
    /// control the image window uses too. Made on first use (a simulation volume has none).
    QPointer<BrightnessUnitControl> m_brightness;
    BrightnessUnitControl *brightnessControl();
    void addBrightnessDisplaySection(QVBoxLayout *rootLay);
    /// The unit shown, as offered; empty: the file's own.
    QString brightnessChoice() const;
    /// Rescale what the user fixed (colour range, contours, threshold) by
    /// @p factor and read the data again in the unit now shown.
    void reloadForBrightnessUnit(double factor);
    /// The BUNIT spelling of the unit shown, empty for the file's own: what a
    /// product or an export is asked to come out in.
    QString brightnessDisplayUnit() const;
    /// The noise estimate (shown in the display unit) in the file's own unit: the
    /// Kinematic Lasso and the fit work on the file's values.
    double noiseSigmaInFileUnits() const
    {
        return m_noiseSigma / BackendClient::displayValueScale(this->remoteDatasetId);
    }
    QPointer<QAction> m_actPhysicalUnits;
    QPointer<QAction> m_actSetUnits;
    QPointer<QLabel> m_simTimeLabel;
    /// Three axes named X, Y and Z: a simulation's grid, not a spectral cube.
    bool detectSimulationVolume() const;
    /// The cube axes the slice plane shows horizontally and vertically.
    std::array<int, 2> slicePlaneAxes() const;
    bool sliceAlongZ() const { return m_sliceAxis == visivo::simvol::SliceAxis::Z; }
    /// The unit each of the grid's three axes is shown in, as the spectral
    /// axis has its table (m_spectralAxis, issue #496): the backend's "x", "y"
    /// and "z" columns while physical units are on. Every coordinate reader
    /// goes through remoteVoxelToWcs and axisUnitLabel, which read it; a
    /// spectral cube keeps the file's own axes.
    struct AxisUnitsChoice
    {
        std::array<double, 3> factor{ 1.0, 1.0, 1.0 };   ///< file coordinate -> shown
        std::array<QString, 3> unit;                      ///< empty: the file's own CUNIT
    };
    AxisUnitsChoice m_axisUnits;
    /// Rebuild the table from the units and the display switch.
    void refreshAxisUnits();
    QString axisUnitLabel(int cubeAxis) const;
    /// "x = 0.15 pc": the coordinate of plane @p index along the slice axis.
    QString sliceCoordinateText(int index) const;
    /// The bar, the sidebar slider, the Inspector rows and the overlays as the
    /// slice axis and the units now say.
    void syncSliceAxisUi();
    void refreshSimulationRows();
    /// The display controls of a simulation volume, as sections of the LEFT dock
    /// (issue #684): SLICE (axis, position), UNITS (physical, time), then FIELDS
    /// and AMR MESH below. They change how the data looks, so they sit with the
    /// other display adjustments, not in the Inspector.
    void addSimulationDisplaySections(QVBoxLayout *rootLay);
    /// Ask the backend again for everything shown in the units now in force
    /// (preview, slices): the values the data routes return change with them.
    void reloadForDisplayUnits();
    /// What the 3-D view holds in the units shown before the switch (its threshold,
    /// the span it is drawn over, the Min..Max of the colour bar) becomes the same
    /// values in the new ones, so the bar and the threshold follow the switch at
    /// once instead of waiting for the new preview. The same for a view drawn on
    /// the backend: its session keeps the file's unit, the window converts.
    void rescaleVolumeForDisplayUnits(double oldScale, double newScale);
    /// One factor over every number the 3-D colour state holds (the slider's
    /// bounds, the data's and the session's range, the default range, the line
    /// masks, the colour table, the threshold field), whichever unit switch
    /// (a simulation's physical units, a radio brightness unit) asks for it.
    void rescaleVolumeColourState(double factor);
    /// What the window shows per unit of the file's own values: the dataset's
    /// display scale. A render session works in the file's unit (its levels and
    /// the values sent to it cross here, see visivo::scaled and toSessionUnits).
    double sessionValueScale() const;
    /// The launch of the preview fetch, as the constructor starts it.
    void startRemotePreviewLoad();
    /// The same cube again in the unit now shown (preview and statistics), as both
    /// unit switches ask it: brightness and a simulation's physical units.
    void reloadInShownUnit();

    // ── A cube made from an AMR output (issue #550; vtkWindowCube_Amr.cpp) ──
    // Told by its AMR* header cards. Such a cube can draw the cells of the mesh
    // its slice cuts, coloured by refinement level, and refine a box of itself:
    // the same output resampled over that box at the finest level it holds.
    std::optional<visivo::amrview::Provenance> m_amr;
    AmrBlockOverlay m_amrBlocks;
    bool m_amrBlocksOn{ false };
    QTimer m_amrBlocksTimer;
    int m_amrBlocksSeq{ 0 };
    QPointer<QWidget> m_amrHost;       ///< the AMR MESH rows, shown for an AMR cube
    QPointer<QWidget> m_amrSection;    ///< the whole AMR MESH section of the left dock
    QPointer<QLabel> m_amrStatus;
    QPointer<QCheckBox> m_amrBlocksCheck;
    QPointer<QAction> m_actRefineAmr;
    QPointer<QDialog> m_refineAmrDialog;
    bool m_refineAmrBusy{ false };
    ToolRun *m_refineAmrRun{ nullptr };   ///< the resample, shown in the Refine dialog
    /// Read the header once the window is up and, for an AMR cube, switch the
    /// AMR tools on.
    void detectAmrCube();
    void addAmrDisplaySection(QVBoxLayout *rootLay);
    /// Show the AMR rows of the Inspector with what the header said.
    void showAmrTools();
    void setAmrBlocksShown(bool shown);
    /// Ask the backend for the cells the displayed slice cuts (after a pause, so
    /// a scrub is one request) and draw them.
    void scheduleAmrBlocks();
    void fetchAmrBlocks();
    /// The cube's own axes, for the conversions between voxels and coordinates.
    /// The cube's three axes in the mesh's coordinates; nullopt when one has no
    /// world coordinates (voxel numbers would be sent as positions).
    std::optional<std::array<visivo::amrview::AxisScale, 3>> amrAxes() const;
    /// Refine this box: the dialog (vtkWindowCube.cpp, next to the other box tools).
    void refineAmrBox();
    /// Plan, confirm and run the refinement of @p box (voxels, inclusive).
    void runAmrRefine(const std::array<int, 6> &box, QWidget *owner,
                      const std::function<void(bool)> &setBusy);

    // ── A run's outputs as a timeline (issue #586; vtkWindowCube_Timeline.cpp) ──
    // The particle window's snapshot timeline is the model (SnapshotTimelineSteps.h
    // for what a step may land on, SnapshotTimelineCard for the controls). A
    // step opens the next output on the backend, then the host makes a window of
    // it that takes this one's view and closes this one: every pipeline of this
    // window (planes, preview, regions, products, remote session) belongs to its
    // dataset, so a new output is a new window, as it is in the particle window.
    struct SeriesCarry
    {
        visivo::volseries::View view;
        /// The contours, when this window has any: shown, and their settings.
        bool contoursShown{ false };
        std::optional<visivo::contours::Settings> contours;
        bool contourBoundsTyped{ false };   ///< the user's levels; else the data's
        /// The levels of the multi-level isosurface (empty: one at the threshold).
        QVector<visivo::isolevels::Level> isoLevels;
        /// The panes and docks the window had (applied whatever the grid).
        PaneLayoutState layout;
    };
    // The replacement window waits behind the one it replaces until it is drawn.
    QPointer<QWidget> m_seriesReplaced;
    visivo::windowswap::Look m_seriesReplacedLook;
    bool m_seriesRevealPending{ false };
    bool m_seriesYielding{ false };   ///< being closed by its replacement's reveal, not by the user
    bool m_seriesRevealScheduled{ false };   ///< ready; being painted before it is shown
    bool m_seriesViewKept{ false };          ///< the view of the old window was taken over
    bool m_seriesPlaneDrawn{ false };
    QElapsedTimer m_seriesRevealWait;
    /// The control the keyboard was in when a step began (the card's buttons
    /// are disabled while the next output opens, and the focus moves off them):
    /// 0 none, 1 slider, 2 Previous, 3 Play, 4 Next.
    int m_seriesFocusKind{ 0 };
    /// Shows this window in place of the one it replaces, once.
    void revealSeriesWindow();
    void checkSeriesReveal();
    /// The threshold the user chose in an earlier output, which a window may
    /// have had to clamp into its own range (visivo::volseries::thresholdToCarry).
    std::optional<double> m_carriedThreshold;
    /// The ray-traced light's settings carried from the output before, put in
    /// its panel when the panel is made.
    QJsonObject m_rtPendingState;
    void applySeriesSwitches(const visivo::volseries::Switches &switches);
    void captureSeriesSwitches(visivo::volseries::Switches &switches) const;
    visivo::volseries::Series m_series;
    QVector<bool> m_seriesAvailable;       ///< false: an output that did not open
    QFutureWatcher<visivo::volseries::Series> m_seriesWatcher;
    bool m_seriesAsked{ false };
    bool m_seriesSwitching{ false };       ///< a step is opening its output
    bool m_seriesPlaying{ false };
    int m_seriesLastDelta{ 1 };
    SeriesOpened m_seriesStep;             ///< what the step opened (seriesStep())
    QPointer<QFrame> m_seriesCard;
    QPointer<visivo::dock::CollapsibleSection> m_seriesSection;   ///< the left dock's TIME SERIES
    QPointer<QLabel> m_seriesSummary;
    QPointer<QSlider> m_seriesSlider;
    QPointer<QPushButton> m_seriesPrevious;
    QPointer<QPushButton> m_seriesNext;
    QPointer<QPushButton> m_seriesPlay;
    QPointer<QTimer> m_seriesTimer;
    /// The output read ahead: opened on the backend while this one is looked at.
    /// Opened in the background by openSeriesInBackground(): a result that
    /// lands after this window is gone is closed on the backend by it.
    bool m_seriesAheadRunning{ false };
    int m_seriesAheadIndex{ -1 };          ///< the output being (or done being) read
    std::optional<SeriesOpened> m_seriesAhead;
    /// The dataset id of m_seriesAhead, shared with the lambda that closes it
    /// on the backend when the window is destroyed unused (empty: none).
    std::shared_ptr<QString> m_seriesHeldAhead{ std::make_shared<QString>() };
    int m_seriesWanted{ -1 };              ///< a step waiting for the read-ahead
    // The view this window took over, applied as what it needs exists.
    SeriesCarry m_seriesCarry;
    bool m_seriesCarryPending{ false };    ///< a carry is being applied
    bool m_seriesCameraPending{ false };   ///< the slice camera waits for the plane
    bool m_seriesVolumePending{ false };   ///< the volume's look waits for the preview
    qint64 m_seriesCarryDeadlineMs{ 0 };   ///< a carry still pending then is given up
    /// The TIME SERIES section of the left dock (a simulation volume): next to UNITS.
    void addSeriesDisplaySection(QVBoxLayout *rootLay);
    void startSeriesTimeline();
    void updateSeriesTimelineUi();
    void stepSeries(int delta);
    void switchSeriesIndex(int requested);
    void toggleSeriesPlayback();
    void stopSeriesPlayback();
    QString seriesBusyReason() const;
    void startSeriesAhead();
    void finishSeriesStep(const SeriesOpened &step);
    void failSeriesStep(const QString &why);
    SeriesCarry captureSeriesView() const;
    /// The 3-D camera of this window relative to its data (hasCamera false: none).
    void captureCamera3d(visivo::volseries::View &v) const;
    void applySeriesCarry();
    void applySeriesSliceLook(const visivo::volseries::View &view);
    void applySeriesFields(const visivo::volseries::View &view);
    void applySeriesContours();
    void applySeriesVolumeLook();
    void applySeriesCamera3d(const visivo::volseries::View &view, bool render = true);
    void applyVolumeColourRange(double lo, double hi);
    void goToSlicePlane(int index);
    /// Called where the window reaches the point a part of the carry waits for.
    enum class SeriesStage { Plane, Preview };
    void advanceSeriesCarry(SeriesStage stage, int planeIndex = -1);

    // ── A movie over the run's outputs (issue #826; vtkWindowCube_SeriesMovie.cpp) ──
    // The third mode of Export Movie. One MovieExporter frame per output; the window
    // steps through them with the timeline above, which makes a new window of each
    // output, so the movie's state is not this window's but the run's (shared by the
    // windows in turn, SeriesMovieRun in vtkWindowCube_SeriesMovie.h): the next window
    // takes it over (adoptSeriesMovie), and the exporter, its progress window and the
    // frozen view go with it.
    struct SeriesMovieRun;
    std::shared_ptr<SeriesMovieRun> m_seriesMovie;
    /// The run whose close is being carried out, held by every window of it until they are
    /// closed: stopping the run lets go of m_seriesMovie and the tail, and a step still in
    /// flight must find that the movie is closing.
    std::shared_ptr<SeriesMovieRun> m_seriesClosingRun;
    /// This window's step was taken by the movie: its closing is a hand-over, not an end.
    bool m_seriesMovieHandedOver{ false };
    /// The run after it is over, while its movie still encodes: this window starts no other
    /// movie meanwhile, and the end of the encoding is told to the window the user is in.
    std::shared_ptr<SeriesMovieRun> m_seriesMovieTail;
    /// Set while the movie itself asks for a step (a click on the card is refused meanwhile).
    bool m_seriesMovieStepAllowed{ false };
    /// Starts the movie over @p options (the dialog's); false, with a reason, when it
    /// cannot (the exporter refuses, the view to record is not there).
    bool startSeriesMovie(const visivo::seriesmovie::Options &options, QString *why);
    /// The view a step carries to the next window: the movie's own (frozen, with its
    /// range policy, or the one before it when the movie is going back) while a movie
    /// runs, else the window's as it is.
    SeriesCarry seriesCarryForStep() const;
    /// How the variables look in the panes, as a step hands them on (the movie's while it runs).
    visivo::panevars::Looks seriesLooksForStep() const;
    /// The window replacing @p old takes the movie over.
    void adoptSeriesMovie(vtkWindowCube *old);
    /// Whether this output is loaded and drawn, for the movie's frame.
    bool seriesMovieReady() const;
    /// The picture of this output for the movie, null (with @p error) when it cannot be had.
    QImage seriesMovieFrame(const visivo::seriesmovie::Options &options, QString *error);
    /// Asks the timeline for output @p target on the movie's behalf; true when the step began.
    bool seriesMovieStep(int target);
    /// Why what the movie would record (pane @p pane, or all) cannot be recorded now (not on
    /// screen, the ray-traced light); empty when it can.
    QString seriesMovieSourceProblem(int pane) const;
    /// The panes on screen a movie of the run can record, as (slot, title).
    QList<QPair<int, QString>> seriesMoviePanes() const;
    /// Whether a movie of the run is over but still being encoded.
    bool seriesMovieEncoding() const;
    /// What pane @p slot shows, as seriesmovie::paneKey says it (empty: not a pane to follow).
    QString seriesMoviePaneKey(int slot) const;
    /// What every pane on screen shows ("slot:key"), and whether the movie can follow all of
    /// them (a product of the session in one makes "all panes" a different picture in the next
    /// output's window).
    QStringList seriesMovieScreenKeys(bool *allSupported) const;
    /// Whether the variables of the panes that are recorded are read and drawn on the plane
    /// on screen; the reason when one could not be read.
    bool seriesMovieVariablesDrawn(int pane, QString *error) const;
    /// Whether the 3-D view is the server's picture (so a frame is the stream's, not drawn here).
    bool seriesMovieStreamed() const;
    /// Stops a movie of the run's outputs that this window carries (it is closing).
    void cancelSeriesMovie();
    /// The user closes a window of a movie that is still alive: the run is stopped and the
    /// close is held until nothing of it is left going; then every window of the run is
    /// closed together. True when this close must be ignored for now.
    bool holdCloseForSeriesMovie();
    /// Whether the movie this window belongs to is being closed (no step, no window shown).
    bool seriesMovieClosing() const;
    /// Puts this window in front of the application's others, now and again over the next
    /// moments, while the application is the one the user is in: when a window or dialog
    /// closes, macOS makes the Data Hub the key window and raises it over the cube.
    void keepInFront();
    /// Whether a movie of the run's outputs is being recorded, in this or in an earlier window.
    bool seriesMovieRunning() const;
    /// The progress window every movie mode shows (vtkWindowCube_Movie.cpp).
    QProgressDialog *makeMovieProgress(visivo::MovieExporter *exporter);

    // ── Several fields of one run in one view (issue #525; vtkWindowCube_Fields.cpp) ──
    // The window's own field keeps its look where it always was (the slice's
    // lookup table, the volume's transfer functions); each field added has a
    // SimField. The 2-D slice combines them in one picture (layered, additive,
    // split or mirrored about an axis) and the 3-D box draws them in ONE ray
    // cast, each with its own colours and opacity, one colour bar per field.
    std::vector<std::unique_ptr<SimField>> m_fields;   ///< the fields added
    std::unique_ptr<SimFieldViews> m_fieldViews;
    visivo::fields::Layout m_fieldLayout{ visivo::fields::Layout::Layered };
    std::optional<double> m_fieldSeam;   ///< typed seam / axis, in the units shown
    bool m_mainFieldShown{ true };
    double m_mainFieldOpacity{ 1.0 };
    bool m_mainFieldBarShown{ true };   ///< this window's own field's colour bar on the slice
                                        ///< (the native one while no composite is drawn)
    /// View > Colour Bars: every colour bar on the 2-D slice (and the moment map)
    /// at once; each field's own tick box in the Inspector works under it.
    bool m_colourBarsShown{ true };
    QPointer<QAction> m_actColourBars;
    QPointer<QWidget> m_fieldsHost;          ///< the list in the left dock, rebuilt as fields change
    QPointer<QWidget> m_fieldsSection;       ///< its section: shown with the list
    QPointer<visivo::fields::FieldCardModel> m_fieldCardModel;   ///< the cards, as the list shows them
    /// The cards: this window's own variable, then each added field (#825); of the active pane
    /// when it shows another variable of the run, else of the window's own view.
    QList<visivo::fields::FieldCard> fieldCards() const;
    /// The cards' colour map, stretch, weight and tick follow the fields (no new list).
    void refreshFieldCards();

    // ── Add Field on a pane that shows another variable (#825; vtkWindowCube_PaneFields.cpp) ──
    // Each such pane keeps its own list of added fields, drawn over its plane by the code the
    // slice uses (FieldComposite.h) and shown as the same layer cards. The data of an added
    // field is the window's record of that variable (m_paneVars / m_fields), read once; the look
    // is the pane's (m_paneFields).
    std::array<PaneFieldState, 4> m_paneFields;
    visivo::panefields::Lists m_pendingPaneFields;   ///< restored from a layout, waiting for the run's list
    /// The looks a layout names, per slot, until the fields they belong to are made (#832).
    std::array<QList<visivo::panefields::NamedLook>, 4> m_pendingPaneLooks;
    /// The same for the window's own view (#837): the fields a layout adds to it and their looks,
    /// until the run's list is here.
    QStringList m_pendingMainFields;
    QList<visivo::panefields::NamedLook> m_pendingMainLooks;
    /// The slice's stretch came from a saved layout: the volume's default (log) does not replace it.
    bool m_sliceScaleSaved{ false };
    /// The slice's look of a layout restored before the slice's renderer exists (the constructor).
    std::optional<visivo::panefields::NamedLook> m_pendingSliceLook;
    bool m_sliceRendererReady{ false };
    /// The pane whose list the FIELDS section shows (-1: the window's own view), and the variable
    /// that pane showed then: the section is built again when either changes.
    int m_fieldsSlot{ -1 };
    QString m_fieldsBase;
    std::array<bool, 4> m_paneCompositeQueued{ false, false, false, false };
    /// The variable each slot shows (empty: not a variable of the run).
    visivo::panevars::SlotNames shownPaneVariables() const;
    /// The pane Add Field goes to now: the active one when it shows a variable, else -1.
    int fieldTargetSlot() const;
    /// The look of the field @p name added to pane @p slot (-1: to the window's own view).
    FieldLook *fieldLook(int slot, const QString &name) const;
    /// The plane of the slice on screen of the variable @p name (null: not read yet).
    vtkImageData *fieldPlane(const QString &name) const;
    /// The variables the panes' added fields need read.
    QStringList variablesInPaneFields() const;
    QList<QPair<QString, QString>> paneFieldsToAdd(int slot) const;
    void addPaneField(int slot, const QString &name, const QString &path);
    void removePaneField(int slot, const QString &name);
    /// The cards of pane @p slot were dragged into @p names' order: its added fields follow, the
    /// picture and the bars are redone and the layout saved.
    void reorderPaneFields(int slot, const QStringList &names);
    /// A variable left the window (its Session Data row was removed): it leaves every pane's list.
    void forgetPaneField(const QString &name);
    /// The picture of pane @p slot's fields, or its plane alone when it has none shown (or a
    /// plane is missing). Every pane that has a list is redone by updatePaneComposites.
    void updatePaneComposite(int slot);
    void updatePaneComposites();
    void queuePaneComposite(int slot);
    void refreshPaneFieldBars(int slot);
    /// What a change of a field's look sets going on pane @p slot (-1: the window's own view).
    void fieldLookChanged(int slot, FieldLook *look, bool rebuild3d);
    /// Builds the section again when the pane it is about (or what it shows) changed.
    void followFieldsContext();
    QStringList paneFieldTokens() const;
    void applyPaneFieldTokens(const QStringList &tokens);
    /// The colour map and stretch of each pane's variable and fields, one token per slot (#832).
    QStringList paneLookTokens() const;
    /// @p variables: the name each slot shows in the same layout (the pane's own variable's look
    /// is kept with the variable, ready for when its pane is mounted).
    void applyPaneLookTokens(const QStringList &tokens, const QStringList &variables);
    /// The window's own view in a saved layout (#837): the names of its added fields (in their
    /// order) and the looks of its slice and of those fields. Min and Max are not kept.
    QString mainFieldToken() const;
    QString mainLookToken() const;
    void applyMainViewTokens(const QString &fields, const QString &looks);
    /// The slice's colour map and stretch of a saved layout, put on the window's own slice.
    void applyMainSliceLook(const visivo::panefields::NamedLook &saved);
    void applyPendingSliceLook();
    /// The Display panel's Clip fields show the slice's range in force (after a plane arrived).
    void syncSliceClipFields();
    /// The Clip fields show the active pane's range (the slice's, a map's) as applied.
    /// @p leaveFocused: also a field that only has the cursor (a plane arriving
    /// is not the user's doing); one being typed in is always left.
    void showClipFields(bool leaveFocused);
    /// The cards of the window's own view were dragged into @p names' order: its added fields
    /// follow (the order they are composed in, on the slice and in the 3-D box), and the layout
    /// is saved.
    void reorderMainFields(const QStringList &names);
    /// The fields a layout names are added to the window's own view once the run's list is here.
    void resolvePendingMainFields();
    /// Two slots swapped their views: their lists (and the pictures) go with the views.
    void swapPaneFields(int a, int b);
    void resolvePendingPaneFields();
    QPointer<QComboBox> m_fieldLayoutCombo;
    QPointer<QLineEdit> m_fieldSeamEdit;
    /// The FIELDS section of the left dock (a simulation volume). The section is
    /// there from the start and shown once the siblings are known: they arrive
    /// (setSiblingFields) after the constructor has built the dock.
    void addFieldDisplaySection(QVBoxLayout *rootLay);
    void rebuildFieldsPanel();
    /// The field whose settings the FIELDS section shows under its overview
    /// (FieldSelection.h): the one asked for (@c m_wantedField, from a click in
    /// the overview or on its Session Data row), else the one detailed before.
    QString m_detailField;
    QString m_wantedField;
    /// Show @p name's settings, and select its Session Data row.
    void selectField(const QString &name);
    /// The Session Data row of the field at @p path, made once: a sibling of the
    /// run and an added field are the same row (the FIELD chip).
    QString ensureFieldRow(const QString &name, const QString &path, int index);
    /// The added field whose Session Data row is @p productId, or empty.
    QString addedFieldOfRow(const QString &productId) const;

    // ── The output's variables in the panes (#798; vtkWindowCube_PaneVariables.cpp) ──
    // A variable of the run shown by a pane is a Session Data row (the FIELD row of the
    // sibling list) whose pane view is a Product: the pane is the Pane2DView every map has, fed
    // with that variable's plane of the slice the window is on, so the camera (Linked 2-D), the
    // slice position and the time step are shared. Its record is a SimField, the same one an
    // added field has (dataset on the backend, planes, units): read when a pane first shows the
    // variable, let go when no pane shows it, unless Add Field keeps it in m_fields.
    std::vector<std::unique_ptr<SimField>> m_paneVars;   ///< variables held for the panes alone
    visivo::panevars::Looks m_variableLooks;             ///< colour map, stretch, range, by name
    QHash<QString, QString> m_variableErrors;            ///< a variable that could not be read
    QHash<QString, int> m_variablePlane;                 ///< the plane each variable's pixels are of
    std::array<QString, 4> m_pendingVariablePanes;       ///< a restored layout waits for the run's list
    std::array<QPointer<QWidget>, 4> m_variableState;    ///< the "reading rho..." state of a pane
    bool m_variableReconcileQueued{ false };
    bool paneVariablesAvailable() const;
    /// The variable a Session Data row stands for (empty: not a variable of this window).
    QString variableOfRow(const QString &productId) const;
    bool isVariableRow(const QString &productId) const { return !variableOfRow(productId).isEmpty(); }
    /// The row of the variable called @p name (made when it has none; empty: no such variable).
    QString variableRow(const QString &name);
    /// What every pane's dropdown offers beside the views: the output's other variables.
    QList<PaneView> variableViews() const;
    /// "rho (g cm^-3)": the name and the unit its values are shown in.
    QString variableTitle(const QString &name) const;
    /// The same for this window's own field (its 3-D view and its slice).
    QString mainVariableTitle() const;
    /// The record of @p name wherever it is kept (added to the combined view, or held for panes).
    SimField *variableNamed(const QString &name) const;
    /// The variables the panes show now (by the layout, popped-out panes included).
    QStringList variablesInPanes() const;
    /// A pane is given the variable: read it, once (the dataset on the backend, then its plane).
    void wantVariable(const QString &name);
    void requestVariablePlanes();
    void fetchFieldSlice(SimField &field, const QString &key, int index, const QString &axis);
    /// The pane's product of @p field from the plane of the slice on screen; false: no plane yet.
    bool buildVariableProduct(SimField &field);
    void applyVariablePlane(SimField &field);
    void releaseVariableImage(const QString &name);
    void refreshVariableQualifiers();
    /// A variable's pane is mounted: its colour bar's title, and the look it had before.
    void finishVariableMount(int slot, Pane2DView *view, const QString &productId, bool firstMount);
    void variablesFollowSlice();
    void variablesFollowUnits();
    /// Let go of what no pane shows (queued: a layout change passes through states).
    void queueVariableReconcile();
    void reconcilePaneVariables();
    void dropPaneVariable(const QString &name);
    /// A variable that failed to open leaves the window.
    void discardVariable(const QString &name);
    void rememberVariableLook(int slot);
    void parkSavedVariablePanes();
    void resolvePendingVariablePanes();
    /// The pane's variable (or "") for a saved layout, and back.
    QStringList variableTokens() const;
    PaneView paneViewForVariableToken(const QString &name, int slot);
    QWidget *variableStateWidget(int slot, const PaneView &view);
    /// What "Show on Headset" hands over: the active pane's variable when it shows one.
    /// False when the active pane's variable cannot be sent now; @p why says so.
    bool useActivePaneVariable(VrLink::Inputs &inputs, QString *why) const;
    /// Open the field @p name (its record exists) on the backend as a dataset of this window.
    void openFieldAsync(const QString &name, const QString &path);
    /// The field is open as @p datasetId: held, in the units shown, and its planes (and, in the
    /// combined view, its voxels) asked for.
    void finishFieldOpen(SimField &field, const QString &datasetId,
                         const visivo::units::PhysicalUnits &units);
    /// The siblings of this window's field not yet added, as (name, path).
    QList<QPair<QString, QString>> fieldsToAdd() const;
    /// A field names a limit: why none can be added now, or empty.
    QString whyNoFieldCanBeAdded() const;
    /// The same for where Add Field goes now (the active pane's list, or the window's own view).
    QString whyNoFieldCanBeAddedHere() const;
    void addFieldFromMenu();
    void addField(const QString &name, const QString &path);
    /// @p keepForPanes: a variable a pane still shows stays read, for the pane (#798).
    void removeField(const QString &name, bool keepForPanes = true);
    /// Back to the start of this window's own variable's tick, weight and colour-bar
    /// switch once no other field is in the view.
    void resetMainFieldLookWhenAlone();
    SimField *fieldNamed(const QString &name) const;
    /// What a change of a field's look sets going: the picture, the bars.
    void fieldLookChanged(SimField *field, bool rebuild3d);
    // 2-D
    bool fieldComposite2dWanted() const;
    void updateFieldComposite();
    void requestFieldSlices();
    void applyFieldSliceResult(const QString &name, const RemoteCubeSliceResult &result);
    void refreshFieldBars2d();
    void setColourBarsShown(bool on);
    void setFieldCompositeVisible(bool on);
    QString fieldSliceKey(int index) const;
    /// The column of the slice the seam (or the axis) falls on, for a slice
    /// drawn with the given origin and stride along the plane's horizontal axis.
    int fieldSeamColumn(int width, double origin, double stride) const;
    // 3-D
    bool fieldsDrawn3d() const;
    /// The one ray cast of the fields is on screen (not hidden by the layer toggle or a surface).
    bool fieldCastVisible() const;
    void fetchFieldVolume(SimField &field);
    void applyFieldVolumeResult(const RemoteFieldVolumeResult &result, std::uint64_t askedId);
    void buildFieldVolume(SimField &field);
    void rebuildFieldVolumes();
    void syncFieldVolumeVisibility();
    void refreshFieldBars3d();
    void layoutFieldBars3d();
    /// The main cube on screen changed (a new preview, the full grid): the
    /// fields' voxels follow it, at the level it is now drawn at.
    void fieldsFollowMainCube();
    /// The slice on screen changed: the combined picture follows.
    void fieldsFollowSlice();
    /// The units shown changed: the fields' planes and voxels are read again in them.
    void fieldsFollowUnits();
    /// Redraws the combined picture when the window's own slice table changes (map, range, scale).
    void watchSliceLutForFields();
    /// Queues a redraw of the combined picture; the slice table's observer calls it.
    void queueFieldCompositeUpdate();
    static void sliceLutModified(class vtkObject *, unsigned long, void *clientData, void *);
    /// The window's own field's colour bar on the slice (the combined picture
    /// has one bar per field, this window's among them).
    QString mainFieldName() const;
    /// An added field's colour-bar title: its name and the unit it is shown in.
    QString fieldBarTitle(const SimField &f) const;
    /// The image the slice pane is framed on: the combined picture when it is on, else the slice.
    vtkImageData *sliceFrameImage() const;
    static void fillRampOn(vtkPiecewiseFunction *f, LutScale::Mode mode, double gamma,
                           double threshold, double lower, double upper, bool throughMask = false,
                           int blendMode = 0);
    static double scalePositionOn(LutScale::Mode mode, double gamma, double value, double lo,
                                  double hi);

    /// Aspect-preserving gutter fit + colorbar placement for the currently-visible
    /// 2-D pane. Cheap and idempotent: returns immediately unless the viewport
    /// changed size. Pass force = true to lay out again (new data, a relayout): a view the
    /// user zoomed or panned stays unless its picture changed. Use for resize / mode-switch,
    /// where the visible pane IS the target.
    void layout2dPane(bool force = false);
    /// Same, but for an explicit pane (@p slice = true → slice, false → moment)
    /// regardless of which is currently shown — for data-arrival and setup, where a
    /// background slice result must not letterbox the moment camera and vice-versa.
    /// True when the camera was fitted (false: nothing to do, no size yet, or no data area).
    /// @p byUser: the fit was asked for (Shift+R), so it is the user's move: linked views follow
    /// it and the shared view is not put back.
    bool layout2dPaneFor(bool slice, bool force, bool byUser = false);

    void applyMomentMapResult(const MomentMapApplyResult &result);
    bool isBusy() const;

    /// Register a derived product in the session-wide ProductRegistry so it
    /// appears nested under this dataset in the Session Data tree. @p window is
    /// the result window/widget to raise when the tree row is activated. When
    /// @p stableId is non-empty it is used as the product id, so re-computing an
    /// in-place product (e.g. the moment map) updates its row instead of adding
    /// a duplicate. Returns the assigned product id.
    QString registerAnalysisProduct(const QString &kind, const QString &label,
                                    const QVariantMap &params, QWidget *window,
                                    const QString &stableId = QString(),
                                    const QString &renderer = QString(),
                                    const QVariantMap &origin = {},
                                    bool selectInSession = true,
                                    const QList<ReplayStep> &replay = {},
                                    const QString &replayCaveat = QString());
    /// Redraw the region, or re-place the probe marker, a product was generated
    /// from. Returns false when the product carries no geometry.
    bool restoreProductOrigin(const QVariantMap &origin);
    /// Set by restoreProductOrigin when the restored geometry belongs to a
    /// surface other than the one on screen; the caller appends it to its own
    /// status line instead of overwriting the warning.
    QString m_originRestoreNote;
    /// Per moment product: how many times ITS pixels have been replaced. The
    /// product id is stable across a recompute of the same order, so it alone
    /// cannot tell a measurement's map from the one now on screen - and a single
    /// global counter would flag every other map as recomputed too.
    QHash<QString, int> m_momentProductGeneration;
    /// True while a slice error is on the status bar, so an unrelated stale
    /// result finishing afterwards does not wipe the message the user needs.
    bool m_sliceErrorOnStatusBar{ false };
    /// Add the 2-D surface a region was measured on (channel N of the cube, or
    /// the moment map) to its origin. Geometry alone cannot tell them apart, and
    /// statistics from one surface mean nothing on another.
    QVariantMap stampRegionSurface(QVariantMap origin) const;
    int m_regionStatsCount{ 0 };
    /// Statistics-only rows (a region with no cube spectrum to hang them on, a
    /// path profile) and the region each was measured on; and the ids the list
    /// held at its last change. A kept spectrum is a data product and stays;
    /// these rows are only a measurement, so they leave with their region
    /// (releaseStatsOfRemovedRegions).
    QHash<QString, int> m_regionStatsProducts;
    QSet<int> m_regionIdsSeen;
    /// The newest region-spectrum Analyse of each region: a full-resolution answer of an older
    /// one, or of a deleted region, is dropped (visivo::regions::spectrumAnswerIsCurrent).
    QHash<int, quint64> m_regionSpectrumGeneration;
    quint64 m_regionSpectrumSerial{ 0 };
    void releaseStatsOfRemovedRegions();

    /// Populate the right Inspector shell (Properties/Analysis tabs) and wire the
    /// pane-layout + Linked controls. Tools trigger the existing dialog QActions.
    void setupInspector();
    /// Build the FLAT left-dock controls (DISPLAY—3D / LAYERS / simulation sections /
    /// SLICE ANIMATION▶) by re-hosting the already-wired controls into flat rows
    /// — no bordered cards. sidebarCardStyle() is left intact for other viewers.
    QWidget *buildFlatLeftDockControls();
    /// Apply a saved-ish pane arrangement to the view docks (1/2/4).
    void applyPaneLayout(int panes);
    /// Reparent any stray direct-child widget of the window (not central/dock/
    /// toolbar/menu/status) into the hidden holder so it can't paint at (0,0).
    void parkOrphanDirectChildren();

    // ── Server-side rendering plumbing ────────────────────────────────────────
    // The 3D viewport widget is wrapped in a QStackedWidget with two pages:
    //   page 0 → ui->vtkCube                (Local — existing pipeline)
    //   page 1 → m_remoteRenderContainer    (Remote — banner + RemoteRenderWidget)
    // We swap the visible page on mode change; nothing else in the cube viewer
    // (slice fetch, moment compute, region tools, …) changes — slices and
    // products keep flowing over the existing REST endpoints, only the 3D
    // pixels switch transport.
    QStackedWidget       *m_renderStack{ nullptr };
    QPointer<QVTKOpenGLNativeWidget> m_vtkMoment;   ///< dedicated host for momentWin (§3.0)
    /// The 3-D view and the strip of its colour bars side by side (#682): what
    /// the pane grid mounts for the 3-D view; the bars never cover the data.
    QWidget              *m_renderHost{ nullptr };
    ColourBarColumn      *m_barColumn3d{ nullptr };
    QWidget              *m_remoteRenderContainer{ nullptr };
    RemoteRenderWidget   *m_remoteRenderWidget{ nullptr };
    /// The chip in the 3-D pane header that says what rendering is doing when it is not
    /// plainly drawn: full resolution held back, a switch under way, a queue place, a
    /// stream that stopped. Hidden otherwise. It replaces the banners that used to sit
    /// over the 3-D view. Owned by the pane header once hosted (see refreshPaneChrome).
    RenderHintChip       *m_renderHint{ nullptr };
    /// What the user picked from the chip's menu.
    void onRenderHintChosen(RenderHintChip::Offer offer);
    /// The chip for a switch to Remote that is under way, or a stream that is not live:
    /// @p text in the chip, and in its tooltip; the menu offers @p offers.
    void showRenderHint(const QString &text,
                        RenderHintChip::Offers offers = RenderHintChip::OfferNone);
    /// Takes the chip away, whatever it said.
    void clearRenderHint();
    /// The chip shows progress or a failure (showRenderHint), not the held-back
    /// recommendation: refreshRenderHint() leaves it alone until it is cleared, so a
    /// preview landing late cannot erase "Remote stopped" and its Reconnect.
    bool m_renderHintProblem{ false };
    // Reentrancy guard for ``applyRenderMode(Remote)``. The user can
    // rapid-click the "Switch to Remote" button during the 3-5 s
    // WebRTC negotiation; without this flag each click would issue
    // another /v1/render/create_session request (or worse, a duplicate
    // RemoteRenderWebRTCClient::connectToSession) and the pile-up
    // would crash inside libdatachannel on teardown of the orphans.
    bool                  m_remoteSwitchInProgress{ false };
    /// A preview that arrived while the backend was rendering the cube: shown on
    /// the next switch back to Local, never applied behind the remote session.
    std::optional<RemoteCubePreviewResult> m_deferredPreview;
    /// The preview asked for last is the cube on screen in another unit: the colour
    /// state, already rescaled, stays as it is when it arrives (#1039).
    bool m_previewInNewUnit{ false };
    // Wall-clock when the user clicked "Switch to Remote". Drives the
    // progressive status message tier below (3-5 s → "Connecting",
    // 30 s+ → "Allocating on backend GPU", 1 min+ → "Large cube,
    // loading may take several minutes…"). Without this the banner
    // sits on a static "Connecting…" for minutes on a 22 GB cube
    // and the user can't tell whether the click registered.
    QElapsedTimer         m_remoteSwitchElapsed;
    /// The backend is building the cube's brick pyramid (create_session
    /// answered 202): the switch waits, showing this fraction, and asks again.
    bool                  m_remotePreparing{ false };
    double                m_remotePreparingProgress{ 0.0 };
    /// Every render slot of the backend is busy (create_session answered 202
    /// queued, issue #4): the place in the queue, asked for again until a slot
    /// is free, and the banner's line for it. The watchdog counts from the
    /// last answer, so a wait of any length is not given up on while the
    /// backend keeps answering.
    visivo::RenderQueuePlace m_remoteQueuePlace;
    QString               m_remoteQueueStatus;
    visivo::RenderSessionAnswer m_remoteQueueAnswer;   ///< the last 202 queued
    /// Reconnecting to the session kept across a switch to Local: a failure
    /// before Live may mean the backend closed it meanwhile.
    bool                  m_remoteReconnectingKept{ false };
    // A live stream that dropped is reconnected by itself: the same session
    // if it is still there, else a new one, with bounded retries and back-off,
    // then Reconnect (RemoteSessionRecovery.h, issue #411).
    visivo::RemoteReconnect m_remoteReconnect;
    /// The wait before the next attempt, or the time the same session's
    /// stream has to come back (m_remoteReconnectingSame).
    QTimer               *m_remoteReconnectTimer{ nullptr };
    /// The stream is being connected again to the same session: a failure
    /// before Live is a failed attempt, not a failed switch.
    bool                  m_remoteReconnectingSame{ false };
    /// Answers of an earlier check (GET .../levels) are not this one's.
    quint64               m_remoteReconnectSerial{ 0 };
    /// Why the last attempt failed, for the banner when the view gives up.
    QString               m_remoteReconnectWhy;
    /// The session's camera as of the user's last turn of the view
    /// (GET .../camera), given to a session that replaces a lost one so the
    /// view comes back as it was rather than from the default camera.
    QJsonObject           m_remoteCamera;
    visivo::framing::ViewShape m_remoteCameraShape{ 0., 0. };   // the pane it was framed for
    QTimer               *m_remoteCameraTimer{ nullptr };
    bool                  m_remoteCameraRestore{ false };
    /// The 3-D camera across a switch of rendering mode (issue #1051): a switch
    /// from the Local view is under way, so the session takes its camera when
    /// the stream is live ...
    bool                  m_carryCameraToRemote{ false };
    /// ... the view the user has is the session's, so a switch back takes it ...
    bool                  m_remoteViewIsUsers{ false };
    /// ... and, in the cube's voxel coordinates, the camera the Local view has
    /// still to take (it may hold no cube yet). Empty: none.
    QJsonObject           m_cameraForLocal;
    visivo::framing::ViewShape m_cameraForLocalShape{ 0., 0. };   // the pane it is framed for
    /// The Local view's camera as a switch left it: while it is unchanged the
    /// session's late answer may still replace it.
    QJsonObject           m_carriedCamera;
    /// The camera above, parsed (kept through a failed read), the session it was read from (it
    /// means nothing for another) and how its reads have gone: the colour bars place themselves
    /// by it on the Remote page, and stand beside the view only once it is blind for good (#846).
    std::optional<visivo::framing::Camera> m_remoteStreamCamera;
    QString               m_remoteStreamCameraSid;
    visivo::colourbar::StreamCameraHealth m_remoteStreamHealth;
    // The session asked for now replaces one that dropped (automatically or
    // by Retry): its failure is a failed replacement, answered with Retry on
    // the remote page, not a fall back to Local.
    visivo::RemoteReplacement m_remoteReplacement;
    /// Issue #82: a remote session starts from the backend's threshold and
    /// data range. The field shows them until the user changes the threshold;
    /// only a threshold the user chose is sent to a remote session.
    bool                  m_userSetThreshold{ false };
    /// lowerBound/upperBound come from data (a preview), not the 0..1 placeholder.
    bool                  m_boundsFromData{ false };
    bool                  m_remoteRangeKnown{ false };
    /// The display scale the voxels of the display source were read with
    /// (volumeHasLocalData compares it with the scale shown now).
    double                m_localCubeScale{ 1.0 };
    /// The session's data range, in the unit the window shows (the session's own
    /// numbers times sessionValueScale(), taken in adoptRemoteLevels).
    double                m_remoteDataMin{ 0.0 };
    double                m_remoteDataMax{ 0.0 };
    QTimer               *m_remoteSwitchProgressTimer{ nullptr };
    QLabel               *m_renderModeBadge{ nullptr };  // status-bar pill
    QLabel               *m_renderFpsBadge{ nullptr };   // status-bar FPS
    QAction              *m_actionRenderAuto{ nullptr };
    QAction              *m_actionRenderLocal{ nullptr };
    QAction              *m_actionRenderRemote{ nullptr };
    RenderMode            m_renderMode{ RenderMode::Auto };
    RenderMode            m_effectiveRenderMode{ RenderMode::Local };
    QString               m_renderSessionId;  // valid only while in Remote mode
    QNetworkAccessManager *m_renderNam{ nullptr };
    // True once we have either confirmed that the backend can do SSR or
    // confirmed that it cannot — used to suppress repeat probes.
    bool                  m_renderBackendProbed{ false };
    bool                  m_renderBackendSupportsSsr{ false };
    // Phase-3 transport choice for the remote render widget. Populated
    // from /v1/render/diagnostics::transports the first time we enter
    // Remote mode. ``true`` means the backend exposes the H.264-WebRTC
    // path AND the client was built with VISIVO_HAS_WEBRTC.
    bool                  m_remoteBackendSupportsWebRTC{ false };

    void setupRenderModeUi();
    void applyRenderMode(RenderMode requested, bool fromUserAction);
    /// Loads a remote preview into the local pipeline and sets the view up around it.
    void applyRemotePreviewResult(const RemoteCubePreviewResult &result);
    /// Shows m_deferredPreview after a switch back to Local, unless newer data replaced it.
    void applyDeferredPreviewWhenLocal();
    void requestRemoteRenderSession();
    void releaseRemoteRenderSession();
    /// Stop waiting in the backend's render queue (issue #4): give the place
    /// up, so the slot it would get goes to the next request.
    void cancelRemoteQueuePlace();
    /// The 3-D pane while waiting in the queue: the remote page, saying where
    /// the view is in the queue, its banner action "Give up place". False puts
    /// the banner action back (the page is the caller's to choose).
    void showRemoteQueueState(bool queued);
    bool m_remoteQueueUiShown{ false };
    /// create_session answered with session @p sid: connect to it.
    void finishRemoteSessionCreated(const QString &sid, const QJsonObject &doc);
    /// A kept session would not reconnect: ask the backend whether it still
    /// exists. Gone (closed for a waiting request, or idle): make a new one.
    void checkKeptRenderSession(const QString &sid);
    /// The live session ended (or the user asked to retry): give it back and
    /// ask for a new one, the remote page staying meanwhile.
    void replaceRemoteRenderSession();
    /// The stream dropped and is not coming back by itself: say why, offer Reconnect.
    void offerRemoteRetry(const QString &why);
    /// A live stream dropped: reconnect (m_remoteReconnect).
    void handleRemoteDrop(const visivo::RemoteDrop &drop);
    /// Carry out one step of the reconnection.
    void runRemoteReconnectStep(visivo::ReconnectStep step);
    /// Ask the backend whether the session is still there (GET .../levels).
    void checkRemoteSessionForReconnect();
    /// The wait is over, or the same session's stream did not come back in time.
    void onRemoteReconnectTimer();
    /// The banner and the view while reconnecting; @p waitMs before the next attempt.
    void showRemoteReconnecting(int waitMs);
    /// The user went to Local, or the window let its session go.
    void cancelRemoteReconnect();
    /// Keep the session's camera a moment after the user turned the view.
    void scheduleRemoteCameraSnapshot();
    /// The 3-D view's camera, with the keys of GET /v1/render/{id}/camera, in
    /// the view's own (displayed) coordinates; and that camera put on the view.
    QJsonObject localViewCamera() const;
    /// @p userMove: the user turned it there (linked windows follow); false: the
    /// same view carried over, not a move to share (#338).
    void setLocalViewCamera(const QJsonObject &camera, bool userMove);
    /// Puts the Local view's camera on the session's, when the view holds a cube
    /// and the stream is live: false otherwise (issue #1051).
    bool sendViewCameraToRemote();
    /// The switch back to Local: the session's camera for this view.
    void takeRemoteCameraToLocal();
    /// Puts m_cameraForLocal on the view, once it can.
    void applyCameraForLocal();
    /// The pane shape the ray-traced view's camera is seen in: that view never re-frames it, so
    /// this is the shape it goes with when it leaves (issue #1059).
    visivo::framing::ViewShape raytracedViewShape() const;
    /// The ray-traced view entered from the Local one is the page on show.
    bool localRaytracedOnScreen() const;
    /// The Local view's page: its ray-traced form stays if it is on show.
    void showLocalRenderPage();
    /// Ticks the ray-traced light again when the user had it on (a change of view
    /// cleared it).
    void restoreRaytraced();
    /// The replacement's create failed: stay in Remote, on the remote page,
    /// and try again or offer Reconnect with @p why.
    void failRemoteReplacement(const QString &why);
    /// The Auto / Local / Remote choice shown (menu and segmented toggle) set
    /// to @p mode without applying it.
    void showRenderModeChoice(RenderMode mode);
    /// Connect the RemoteRenderWidget against the given session,
    /// picking the best transport advertised by the backend. The
    /// diagnostics probe is cached: subsequent calls reuse the
    /// previously-discovered ``m_remoteBackendSupportsWebRTC`` flag.
    void connectRemoteRenderWidgetWithTransport(const QString &sessionId);
    void onRemoteRenderConnectionStateChanged(const QString &state);
    void onRemoteRenderFpsChanged(double fps);
    void updateRenderModeBadges();
    /// Push every visible piece of local volume-render state to the
    /// backend in one go — LUT, threshold, blend mode, cutting plane.
    /// Called once on Remote-mode entry (when the WS turns Live) so a
    /// fresh session is bootstrapped to the same look the user already
    /// sees locally. Cheap (5 JSON commands).
    void pushRenderStateToRemote();
    /// The region list to the Remote 3-D view's cutting plane (#356), when
    /// it changed since it was last sent (always with @p force).
    void pushRegionsToRemote(bool force = false);
    /// The last `set_regions` sent, compact JSON; empty: none to this session.
    QByteArray m_remoteRegionsSent;
    /// Send a single state-mutation to the remote renderer. No-op
    /// unless we're in Remote mode AND the widget is Live.
    void sendRemoteRenderStateCommand(const QVariantMap &command);
    /// Helper: re-push the current threshold (lowerBound) to the
    /// remote renderer if it has been initialised. Used to fix race
    /// conditions where a stateful command (blend mode, LUT) arrives
    /// before the backend has caught up to the user's slider value —
    /// the call is cheap and idempotent server-side.
    /// ``force``: send it though it is not the user's (a blend switch moved it).
    void resendThresholdToRemote(bool force = false);
    /// Show the backend's threshold and data range (create_session or
    /// /levels) in the threshold field and slider, without sending them back.
    void adoptRemoteLevels(const QJsonObject &levels);
    /// Ask /levels again while a cube is still streaming into session ``sid``.
    void pollRemoteLevels(const QString &sid);
    /// Widen the threshold bounds to hold the backend's data range, and keep
    /// the slider on the field's value.
    void widenThresholdBoundsToRemoteRange();

    void setRemoteCubeDisplayState(RemoteCubeDisplayState state);
    void showPersistentStatusMessage(const QString &text, int minDurationMs = 400);
    void clearPersistentStatusMessage();
    void setCubeOpenStateLabel(const QString &text);
    void setCubeOpenActionsEnabled(bool enabled);
    void setMomentActionsEnabled(bool enabled);
    bool hasBackendVisibleDataset() const;
    void updateBackendDerivedActionsAvailability();
    void setMomentOrder(int order);
};
#endif
