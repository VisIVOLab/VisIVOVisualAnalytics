#ifndef vtkWindowImage_h
#define vtkWindowImage_h

#include "CatalogueOverlayLayer.h"
#include "CatalogueOverlayUtils.h"
#include "CommandGate.h"
#include "ToolSettingsStack.h"
#include "ContourLayer.h"
#include "app/SessionRemoval.h"
#include "ContourSets.h"
#include "CubeRegionGeom.h"   // OutsidePress
#include "CubeViewportGeometry.h"   // ImageGutter
#include "ImageLayerLoadTask.h"
#include "LayerBlend.h"       // Affine2D
#include "ImagePanels.h"
#include "LayerSwipe.h"
#include "LinkedCameraSync.h"
#include "ProductRegistry.h"   // ReplayStep
#include "ResultTabs.h"
#include "PowerSpectrumSlope.h"
#include "RegionFullRes.h"
#include "RegionListOverlay.h"
#include "RegionModel.h"
#include "WcsAxisTicks.h"
#include "SkyCursorOverlay.h"
#include "SkyProjection.h"
#include "StokesUnits.h"
#include "AstroUtils.h"
#include "app/DatasetUsers.h"
#include "app/LayerSelection.h"
#include "LinkedDatasetSky.h"
#include "LinkedWindowRegistry.h"
#include "AnnotationStyle.h"
#include "ArrowGesture.h"
#include "MeasurementList.h"
#include "ViewerModeState.h"   // PointerTool
#include "RegionImport.h"

#include <vtkImageSlice.h>
#include <vtkInteractorStyleImage.h>
#include <vtkNew.h>
#include <vtkPlaneCollection.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>
#include <vtkTextActor.h>
#include <vtkWeakPointer.h>

#include <QCloseEvent>
#include <QColor>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QIcon>
#include "vtk/LutScale.h"

#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <array>
#include <map>
#include <optional>
#include <limits>
#include <memory>
#include <vector>

namespace visivo::figure { struct Context; struct RgbComposite; }
class WorkspaceChrome;
class LteInputGate;
class RegionSessionController;
class ImageLayerController;
class ImageLayerImportService;
class QMessageBox;
class LayerListModel;
class LUTCustomizerDialog;
class LUTCustomizerWidget;
class LutPanelDock;
class ProfileWidget;
class ResultPlotRow;
namespace visivo::resultrow {
struct PlotOffer;
}
class PixelHistogramWidget;
class CatalogueTableModel;
class QTabBar;
class QAction;
class QActionGroup;
class QJsonObject;
class QJsonArray;
class QCheckBox;
class QDockWidget;
class QSplitter;
class ToolRun;
class QFrame;
class PaneToolbar;
class ImagePanelChrome;
class QLabel;
class ViewHintLabel;
class ReadoutLabel;
class BrightnessUnitControl;
class QVBoxLayout;
class DatasetBeamControl;
class DatasetUnitControl;
namespace visivo::measure {
template <class Window>
QString worldLabelAt(const Window &w, double x, double y);
}
class ToolResultDialog;
class AnnotationPropertiesBlock;
class MeasurementPropertiesBlock;
class RegionPropertiesBlock;
class HiMassBlock;
class RgbToolBlock;
class PathProfileTool;
class vtkCallbackCommand;
class vtkObject;
class AngularPowerSettings;
class ImageFitController;
class SkeletonSettings;
struct BackendAngularPowerResult;
class QTableView;
class QTreeView;
class SegmentedToggle;
class SidebarPanel;
class vtkActor;
class vtkAxisActor2D;
class vtkCoordinate;
class vtkActor2D;
class vtkRenderer;
class vtkTextActor;
class LutColourBar;
class vtkInteractorObserver;
class QComboBox;
class QPushButton;
class QShortcut;
class vtkTransform;
class ContourSettingsPanel;
class LteParamBlock;
class LteResultView;
struct LteRun;
namespace visivo { struct SedBuildResult; }
class ContourToolBlock;
class QLineEdit;
class QSpinBox;
class vtkFlyingEdges2D;
class vtkImageStack;
class vtkLegendScaleActorWCS;
class vtkLookupTable;
class vtkCellArray;
class vtkLineSource;
class vtkPoints;
class vtkPolyData;
class vtkRegularPolygonSource;
class vtkRenderer;
class vtkScalarBarActor;
class ColourBarColumn;
class LutColourBar;
class vtkTextActor;

QT_BEGIN_NAMESPACE
class MainWindow;
class QMenu;
namespace visivo::samp {
struct SkyPosition;
}

namespace Ui {
class vtkWindowImage;
}
QT_END_NAMESPACE

class vtkWindowImage : public QMainWindow
{
    Q_OBJECT
    template <class Window>
    friend QString visivo::measure::worldLabelAt(const Window &w, double x, double y);

public:
    /// Record what the host computed for THIS window, as products of this
    /// window. Public because MainWindow does the work and calls back.
    /// @p source names the layer, or the blend, the figure was drawn from (#892).
    void recordPublicationFigure(const QString &outputPath, const QVariantMap &options = {},
                                 const QString &source = {}, const QString &sourceId = {});
    /// What the Publication Figure draws: a layer row, or the blend (row -1) with the
    /// composite that was built when the choice was made.
    struct FigureChoice
    {
        int row{ -1 };
        std::shared_ptr<visivo::figure::RgbComposite> blend;
    };
    /// Which image the Publication Figure draws (#892): asked when there is a choice, with
    /// the selected layer (or the blend, when it is on) preselected. Returns the layer row,
    /// or -1 for the blend; nothing when the user cancelled.
    std::optional<FigureChoice> askFigureSource();
    /// What Tools > Publication Figure starts from (issue #41): the colour map,
    /// stretch, range and frame the window shows, and what it has over the image
    /// (its contours, the image's own and the external ones, its regions and its
    /// annotations). The backend, session and dataset are filled in by the caller.
    /// @p source is a layer row, or -1 for the blend; none = the window's own image, or the
    /// blend when it is on. Another layer than the base is opened as a dataset for the figure.
    visivo::figure::Context publicationFigureContext(std::optional<FigureChoice> source = std::nullopt);
    /// The composite of the blended layers as the Publication Figure draws it, or null
    /// when the window is not showing one (Blend off, no visible layer to blend).
    std::shared_ptr<visivo::figure::RgbComposite> rgbCompositeForFigure();
    /// Shows one colour bar per layer of the blend beside the image while it is
    /// a Blend of two layers or more, and the master layer's single bar otherwise.
    void syncRgbBars();
    /// Record the Image Quality numbers as a measurement row and show them in a
    /// non-modal result window.
    void recordImageQuality(const QVariantMap &metrics);
    /// The result window of a product recorded with a result view; a window
    /// already open for it is replaced.
    void showRecordedResult(const QString &productId, const QVariantMap &record);
    /// The tab of the row that shows the recorded result of @p productId, or null; and closing
    /// it. A result is a tab under the image (#948), found by its key, not a window to look up.
    QWidget *recordedResultTab(const QString &productId) const;
    void closeRecordedResult(const QString &productId);

    // A dataset must always be opened via the backend (datasetId is required).
    vtkWindowImage(const QString &filepath, const QString &backendUrl, const QString &datasetId,
                   const std::array<QString, 3> &remoteCtype,
                   const std::array<QString, 3> &remoteCunit,
                   const std::array<double, 3> &remoteCrval,
                   const std::array<double, 3> &remoteCrpix,
                   const std::array<double, 3> &remoteCdelt, const QString &remoteBunit,
                   const QString &remoteDegenerateAxesSummary,
                   const QString &remoteWcsStatus = QStringLiteral("ok"),
                   const QString &remoteWcsWarningMessage = QString(),
                   const QString &remoteSessionId = QString(),
                   const QString &remoteBackendToken = QString(), QWidget *parent = nullptr);
    ~vtkWindowImage();
    void closeEvent(QCloseEvent *event) override;

    /// Beam indicator — same contract as vtkWindowCube::setBeamInfo().
    /// Pass NaN major to hide. Call after construction.
    void setBeamInfo(double majorDeg, double minorDeg, double paDeg);
    /// The header's RADESYS and EQUINOX cards ("" / NaN when absent). The window
    /// opens in the file's own celestial frame (a J2000 image in RA/Dec, a
    /// Galactic one in l, b), reads a B1950 (FK4) image as such and titles the
    /// axes with the system (issue #575). Call after construction; the user's
    /// later choice of frame wins.
    void setSkyFrame(const QString &radesys, double equinox);
    /// How the unit was inferred when BUNIT is missing, and where the beam
    /// came from ("header", "user", "none"); issue #416.
    void setUnitAndBeamSource(const QString &unitNote, const QString &beamSource,
                              const QString &unitSource = QString());
    /// A unit typed in the Inspector (issue #742): the colour bar and every
    /// readout that names the unit follow it.
    void setIntensityUnit(const QString &unit, const QString &note, const QString &source);

    /// Switch the viewer to dynamic-spectrum / beamformed mode. Disables
    /// celestial-WCS specific tools (catalogue overlay, polarization vectors,
    /// Stokes analysis, beam indicator, frame switch), relabels the axes as
    /// "Time / Frequency", and re-routes the sanity panel to skip the
    /// celestial-WCS checks. Idempotent.
    void setDynamicSpectrumMode(bool enabled);

private slots:
    void runDynspecDedispersion();
    void runDynspecPulseProfile();
    void runDynspecRfiMask();

public:

    /// Overlay contours from external 2-D data (e.g. a cube viewer's
    /// moment map or current slice). The data is not WCS-reprojected —
    /// it is assumed to share the same pixel grid.
    void overlayExternalContourData(const QString &label, vtkImageData *data);

    // ── VLKB layer support ────────────────────────────────────────────────────
    /// Asynchronously open @p backendPath on the backend and add its image data
    /// as a new layer in this viewer.  The layer is labelled @p displayName
    /// in the layer list rather than the raw backend temp-file name.
    /// Safe to call from the GUI thread while the viewer is open.
    void addLayerFromBackendPath(const QString &backendPath, const QString &displayName);

    /// (#577) Add the files in @p paths as layers, one after the other (the
    /// loader takes one at a time): Add Image Layer with several files picked,
    /// and File > Open with several images. @p labels names them (same length,
    /// or empty to keep the file names). @p ignoreOverlap loads a file that
    /// covers none of the image's sky too: for layers that were accepted before
    /// (the rebuild of a window puts back what the user had).
    /// @p displays (parallel to @p paths) puts back the name, colour map, stretch, range
    /// and opacity each layer had before a rebuild (#861).
    void addLayerPaths(const QStringList &paths, const QStringList &labels = {},
                       bool ignoreOverlap = false,
                       const QList<visivo::removal::LayerDisplay> &displays = {});
    /// What the base image of a window rebuilt on a layer of the old one shows: applied
    /// to the base once its pixels arrive (#861).
    void setBaseDisplayAfterLoad(const visivo::removal::LayerDisplay &display);
    /// (#577) Move this window's regions and annotations to @p next, a window on
    /// another image, through the sky; used when this window is rebuilt on a
    /// layer of its own. @p done(ok) runs once the backend has read this window's
    /// dataset for it (the window must stay open until then), at once when there
    /// is nothing to move; @p ok is false when regions were lost on the way (the
    /// backend did not answer), not when they lie off the new image. The
    /// transfer belongs to @p next, so it does not depend on this window.
    void handOverTo(vtkWindowImage *next, const std::function<void(bool ok)> &done);
    /// (#577) While on, this window is the source of a handover: it counts as busy
    /// (no load starts in it and it does not close) until the host settles it.
    void setHandoverActive(bool on);
    /// A note after the window title ("being replaced by ..."), empty for none: two
    /// windows on a rebuild look alike, and the one the user is in must say which it is.
    void setWindowNote(const QString &note);
    /// The name of the image this window is built on, as the title and path bar give it.
    QString baseName() const;

    /// Set/clear the human-readable label for an existing layer row.
    void setLayerDisplayName(int row, const QString &name);


private slots:
    void showLUTCustomizer();
    void updateLUTCustomizer();
    /// The colour map editor as a panel under the view (vtkWindowImage_LutPanel.cpp).
    void setupLutPanel();
    void bindLutPanel();
    /// The stretch the editor (dialog or panel) just applied: keep it on the layer.
    void applyLutEditorEdit(LUTCustomizerWidget *editor);

    /// File -> Add New Layer: pick a FITS from the BACKEND's filesystem (the name
    /// said "local" back when that was the same thing) and add it as a layer.
    void addLayerFromBrowser();

    void vtkRender();
    void changeLegendWCS();
    void changeCurrentColorMap();
    void applyColorMap(const QString &name);   ///< the current layer takes this map
    /// After a change made outside the colour map editor: an open editor is bound again, if the
    /// current layer's map is no longer @p before.
    void followColorMapChange(const QString &before);
    QString currentColorMapName() const;
    void onColorMapActivated(const QString &name);   ///< the combo's pick, or "More maps…"
    void changeCurrentColorScale();
    void changeCurrentLayerOpacity();
    void showCurrentLayerSettings();

    // Interactors
    void setInteractorStyleImage();
    /// The image's own interactor style: its left-drag rewrites the selected layer's
    /// colour range (the one the colour bar shows), 'r' resets the display.
    vtkSmartPointer<vtkInteractorStyleImage> makeImageInteractorStyle();
    /// A window/level drag: the selected layer's colour range becomes [lo, hi].
    void dragDisplayRange(double lo, double hi);
    /// View > Reset Display: the selected layer's stretch and colour range back to
    /// the autoscale it opened with. Colour map, opacity and the camera are kept.
    void resetDisplay();
    void setInteractorStyleRegion();
    void toggleProbeFreeze();
    void finishRegionInteraction();
    void reportRegionDragOutsideData();
    /// Double-click on the image: if a catalogue source is under the cursor,
    /// select it and zoom to it (the table's double-click already did this).
    void zoomToCatalogueSourceUnderCursor();
    /// Write the loaded overlay to CSV: what is on screen, with the sky frame
    /// named in the header rather than implied.
    void exportCatalogueOverlay();
    /// Open the SED of the catalogue source at @p entryIndex. For a band-merged
    /// catalogue the whole group of per-band detections becomes one SED; for a
    /// flat one the row's own flux columns do.
    void showCatalogueSourceSed(int entryIndex);
    /// The SED window of one source, as a tab of the Results row.
    void openSedTab(const visivo::SedBuildResult &sed);
    void setProbeModeActive(bool active);
    void beginImageInteraction();
    void endImageInteraction();
    void syncCatalogueTableSelection(int index);
    /// Tints in the table the rows of the sources ringed on the image (the chosen one and the
    /// ones picked together).
    void syncChosenCatalogueRows();

signals:
    /// Asks the host to render a publication figure / measure image quality for
    /// THIS window's dataset. The host captured this viewer's backend context
    /// when it created the window, so the tool acts on the image in front of
    /// the user instead of on "the last dataset opened" (the Data Hub's Science
    /// menu did the latter, and targeted the wrong one with two images open).
    void publicationFigureRequested();
    void imageQualityRequested();

    void catalogueSourceSelectionChanged(int index);

    /// Open this file in a window of its own — a layer that covers none of this
    /// image's sky, or the catalogue a VLKB query just saved. Only the host can
    /// open a dataset, and what the file is decides which viewer gets it.
    void openInOwnWindowRequested(const QString &path);
    /// Open a FITS the backend wrote (an LTE map) on this window's backend.
    void openBackendFitsRequested(const QString &path, const QString &label);
    /// The image this window was built on was removed (#577): the host opens
    /// @p newImagePath in a window of its own, puts the layers @p layerPaths
    /// (named @p layerLabels) on it, hands this window's regions and annotations
    /// over (handOverTo) and closes this window.
    void rebuildOnLayerRequested(const QString &newImagePath, const QStringList &layerPaths,
                                 const QStringList &layerLabels,
                                 const QList<visivo::removal::LayerDisplay> &layerDisplays,
                                 const visivo::removal::LayerDisplay &baseDisplay);
    /// The layer queue ran dry: nothing is loading or waiting. @p failures is how
    /// many loads failed since the last time (a rejected overlap counts).
    void layerQueueIdle(int failures);

public:
    enum class RegionMode
    {
        None,
        Box,
        Circle,
        Polygon,
        Annulus,
        Point,   ///< a click: the value at the pixel (issue #503)
        Line,    ///< a drag: the profile along it (issue #503)
        Polyline, ///< clicks, a double-click to finish: a path of any number of vertices (issue #494)
    };

    enum class MeasurementMode
    {
        None,
        Ruler,
        Angle,
    };

    // Apply the scientific copilot's visualisation directives to this image
    // viewer (colour map, camera). Display-only and reversible via Undo; cube-only
    // directive types are ignored. See docs/technical/design/copilot-backend.md.
    void applyCopilotActions(const QList<QJsonObject> &actions);
    void undoCopilotActions();

private:
    struct CopilotSnapshot
    {
        bool valid{ false };
        bool colormapCaptured{ false };
        QString colormap;
        int layerIndex{ 0 };   // the layer whose colormap/scale was captured (multi-layer)
        bool cameraCaptured{ false };
        double camPos[3]{ 0, 0, 0 };
        double camFoc[3]{ 0, 0, 0 };
        double camUp[3]{ 0, 0, 0 };
        double camScale{ 1.0 };
        bool scaleCaptured{ false };
        LutScale::Mode scaleMode{ LutScale::Mode::Linear };   // full stretch before the batch
        double scaleGamma{ 1.0 };
        double lutRange[2]{ 0.0, 1.0 };   // LUT table range before the batch (log clamps it)
    };
    CopilotSnapshot m_copilotUndo;

    Ui::vtkWindowImage *ui;
    WorkspaceChrome *m_workspaceChrome = nullptr;   ///< shared command-bar + status-rail chrome
    QString m_windowScope;   ///< per-window product scope so this tree ignores sibling windows'
                             ///< products in the session-wide registry (see SessionDataTree).
    // Former SidebarPanel pages, migrated into the Inspector's Properties tab
    // (design #1d). Built in setupSidebar(), reparented in setupInspector().
    QPointer<QWidget> m_hiddenPageHolder;  ///< hidden container so no page is a free child of the window
    QPointer<QWidget> m_inspectorPageLayer;
    QPointer<QWidget> m_inspectorPageCatalogue;
    QPointer<QWidget> m_inspectorPageInfo;   ///< the LAYER rows of the Properties tab
    QPointer<QWidget> m_inspectorPageWcs;    ///< its WCS rows (status, axes)
    QPointer<QWidget> m_orphanToolsPage;   ///< kept alive, not shown (Analysis tab supersedes it)
    const QString filepath;
    const QString remoteBackendUrl;
    const QString remoteDatasetId;
    const QString remoteSessionId;
    const QString remoteBackendToken;
    /// The backend dataset this window shows, held until it goes: the backend
    /// closes it then, unless another window or dialog still holds it (#683).
    visivo::DatasetHolds m_datasetHolds;
    const std::array<QString, 3> remoteDatasetCtype;
    const std::array<QString, 3> remoteDatasetCunit;
    const std::array<double, 3> remoteDatasetCrval;
    const std::array<double, 3> remoteDatasetCrpix;
    const std::array<double, 3> remoteDatasetCdelt;
    QString remoteDatasetRadesys;   ///< header RADESYS, "" when absent (setSkyFrame)
    double remoteDatasetEquinox{ std::numeric_limits<double>::quiet_NaN() };   ///< header EQUINOX
    QString remoteDatasetBunit;   ///< BUNIT of the header, else the unit typed or inferred (physical value unit)
    const QString remoteDegenerateAxesSummary;
    const QString remoteWcsStatus;
    const QString remoteWcsWarningMessage;
    bool wcsDiagnosticPublished{ false };
    /// When true, the dataset is a dynamic spectrum / beamformed product
    /// (time vs. frequency). Celestial-WCS specific tools and overlays are
    /// hidden; axis labels become "Time" / "Frequency".
    bool m_dynamicSpectrumMode{ false };
    /// Sidebar cards that only make sense for celestial datasets — hidden
    /// when the viewer is switched to dynamic-spectrum mode.
    QVector<QPointer<QFrame>> m_dynspecHiddenCards;
    /// Sidebar card with time-series specific tools — only visible in
    /// dynamic-spectrum mode.
    QPointer<QFrame> m_dynspecToolsCard;
    bool remoteDisplayingPreview{ false };
    std::array<int, 2> remoteFullImageDims{ 0, 0 };
    bool transitioningToFull{ false };
    bool suspendLutEditorUpdates{ false };
    bool displayStateInitialized{ false };
    bool userAdjustedDisplayState{ false };
    int remoteLoadGeneration{ 0 };
    QPointer<LUTCustomizerDialog> lutCustomizer;
    QPointer<LutPanelDock> m_lutPanel;
    QPointer<ProfileWidget> profileWidget;
    int m_regionDialogGeneration{ 0 };
    QPointer<QCheckBox> wcsAxesCheck;
    QPointer<ReadoutLabel> hoverReadoutLabel;
    QPointer<ReadoutLabel> dataStateLabel;
    QPointer<QLabel> sanityLabel;
    QPointer<QLabel> wcsStatusLabel;
    QPointer<QLabel> catalogueInfoLabel;
    QPointer<QDockWidget> catalogueDock;
    QPointer<QTabBar> catalogueTabs;   ///< one tab per catalogue overlay
    QPointer<QTreeView> catalogueTableView;
    QPointer<CatalogueTableModel> catalogueTableModel;
    bool syncingCatalogueSelection{ false };
    QPointer<QAction> actionWcsSexagesimal;
    QPointer<QAction> actionWcsDecimal;
    QPointer<QAction> actionExtractSpectrum;
    QPointer<QAction> actionBoxRegion;
    QPointer<QAction> actionCircleRegion;
    QPointer<QAction> actionPolygonRegion;
    QPointer<QAction> actionAnnulusRegion;
    QPointer<QAction> actionPointRegion;
    QPointer<QAction> actionLineRegion;
    QPointer<QAction> actionPolylineRegion;   ///< Tools > Regions > Polyline Region (issue #494)
    QPointer<QAction> m_actPathProfile;       ///< Tools > Measure > Profile: line, polyline and path profile in one (#494, #860)
    bool m_profileArming{ false };            ///< Profile is arming its own drawing tool
    bool m_profileEndedByMode{ false };       ///< Profile went off because another mode started
    /// Tools that need sky axes or a backend copy of the file, greyed with the reason (#860).
    void refreshDataNeedGates();
    void setupSaveFitsAs();
    void saveFitsAs();
    void armProfileDrawing();
    void disarmProfileDrawing();
    void syncProfileTool();
    QPointer<QAction> m_actEstimateNoise;   ///< Tools > Regions > Estimate Noise: the image's RMS (issue #503)
    QPointer<QAction> actionLoadCatalogueOverlay;
    QPointer<QAction> actionCrossmatch;
    QPointer<QAction> actionShowCatalogueOverlay;
    QPointer<QAction> actionShowCatalogueLabels;
    QPointer<QAction> actionClearCatalogueOverlay;
    QPointer<QAction> actionClearAllCatalogueOverlays;
    QPointer<QAction> actionShowWcsAxes;
    QFutureWatcher<ImageLayerLoadResult> layerLoadWatcher;
    QFutureWatcher<ImageLayerLoadResult> remoteImageWatcher;
    QFutureWatcher<ImageLayerLoadResult> remoteFullImageWatcher;

    // ── Viewport-driven LOD (tile streaming) ────────────────────────────────
    // When the remote image has a multi-level pyramid, re-assemble only the
    // visible region at the zoom-appropriate level when the camera settles, so
    // zooming in reveals more detail than the bounded whole-image assembly.
    bool m_viewportLodEnabled{ false };   ///< true once a multi-level tiled image is loaded
    int  m_lodFullWidth{ 0 };
    int  m_lodFullHeight{ 0 };
    int  m_lodNumLevels{ 1 };
    int  m_lodTileSize{ 512 };
    int  m_lodGeneration{ 0 };            ///< bumped per request; stale replies discarded
    int  m_lodConsecutiveFailures{ 0 };   ///< bounds retry-on-failure so a dead backend isn't polled forever
    std::array<int, 5> m_lodApplied{ { -1, -1, -1, -1, -1 } };  ///< last {level,txMin,txMax,tyMin,tyMax}
    std::array<int, 5> m_lodPending{ { -1, -1, -1, -1, -1 } };  ///< signature of the in-flight request
    QTimer *m_lodSettleTimer{ nullptr };  ///< debounce camera-settle bursts
    QFutureWatcher<ImageLayerLoadResult> m_viewportLodWatcher;
    void onImageInteractionSettled();     ///< camera moved → (re)arm the debounce
    // Issue #358: the debounce follows the camera on every drawn frame, not the interactor's
    // EndInteractionEvent, which a camera reset by a key (Shift+R), a double-click zoom on a
    // catalogue source or a copilot reset never raised: the view then kept the tiles of the
    // old region. A fresh load's reset is adopted (that view is the one just loaded).
    void onImageCameraFrame();            ///< EndEvent → arm the debounce if the camera moved
    LinkedCameraSync::Pose imageCameraPose() const;
    /// Puts the camera back at a pose read earlier with imageCameraPose(); true when it moved.
    bool restoreImageCameraPose(const LinkedCameraSync::Pose &pose);
    LinkedCameraSync::Watch m_lodCameraWatch;
    // Issue #362: the WCS axis and catalogue labels are recomputed by EndEvent observers, after
    // the frame is drawn, so a frame that moved the camera (Shift+R, a zoom to a source, ...) is
    // drawn once more when the camera settles. The redraw is at the same camera: no loop.
    LinkedCameraSync::OverlayFollow m_overlayFollow;
    QTimer *m_overlayRedrawTimer{ nullptr };
    void maybeStreamViewportLod();        ///< compute visible region + level, fetch if changed
    void onViewportLodReady();            ///< apply a viewport tile assembly (camera preserved)
    // Issue #85: while the backend builds the image's averaged pyramid, tiles
    // come sampled from the file. The window asks every 2 s how far the build
    // is, shows it, and re-streams the view once the pyramid is ready.
    QTimer *m_pyramidPollTimer{ nullptr };
    QFutureWatcher<QPair<QString, double>> m_pyramidProbeWatcher;  ///< {state, progress}
    int m_pyramidProbeFailures{ 0 };   ///< probes in a row with no answer
    double m_pyramidBuildProgress{ -1.0 };   ///< shown while >= 0
    bool m_displayAveraged{ false };   ///< the master's pixels are block means (averaged tiles)
    void showImagePyramidProgress(double progress);
    void watchImagePyramid(const ImageLayerLoadResult &result);
    void probeImagePyramid();
    void onImagePyramidProbed();
    QFutureWatcher<CatalogueOverlayParseResult> m_crossmatchWatcher;  // async cross-match
    /// Set by addLayerFromBackendPath before calling addLayerImage so that the
    /// layerLoadWatcher completion slot can rename the new layer to the VLKB label.
    QString m_pendingVlkbDisplayName;
    /// What Smooth / Regrid recorded for each result file (by its backend path), until
    /// the layer made from it is in the list and the product can be bound to it (#892).
    QHash<QString, QVariantMap> m_derivedLayerParams;
    int m_derivedLayerCount{ 0 };
    QTimer statusMessageClearTimer;
    QElapsedTimer statusMessageElapsed;
    int statusMessageMinDurationMs{ 0 };
    bool persistentStatusActive{ false };
    std::unique_ptr<ImageLayerImportService> importService;

    // ── Sidebar ───────────────────────────────────────────────────────────────
    SidebarPanel *m_sidebar{ nullptr };
    QPointer<QAction> actionShowControlsSidebar;
    void setupSidebar();

    // Layout B-style top toolbar: path-pill + tag chips + Find/Command/Export.
    void setupViewerToolbar();

    // ── The mode strip ───────────────────────────────────────────────────────
    // Pan, Probe, Region, Ruler and Annotate are mutually exclusive modes, and
    // until now they were armed from the Tools menu with nothing on screen to
    // say which one was on — you found out by clicking and seeing what happened.
    // The strip is that missing state, and it is two-way: arming a mode from the
    // menu moves the strip, and moving the strip arms the mode.
    enum class ViewerMode
    {
        Pan = 0,
        Probe,
        Region,
        Ruler,
        Annotate,
    };
    /// Build the strip row under the viewer toolbar.
    void setupModeStrip();

    // ── The overlays block ───────────────────────────────────────────────────
    // What is drawn ON TOP of the image — catalogue sources, polarisation
    // vectors, the WCS grid, annotations — was switched from four places: two
    // entries in Tools, one in View, and one that did not exist at all
    // (annotations could be added and cleared, never hidden). None of them said
    // how much was up there. Four rows, four counts, one place.
    /// The live Σ / μ box in the corner of the viewport, shown while a region is
    /// being dragged. Until now the numbers arrived only when the drag ended, in
    /// a dialog — so the region was chosen blind and adjusted by repetition.
    void updateRegionReadout();
    void hideRegionReadout();
    QPointer<QLabel> m_regionReadout;
    /// "Clear Statistics" forgets a region's numbers; the live box would otherwise draw them
    /// again at once. The region it was cleared on, as it was: the box stays hidden until
    /// another region is selected, this one is moved or measured again.
    std::optional<visivo::regions::Region> m_readoutDismissed;
    /// Clear Statistics, from the Session Data row menu and from the in-view menu.
    void clearRegionStatistics(int id);
    bool regionHasStatistics(int id) const;
    /// The backend is computing the region's full-resolution statistics: on a
    /// large region that takes seconds, and the readout says so (issue #95).
    bool m_regionStatsPending{ false };

    void setupOverlaysBlock();
    /// The left dock page in the one style of both docks (#684): sections and
    /// label-column rows around the UI file's own widgets.
    void styleLayerDock();
    /// Re-read the toggles and the counts from the window's own state. Called
    /// whenever an overlay is loaded, cleared or toggled from anywhere.
    void refreshOverlaysBlock();
    // ── Overlays as rows of Session Data (#861), vtkWindowImage_SessionOverlays.cpp
    /// Connect the tree's overlay gestures (visibility, colour, activate, remove).
    void setupSessionOverlays();
    /// Write the catalogue overlay and the sets of contours into the tree.
    void refreshOverlayRows();
    void setOverlaysVisible(const QStringList &keys, bool visible);
    void showMarkMenu(const QString &key, const QStringList &keys, const QPoint &globalPos);
    void chooseOverlayColour(const QString &key);
    void removeOverlays(const QStringList &keys);
    void showOverlayMenu(const QString &key, const QPoint &globalPos);
    void activateOverlay(const QString &key);
    /// The contour set a row stands for; a target with no set when it is gone.
    visivo::contours::Target contourTargetOfKey(const QString &key) const;
    /// Take a set of contours away and free what it holds (the box and the rows).
    void removeContourSet(const visivo::contours::Target target);
    /// Colour a catalogue overlay (one colour for all its sources and labels).
    void setCatalogueOverlayColour(CatalogueOverlayLayer &layer, const QColor &colour);
    /// Show or hide the annotation actors (the toggle that was missing).
    void setAnnotationsVisible(bool visible);

    QPointer<QWidget> m_overlaysBlock;
    QPointer<QCheckBox> m_overlayCatalogue;
    QPointer<QCheckBox> m_overlayLabels;
    QPointer<QCheckBox> m_overlayPolVectors;
    QPointer<QCheckBox> m_overlayWcsGrid;
    QPointer<QCheckBox> m_overlayAnnotations;
    /// The count beside each row. QPointer, not a raw pointer: the rows are
    /// children of the block, and a refresh can be triggered while the window is
    /// coming down.
    QHash<QCheckBox *, QPointer<QLabel>> m_overlayCounts;
    bool m_annotationsVisible{ true };
    bool m_syncingOverlays{ false };
    /// Arm the mode the user picked on the strip.
    void applyViewerMode(ViewerMode mode);
    /// Move the strip to whatever the window is actually doing. Called from
    /// every place that changes a mode, whichever surface started it.
    void syncModeStrip();
    /// Esc is the tool's only while one is armed and no text field has the focus.
    void updateEscapeShortcut();
    /// The ONE group of every action that takes the pointer (#947): region shapes, the Pixel
    /// Probe, Ruler, Angle, annotation placing and the VLKB picks. Arming one unchecks the
    /// one before; the strip and the Inspector buttons follow its checked state.
    QPointer<QActionGroup> m_pointerGroup;
    /// The tool that has the pointer now, for its hint and its Esc (None: nothing armed).
    /// The first of these is the one the next click goes to.
    bool armedPointerTool(visivo::PointerTool *tool) const;
    /// Whether a tool that owns the next click is armed (the probe does not count): a drawing
    /// tool, a ruler or angle, a note being placed. A double-click or right click on a note or
    /// a measurement is theirs only while none is.
    bool annotationOwnsPointer() const;
    /// A press that hit only the inside of a region, with a tool armed that draws from the press.
    bool drawingStartsInside(const visivo::regions::Hit &hit) const;
    /// The mode the window is in right now, read from the modes themselves —
    /// there is no separate copy of this state to fall out of step.
    ViewerMode currentViewerMode() const;

    QPointer<SegmentedToggle> m_modeStrip;
    /// Box / Circle / Polygon / Annulus — shown only while Region is armed.
    QPointer<SegmentedToggle> m_regionShapeStrip;
    QPointer<QLabel> m_modeHint;   ///< an ElidedLabel
    /// The "Mode" text before the strips; setupModeStrip builds them and the hint,
    /// buildPanelsChrome puts them in the pane toolbar.
    QPointer<QLabel> m_modeLabel;
    /// The shape to arm when Region is chosen on the strip: whichever was used
    /// last, so the choice survives leaving the mode and coming back.
    RegionMode m_lastRegionShape{ RegionMode::Box };
    /// Guard against the strip and the actions driving each other in circles.
    bool m_syncingModeStrip{ false };

    /// Populate the right Inspector shell (Properties/Analysis). The image is a
    /// single-view window, so pane-layout and Linked are disabled.
    void setupInspector();
    /// Reparent any stray direct-child widget of the window (not central/dock/
    /// toolbar/menu/status) into the hidden holder so it can't paint at (0,0).
    void parkOrphanDirectChildren();

    // Opens a non-modal dialog showing the FITS header cards for `filepath`.
    // Triggered by the primary tag chip in the viewer toolbar.
    void showFitsHeaderDialog();

    // Renderer
    vtkNew<vtkLegendScaleActorWCS> legendWCS;
    vtkNew<vtkAxisActor2D> overlayXAxis;
    vtkNew<vtkAxisActor2D> overlayYAxis;
    vtkNew<vtkTextActor> overlayXTitleActor;
    vtkNew<vtkTextActor> overlayYTitleActor;
    std::vector<vtkSmartPointer<vtkTextActor>> overlayXTickActors;
    std::vector<vtkSmartPointer<vtkTextActor>> overlayYTickActors;
    vtkNew<vtkTextActor> m_loadingActor;
    ColourBarColumn *barColumn{ nullptr };   ///< the strip beside the image (#682)
    LutColourBar *colourBar{ nullptr };      ///< the one colour bar, in that strip
    /// The colour ranges of every layer, as the bar's label room is made of them (#855).
    QList<std::pair<double, double>> layerLabelRanges() const;
    /// Asks the bar to re-read them when a layer was added, removed or rescaled; at most once
    /// per turn of the event loop, and only when they changed.
    void refreshBarLabelRoom();
    QList<std::pair<double, double>> m_barLabelRanges;
    bool m_barLabelRoomPending{ false };
    bool showWcsAxes{ true };
    bool probeModeActive{ false };
    vtkSmartPointer<vtkActor> m_beamActor;

    // Contour overlay — same pipeline as the cube viewer: vtkFlyingEdges2D
    // connected to the master layer, with Level/Lower/Upper controls in the
    // sidebar's CONTOURS section. Also supports external FITS overlays.
    QPointer<QAction> m_actToggleContours;
    QPointer<QAction> m_actLoadExternalContour;
    QPointer<QAction> m_actClearAllContours;
    QPointer<QAction> m_actExportContours;
    QPointer<QAction> m_actFilterFits;
    QPointer<QAction> m_actExportToWorkspace;
    QPointer<QAction> m_actExportRegions;
    QPointer<QAction> m_actImportRegions;
    /// The image's own contours: a pipeline on the master image (ContourLayer),
    /// drawn with the settings of Inspector > Parameters.
    std::unique_ptr<ContourLayer> m_contourLayer;
    bool                     m_contoursVisible{ false };
    /// The image's own contours were turned on at least once (#883): until then the
    /// layer holds the image but has drawn nothing, and Session Data lists no row.
    bool                     m_contoursStarted{ false };
    /// True when the contour layer still points at stale data (placeholder
    /// or a previous master image). `setupContourPipeline()` clears it.
    /// Used so we can defer the expensive scalar-range read until the
    /// user actually asks for contours, instead of paying its 10-20 s cost
    /// on every preview->full swap of a large image.
    bool                     m_contourPipelineDirty{ true };
    /// True once the user has typed a bound. Until then the bounds follow the
    /// image's scalar range on every pipeline rebuild (there is one after each
    /// preview -> full swap); afterwards the user's numbers are kept.
    bool                     m_contourBoundsUserSet{ false };
    void setupContourPipeline();
    void setContoursVisible(bool vis);
    /// The layer the contour panel edits: the image's own, or the set of another
    /// layer or file picked in the panel's "Contours of" box. Null when that is a
    /// layer that has no set yet.
    ContourLayer *editedContourLayer();
    /// The line of the "Contours of" box that is picked, or null.
    const visivo::contours::Target *editedContourTarget() const;
    /// The image's own contour layer, made on first use.
    ContourLayer *ownContourLayer();
    /// The pixels a contour layer draws: the master image's or an external file's.
    vtkImageData *contourDataOf(const ContourLayer *layer) const;
    /// A change in the panel: apply it to the edited layer and show why nothing
    /// is drawn, if so.
    void onContourPanelChanged();
    /// Fill the noise of the edited layer's settings: from the backend's
    /// estimate of the whole image for the image's own contours (the number
    /// Tools > Regions > Estimate Noise reports), from the pixels otherwise.
    void estimateContourNoise();
    /// Save the contours of the edited layer as a ds9 file or a vertex table.
    void exportContours();
    /// Sky size of one pixel of the image in arcsec; 0 when unknown.
    double contourArcsecPerPixel() const;
    /// The CONTOURS block of the Inspector's Parameters tab: the shared
    /// contour panel, the layer picker and the export button.
    QWidget *buildContourControlsBlock();
    /// Built once, parked hidden, mounted in the Inspector's Parameters tab for
    /// as long as the contour tool is on.
    QPointer<QWidget> m_contourSettingsBlock;
    /// The same widget as the cube window's (ContourToolBlock): the "Contours
    /// of" box (what it lists is in ContourSets.h) and the settings panel.
    QPointer<ContourToolBlock> m_contourBlock;
    QPointer<ContourSettingsPanel> m_contourPanel;   ///< m_contourBlock's panel
    /// Same for the polarisation-vector overlay: grid step, SNR threshold and
    /// length scale, shown while the vectors are on.
    QWidget *buildPolVectorSettingsBlock();
    QPointer<QWidget> m_polVecSettingsBlock;
    /// Band filter of the catalogue overlay, rebuilt whenever the band set
    /// changes and mounted as that tool's settings.
    QPointer<QWidget> m_vlkbBandContent;
    QHash<QRgb, QIcon> m_bandSwatchIcons;   ///< one icon per band colour, reused by every rebuild
    /// Tools whose settings are currently claimable, most recently switched on
    /// LAST. Turning one off must hand the panel back to whichever is still on,
    /// not blank it: contours on, vectors on, vectors off used to leave the
    /// contours running with no way to change their levels.
    ToolSettingsStack m_toolSettings{ [this]() { return m_workspaceChrome; } };
    void claimToolSettings(const QString &toolName, QWidget *settings);
    void releaseToolSettings(const QString &toolName);
    void refreshToolSettingsPanel(bool reveal);
    /// Mount a tool's parameter block in the Inspector's Parameters tab, or open
    /// it as a small tool window when the window has no Inspector; the same two
    /// helpers as the cube window's (#685).
    void mountToolBlock(const QString &toolName, QWidget *block);
    void unmountToolBlock(const QString &toolName, QWidget *block);

    // The contour sets other than the image's own: those of other FITS files and
    // those of the other image layers (#578).
    struct ExternalContourLayer {
        QString label;
        /// The layer the set is drawn from; null for a FITS file. A weak pointer
        /// because the layer's actor is what tells that it was removed.
        vtkWeakPointer<vtkImageSlice> source;
        bool fromLayer{ false };   ///< a layer's set (source says which layer)
        std::shared_ptr<ContourLayer> layer;
        vtkSmartPointer<vtkImageData> data;   ///< kept: the layer's input, and its noise
        QString note;                         ///< why its levels are not the usual ones
    };
    QVector<ExternalContourLayer> m_externalContourLayers;
    void addExternalContours();
    /// What the panel says about @p layer: why the levels of an external file are
    /// not the usual ones, and what the layer reports itself (ContourLayer::problem).
    QString noteOfContourLayer(const ContourLayer *layer) const;
    /// Draws the contours of a layer already aligned to the master (issue #500),
    /// with the levels and style of the contour panel (3, 5, 10, 20 sigma to start).
    void applyExternalContours(const QString &label, const ImageLayerLoadResult &result);
    /// Rebuild the panel's "Contours of" box from the layers and sets there are,
    /// dropping the sets of layers that were removed. It stays on what it stood
    /// on, so that it does not jump while the panel is being used.
    void refreshContourTargets(bool standOnImage = false);
    /// The sets as ContourSets.h sees them, and taking away those of layers that
    /// are gone.
    QVector<visivo::contours::SetInfo> contourSetInfos() const;
    void dropStaleContourSets();
    /// Show the picked set's settings in the panel, enable what applies to it.
    void showEditedContourSet();
    /// The box follows the layer list: stand on the selected layer's line.
    void followLayerForContours();
    /// "Show contours": the picked set on or off. A layer that has no set yet
    /// gets one, with the usual starting levels.
    void setEditedContoursShown(bool on);
    /// Delete the picked set alone (the image's own is reset).
    void deleteEditedContourSet();
    /// Start the contours of layer @p row, shown over the others.
    void addLayerContours(int row);
    /// The contour layer of what @p data is, placed as the layer is on screen.
    std::shared_ptr<ContourLayer> makePlacedContourLayer(vtkImageData *data,
                                                         vtkTransform *transform,
                                                         visivo::contours::Settings *settings,
                                                         QString *note, QString *problem);
    /// Take off the Parameters tab what is left of the contour tool once no set
    /// is on.
    void releaseContourToolIfIdle();
    void clearAllContours();
    RegionMode regionMode{ RegionMode::None };
    bool useSexagesimalWcsFormat{ false };
    bool wcsFormatExplicitlyChosen{ false };
    bool wcsOverlayInitialized{ false };
    bool probeFrozen{ false };
    bool probeValid{ false };
    bool regionDragging{ false };
    bool regionValid{ false };
    bool largeImageModeActive{ false };
    bool suspendHeavyOverlayUpdates{ false };
    bool ignoreNextPolygonRelease{ false };
    std::array<int, 2> probeVoxel{ -1, -1 };
    // Full-resolution pixel coordinate of the probe (== displayed voxel × spacing);
    // drives the readout + change-detection so coordinates update at full-res
    // granularity even when the displayed image is decimated (LOD).
    std::array<int, 2> m_probeFullPixel{ -1, -1 };
    std::array<int, 2> regionAnchorVoxel{ -1, -1 };
    std::array<int, 2> regionCurrentVoxel{ -1, -1 };
    /// The press and the cursor in source pixels, not rounded to a displayed
    /// voxel: a point or a line drawn on a decimated image keeps its position
    /// at the pixel (issue #503).
    std::array<double, 2> regionAnchorWorld{ 0.0, 0.0 };
    /// Where the drag of the draft began, on screen: a press and release on the spot is no region.
    std::array<int, 2> regionPressDisplay{ 0, 0 };
    CubeRegionGeom::OutsidePress m_regionOutsidePress;   ///< see noteRegionPressOutsideData
    std::array<double, 2> regionCurrentWorld{ 0.0, 0.0 };
    std::vector<std::array<int, 2>> regionPolygonVertices;
    std::vector<std::array<double, 2>> savedLinearDisplayRanges;
    /// The catalogue overlays of the image (#889), in the order they were loaded. Each
    /// is its own row of Session Data and its own tab of the Catalogue table; what the
    /// table, the Tools entries and the Inspector block act on is the active one.
    std::vector<std::unique_ptr<CatalogueOverlayLayer>> m_catalogueLayers;
    int m_activeCatalogueId{ -1 };
    int m_nextCatalogueId{ 1 };
    /// Where the pointer, the camera and the overlays were when the last hover pick at
    /// render time found nothing: until one changes, picking again finds nothing again.
    std::array<double, 6> m_cataloguePickStamp{ std::numeric_limits<double>::quiet_NaN() };
    /// True while a selection change originated in the table, so the sync back
    /// does not scroll the view the user is clicking in.
    bool m_catalogueSelectionFromTable{ false };
    void toggleVlkbBand(const QString &band, bool visible);   ///< show/hide a band's sources
    void ensureVlkbBandPanel(bool reveal = false);                          ///< the Inspector block: a row per present band
    /// The Catalogue overlay block of the Inspector's Parameters tab, for the active overlay.
    void refreshCatalogueSettings();
    double regionAnnulusInnerRadius{ 0.0 };
    std::array<double, 4> lastOverlayVisibleBounds{ std::numeric_limits<double>::quiet_NaN(),
                                                    std::numeric_limits<double>::quiet_NaN(),
                                                    std::numeric_limits<double>::quiet_NaN(),
                                                    std::numeric_limits<double>::quiet_NaN() };
    std::array<int, 2> lastOverlayViewportSize{ -1, -1 };
    unsigned long lastOverlayCameraMTime{ 0 };
    /// The reference (master) layer's image the axes were last read for: a new
    /// one, or the same one reloaded, redraws them.
    const void *lastOverlayImage{ nullptr };
    unsigned long lastOverlayImageMTime{ 0 };
    double lastOverlayXAxisPx{ 0.0 };   ///< x axis length the labels were thinned for
    int lastOverlayYStride{ 1 };        ///< every n-th y label drawn (0: none), for a short view (#916)
    /// Width of the left gutter the y labels and title fit in, as last measured;
    /// drawn within the viewport's limits (visivo::yAxisGutterUsed).
    double wcsLeftGutter{ 136.0 };
    /// Width of the right margin the last x tick label fits in, as last measured; used
    /// only in the panel layouts, whose renderer viewports clip it (#776).
    double wcsRightGutter{ 34.0 };
    /// The room the WCS axes take inside a renderer viewport of @p size pixels (the y labels,
    /// the x labels and titles, the margins): the one the axes are laid along, so what is
    /// fitted inside it stays inside them.
    CubeGeom::ImageGutter wcsGutter(const int size[2]) const;
    /// What the axes draw beyond the picture (device px), as the overlay last placed it: the plot
    /// block of a panel is centred on this, not on the room the gutter keeps (#846).
    struct WcsDrawn
    {
        double left{ 0.0 };
        double bottom{ 0.0 };
        double top{ 0.0 };
    };
    WcsDrawn m_wcsDrawn;
    /// The catalogue outlines are kept inside the frame the axes are drawn along (#916): four
    /// planes shared by every overlay's mappers, moved with the axes. Off (null planes) while
    /// the axes are not drawn, and in the panels, whose viewports clip already.
    vtkSmartPointer<vtkPlaneCollection> m_catalogueClip;
    bool m_catalogueClipOn{ false };
    void clipCatalogueOverlays(const std::array<double, 4> *worldFrame);
    /// A frame is already asked for after the view was resized (#916).
    bool m_wcsResizeRenderQueued{ false };
    /// Frames the images inside the WCS axes, by the rule of the cube's 2-D panes
    /// (CubeGeom::fitBoundsInGutter), and remembers the camera it set.
    void fitImageView();
    /// fitImageView() again when the plot moved (a resize, wider axis labels) under a camera
    /// still where the last fit left it; a view the user zoomed or panned stays. Returns
    /// whether it did.
    bool refitImageViewIfUntouched();
    /// The "r" key (issue #1076): the whole picture inside the axes again, in the panels too.
    /// The user's move, so linked views follow it.
    void resetImageView();
    /// Widens @p bounds, those of the layers' actors, to the whole grid of a tiled image.
    void coverWholeImage(double bounds[6]) const;
    /// Takes "r" before the interactor style, whichever one is on (VTK's own "r" frames the
    /// whole window, under the axes).
    bool onImageChar(vtkObject *caller, unsigned long event, void *callData);
    LinkedCameraSync::Pose m_fittedPose;   ///< what the last fitImageView() set
    void noteWcsDrawn(double left, double bottom, double top);
    void applyYTickStride();
    int wcsGutterPasses{ 0 };           ///< nested redraws after the gutter grew
    int lastRenderedWcsFrame{ std::numeric_limits<int>::min() };
    int lastRenderedWcsFormat{ -1 };
    vtkNew<vtkLineSource> probeHorizontalLine;
    vtkNew<vtkLineSource> probeVerticalLine;
    vtkNew<vtkActor> probeHorizontalActor;
    vtkNew<vtkActor> probeVerticalActor;
    vtkNew<vtkLineSource> regionTopLine;
    vtkNew<vtkLineSource> regionBottomLine;
    vtkNew<vtkLineSource> regionLeftLine;
    vtkNew<vtkLineSource> regionRightLine;
    vtkNew<vtkActor> regionTopActor;
    vtkNew<vtkActor> regionBottomActor;
    vtkNew<vtkActor> regionLeftActor;
    vtkNew<vtkActor> regionRightActor;
    vtkNew<vtkRegularPolygonSource> regionCircleSource;
    vtkNew<vtkActor> regionCircleActor;
    vtkNew<vtkRegularPolygonSource> regionAnnulusOuterSource;
    vtkNew<vtkRegularPolygonSource> regionAnnulusInnerSource;
    vtkNew<vtkActor> regionAnnulusOuterActor;
    vtkNew<vtkActor> regionAnnulusInnerActor;
    vtkNew<vtkPoints> regionAnnulusFillPoints;
    vtkNew<vtkCellArray> regionAnnulusFillCells;
    vtkNew<vtkPolyData> regionAnnulusFillData;
    vtkNew<vtkActor> regionAnnulusFillActor;
    vtkNew<vtkPoints> regionPolygonPoints;
    vtkNew<vtkCellArray> regionPolygonCells;
    vtkNew<vtkPolyData> regionPolygonData;
    vtkNew<vtkActor> regionPolygonActor;
    vtkNew<vtkPolyData> regionPolygonFillData;
    vtkNew<vtkActor> regionPolygonFillActor;
    void setupRenderer();
    void mouseCallback();
    bool updateProbeFromDisplayPosition(int displayX, int displayY);
    void refreshProbeOverlay();
    void clearProbe();
    void updateProbeProfile();
    void updateWcsOverlay();
    void setWcsOverlayVisible(bool visible);
    void ensureOverlayTickActors(vtkRenderer *renderer);
    void invalidateWcsOverlayCache();
    void applyDefaultWcsFormatForSelectedFrame();
    void applyInitialAutoscale(vtkImageData *imageData, vtkLookupTable *lut, const char *context);
    void requestWcsOverlayRender();
    void refreshWcsOverlayImmediately();
    void updateWcsStatusIndicator();
    void updateDataStatePanel();
    void updateSanityPanel();
    QString currentWcsFrameLabel() const;
    void setRegionMode(RegionMode mode, bool active);
    bool updateRegionFromDisplayPosition(int displayX, int displayY);
    /// The point in the base image's displayed voxels; nothing without an image or a view.
    std::optional<CubeRegionGeom::ViewPoint> regionViewPoint(int displayX, int displayY,
                                                             double *world = nullptr) const;
    /// A press outside the data with a region tool armed (#1115): said at once for a
    /// click tool, kept until the release for a drag one.
    void noteRegionPressOutsideData(int displayX, int displayY);
    void refreshRegionOverlay();
    void clearRegion();
    /// Statistics of region `id` of the list (the selected one by default).
    void analyzeRegion(int id = -1);
    /// The values along a line or polyline region, from the file (issues #503,
    /// #494): the shared Profile Along Path tool, at the width set in its panel.
    void analyzeLineRegion(const visivo::regions::Region &line);
    /// Tools > Regions > Profile Along Path: the tool, its action, its Inspector page.
    void setupPathProfile();
    /// What the page says about the selected path, and whether Measure may run.
    void refreshPathProfile();
    /// The "PV in linked cube" button: needs a cube in the Link Views group (#858).
    void refreshPathProfilePv();
    /// Whether a PV can be cut in the linked cubes now, and why not.
    CommandGate::Gate pvInLinkedCubeGate() const;
    QPointer<PathProfileTool> m_pathProfile;
    int m_noiseGeneration{ 0 };   ///< supersedes an estimate still running
    /// Tools > Regions > Estimate Noise: the RMS of the image over its source-free
    /// pixels, from the background regions or automatically (issue #503).
    void estimateImageNoise();
    /// The sky position of source pixel (x, y) as the probe readout formats it,
    /// or empty without celestial axes.
    QString worldLabelAtPixel(double x, double y) const;
    // Region export (CRTF / DS9) — save the regions of the list, all or the
    // selected one. Loading region files (incl. CRTF) is handled by
    // loadCatalogueOverlay (single loader).
    void exportRegionsToFile();
    /// Tools ▸ Regions ▸ Import Region (issue #342): a region file read by the
    /// backend with this image's WCS into the list (RegionImport.h); @p path
    /// skips the file dialog.
    void importRegionsFromFile(const QString &path = QString(), const QString &note = QString());

    // ── The region list (issue #341) ─────────────────────────────────────────
    // Regions drawn, restored or typed in are kept in m_regions, in full-
    // resolution 0-based pixels, until the user deletes them. The plain region
    // members above (regionMode, regionAnchorVoxel, …) are now only the region
    // being DRAWN; once finished it joins the list and those are cleared.
    visivo::regions::RegionList m_regions;
    /// The ids the list held at its last change: the ones missing now were
    /// deleted, and their measurements go with them (releaseStatsOfRemovedRegions).
    QSet<int> m_regionIdsSeen;
    struct RegionDrag
    {
        bool active{ false };
        int id{ -1 };
        visivo::regions::Hit hit;
        visivo::regions::Vec2 start{ 0.0, 0.0 };
        visivo::regions::Region original;
        /// The other rings of a multi-radius annulus, as they were: a move
        /// carries them along (RegionList::ringGroup).
        std::vector<visivo::regions::Region> companions;
    };
    RegionDrag m_regionDrag;
    vtkSmartPointer<vtkCallbackCommand> m_regionEditCommand;
    double m_regionKnobOffset{ 1.0 };   ///< rotation knob distance last drawn (image pixels)
    RegionListOverlay m_regionOverlay;   ///< draws the list (shared with the cube viewer)
    QPointer<RegionPropertiesBlock> m_regionPropertiesBlock;
    /// The Regions node of Session Data (#388); made on the first change of
    /// the list once the dock is there.
    QPointer<RegionSessionController> m_regionSession;
    void refreshRegionSession();
    QAction *m_actRegionProperties{ nullptr };
    QAction *m_actDeleteRegion{ nullptr };
    QAction *m_actUndoRegion{ nullptr };
    QAction *m_actRedoRegion{ nullptr };
    QAction *m_actHiDistance{ nullptr };   ///< Tools ▸ Regions ▸ HI Mass (issues #401, #863)
    QPointer<HiMassBlock> m_hiMassBlock;   ///< its distance, in the Inspector while the tool is on
    void setHiMassToolOn(bool on);
    /// Greys HI Mass unless the map shown is an HI flux, and tells the block which.
    void refreshHiMassGate();
    QAction *m_actAnalyseRegion{ nullptr };
    void setupRegionList(vtkRenderer *renderer);
    void setupRegionListActions();
    /// The displayed image's voxel grid: displayed voxel → full-resolution pixel.
    visivo::DisplayGrid displayGrid() const;
    /// The region being drawn, as a list region (full-resolution pixels).
    std::optional<visivo::regions::Region> draftRegion() const;
    /// The finished draft joins the list and is selected; the draft is cleared.
    int commitDraftRegion();
    /// Redraw the list, refresh the readout, the Region Properties block and the
    /// actions after any change to it.
    void onRegionListChanged();
    void refreshRegionListOverlay();

public:
    // ── Link Views with a cube window (issue #522, vtkWindowImage_LinkCube.cpp) ──
    // The image joins the cube viewers' Link Views group as a peer of another
    // kind: its pan and zoom and the cube slice's follow each other by sky
    // centre and angular scale (AstroUtils::matchView, whatever the two grids),
    // the cursor of one is a crosshair in the other, regions and a PV path drawn
    // here go to the cube. Both windows must have Link Views on.
    /// The image windows that have Link Views on (the peers a cube window reaches).
    static QList<QPointer<vtkWindowImage>> linkedPeers();
    /// Every open image window, linked or not: a cube's Link Views needs a target.
    static int openCount();
    /// A window opened or closed: re-gate Link Views on every image window.
    static void refreshLinkTargets();
    /// The context of this window's dataset for the region routes.
    visivo::regions::ExportContext regionContext() const;
    /// A cube's view, in its own pixels (@p from is its sky), on this image.
    void applyLinkedView(AstroUtils &from, const AstroUtils::View &view);
    /// The cursor of a cube, at pixel (px, py) of @p from, as a crosshair here.
    void showLinkedCursor(AstroUtils &from, double px, double py);
    void hideLinkedCursor();
    /// Regions read from a file or sent from a cube: put in the list as one change.
    void applyImportedRegions(const visivo::regions::ImportResult &result);
    /// This image's sky; null without a celestial WCS.
    AstroUtils *linkSky();

private:
    static LinkedWindowRegistry<vtkWindowImage> s_registry;
    void setLinkViews(bool on);
    void setupLinkCubeActions();
    void refreshLinkCubeActions();
    /// After every frame: send the view to the linked cubes when the user moved it.
    void onLinkedCameraFrame();
    void broadcastLinkedView();
    /// The cursor at display position (x, y), to the linked cubes.
    void sendLinkedCursor(int displayX, int displayY);
    void sendRegionsToCubes(bool selectedOnly);
    /// Cut a PV along the selected line in every linked cube.
    void extractPvInCubes();
    bool m_linkViews{ false };
    bool m_applyingLinkedView{ false };
    mutable LinkedDatasetSky m_linkSky;
    SkyCursorOverlay m_linkCursor;
    QElapsedTimer m_linkCursorClock;
    LinkedCameraSync::Tracker m_linkCameraTracker;
    QPointer<QAction> m_actLinkViews;
    bool m_linkedButtonBound{ false };
    /// The Linked button of the pane toolbar follows Link Views (issue #860).
    void bindLinkedButton();
    QPointer<QAction> m_actSendSelectedRegion;
    QPointer<QAction> m_actSendAllRegions;
    QPointer<QAction> m_actExtractPvInCube;
    void onRegionCameraChanged();
    /// Image pixels per screen pixel at the current zoom (for pick tolerances).
    double worldPerDisplayPixel() const;
    /// The same, or @p fallback when the view cannot be converted (0: unknown, for a request).
    double worldPerDisplayPixelOr(double fallback) const;
    bool displayToWorld(int displayX, int displayY, visivo::regions::Vec2 *world) const;
    /// Display -> world through the given panel's own camera (never a shared
    /// coordinate: vtkCoordinate would use its stored viewport instead).
    static bool displayToWorldIn(vtkRenderer *renderer, double displayX, double displayY,
                                 double world[3]);
    static void regionEditCallback(vtkObject *caller, unsigned long eventId, void *clientData,
                                   void *callData);
    /// A mouse event that selects, moves or edits a region of the list.
    /// True when it was consumed (the camera and the drawing tools never see it).
    bool handleRegionEditEvent(unsigned long eventId);
    bool regionEditingAllowed() const;
    /// @p at is where the click was, in world pixels: a line gets and loses vertices there.
    void showRegionContextMenu(int id, const visivo::regions::Vec2 &at = { 0.0, 0.0 });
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
    void deleteSelectedRegion();
    /// A ruler or angle measurement is on the image: Delete takes it when no region is selected.
    bool measurementDeletable() const;
    /// Enable Delete when a visible region is selected or a measurement is shown.
    void updateDeleteAction();
    void undoRegionEdit();
    void redoRegionEdit();
    bool finalizePolygonRegion();
    void updateLargeImageMode(vtkImageData *imageData, const char *context);
    void loadCatalogueOverlay();
    void crossmatchCatalogue();          // query an external catalogue over the image footprint
    void onCrossmatchReady();            // display the async cross-match result as an overlay
    /// Project and show a parsed catalogue as an overlay of its own; null when nothing landed.
    CatalogueOverlayLayer *applyCatalogueOverlayResult(const CatalogueOverlayParseResult &parsed);
    /// Clear Catalogue Overlay: the active overlay; and the whole list (#889).
    void clearCatalogueOverlay();
    void clearAllCatalogueOverlays();
    // ── Several catalogue overlays (#889) ────────────────────────────────────
    bool hasCatalogueOverlays() const { return !m_catalogueLayers.empty(); }
    CatalogueOverlayLayer *activeCatalogue() const;
    CatalogueOverlayLayer *catalogueLayerById(int id) const;
    CatalogueOverlayLayer *catalogueLayerOfKey(const QString &key) const;
    /// The overlay the table, the Tools entries and the Inspector block are about.
    void setActiveCatalogue(int id);
    /// Put a finished overlay on the first renderer. One of the same name is what a new
    /// load replaces (same row, same colour, same visibility): VLKB sources queried
    /// again do not pile up a copy. Returns the overlay now in the list.
    CatalogueOverlayLayer *installCatalogueLayer(std::unique_ptr<CatalogueOverlayLayer> layer);
    /// Take one overlay off the image and free what it holds, the table tab and row too.
    void removeCatalogueLayer(int id);
    void setCatalogueLayerVisible(CatalogueOverlayLayer &layer, bool visible);
    void setCatalogueLayerLabels(CatalogueOverlayLayer &layer, bool on);
    /// Keep only @p keep drawn, hide @p hide, or show everything again (#950). Hidden sources
    /// stay in the table (greyed) and the export; they are not drawn, picked or in the figure.
    void showOnlyCatalogueSources(CatalogueOverlayLayer &layer, const QSet<int> &keep);
    void hideCatalogueSources(CatalogueOverlayLayer &layer, const QSet<int> &hide);
    void showAllCatalogueSources(CatalogueOverlayLayer &layer);
    /// Redraw, relabel and recount after the hidden sources of an overlay changed.
    void catalogueHiddenSourcesChanged(CatalogueOverlayLayer &layer);
    /// Cmd-click on the image: add the source to (or take it from) the picked set.
    void toggleMarkedCatalogueSource(CatalogueOverlayLayer &layer, int index);
    /// Forget the sources picked together in every overlay but @p except (null: all).
    void clearMarkedCatalogueSources(const CatalogueOverlayLayer *except);
    /// Select, in the table, the rows of the sources picked together.
    void selectMarkedCatalogueRows();
    /// The entries behind the rows selected in the table.
    QSet<int> tableSelectedCatalogueEntries() const;
    /// Tools / OVERLAYS-block toggles follow the active overlay.
    void syncCatalogueActions();
    /// The table's tab bar: one tab per overlay.
    void refreshCatalogueTabs();
    /// The table lets go of the entries it reads (before they are freed), without the
    /// reset counting as the user clearing the selection.
    void detachCatalogueTable();
    /// Pick the colour of an overlay or of a VLKB band: one call, in one place.
    QColor askOverlayColour(const QColor &initial, const QString &title);
    /// Colours of the VLKB bands: the user's, remembered across sessions (#887).
    void setVlkbBandColour(const QString &band, const QColor &colour);
    void resetVlkbBandColours();
    /// Apply the band colours to every overlay that is drawn by band.
    void applyVlkbBandColours();
    void rebuildCatalogueOverlay(CatalogueOverlayLayer &layer);
    void updateCatalogueOverlayLabels();
    void refreshCatalogueOverlayInteraction(int displayX, int displayY, bool fromClick);
    /// The source nearest to a display position among the overlays that are shown,
    /// with the overlay it belongs to; null and -1 when none is within reach.
    struct CataloguePick
    {
        CatalogueOverlayLayer *layer{ nullptr };
        int index{ -1 };
    };
    CataloguePick pickCatalogueSource(int displayX, int displayY, vtkRenderer *renderer,
                                      double *distancePx = nullptr) const;
    /// The selected source and its overlay (the active one first); null when none is.
    CataloguePick selectedCatalogueSource() const;
    int catalogueSourceIndexNearDisplayPosition(const CatalogueOverlayLayer &layer, int displayX,
                                                int displayY, vtkRenderer *renderer,
                                                double *distancePx = nullptr) const;
    void rebuildCatalogueHighlightOverlay(const CatalogueOverlayLayer &layer, vtkPoints *points,
                                          vtkCellArray *cells, vtkPolyData *data, int sourceIndex);
    void updateCatalogueInfoPanel();
    QString catalogueSourceSummary(const CatalogueOverlayLayer &layer, int sourceIndex) const;
    void ensureCatalogueDock();
    void refreshCatalogueTable();
    /// A source of the active overlay (the table's click).
    void setSelectedCatalogueSourceIndex(int index);
    /// A source of any overlay; null clears the selection. It becomes the active overlay.
    void selectCatalogueSource(CatalogueOverlayLayer *layer, int index);
    void centerViewOnCatalogueSource(const CatalogueOverlayLayer &layer, int index,
                                     double zoomFactor = 2.5);
    bool catalogueWorldToPixel(double raDeg, double decDeg, std::array<double, 2> &pixel) const;
    QString selectedFrameAxisTitle(int axis) const;

    // ── VLKB catalogue overlays (compact sources / filaments over the footprint) ──
    void overlayVlkbSources();     ///< btnSources — band-merged compact sources (+ band picker)
    void overlayVlkbFilaments();   ///< btnFilaments — filament outlines as polylines
    void overlayVlkbBubbles();     ///< bubble outlines as closed polylines
    /// Tools ▸ VLKB Catalogue Query… — the legacy's query composer, prefilled
    /// with this image's own Galactic footprint.
    void openVlkbQueryComposer();
    void onVlkbCatalogueReady();   ///< project the raw Galactic result → overlay
    /// Project a Galactic (glon,glat) position to full-res image pixels via the
    /// window's WCS (handles a non-Galactic native frame by converting first).
    bool galacticToImagePixel(double glon, double glat, std::array<double, 2> &pixel) const;
    /// Galactic bounding box (deg) of the current image footprint, for the query.
public:
    /// Outline the sky polygon of an inventory dataset on this image.
    ///
    /// `skyCorners` are native-frame (Galactic, for VLKB) degrees. Projected
    /// with the same call the catalogue overlay uses, so the outline lands in
    /// the same place its sources do — which matters because Hi-GAL cutouts are
    /// CAR and a gnomonic projection would put it somewhere else.
    void showInventoryFootprint(const QVector<QPointF> &skyCorners);
    /// Remove it (a branch row selected, or the inventory closed).
    void clearInventoryFootprint();

protected:
    bool imageGalacticFootprint(double &glonMin, double &glonMax,
                                double &glatMin, double &glatMax) const;
    /// The query's answer is held by pointer: the future keeps whatever it returned until the
    /// next query, and for a band-merged catalogue that is every column of every row. The
    /// handler moves the payload out and leaves the future holding an empty one.
    QFutureWatcher<std::shared_ptr<VlkbCatalogueRaw>> m_vlkbCatWatcher;
    /// Progress of the VLKB query: a strip in the status bar with Cancel, never a modal.
    ToolRun *m_vlkbRun{ nullptr };
    quint64 m_vlkbRunId{ 0 };
    void beginVlkbRun(const QString &what);
    /// Which VLKB catalogue the pending query is for. Sources are ellipses;
    /// filaments and bubbles are both contours, and differ only in the table
    /// they come from and in whether the contour closes.
    enum class VlkbOverlayKind
    {
        Sources,
        Filaments,
        Bubbles,
    };
    VlkbOverlayKind m_vlkbCatKind{ VlkbOverlayKind::Sources };
    /// True for the two contour catalogues — the shape the pending result carries.
    bool vlkbCatIsContour() const { return m_vlkbCatKind != VlkbOverlayKind::Sources; }
    static QString vlkbCatalogueNoun(VlkbOverlayKind kind);
    // Rubber-band region select: drag a rectangle to query only that area (like the
    // legacy client); a click without a drag falls back to the whole image footprint.
    void beginVlkbRegionSelect(VlkbOverlayKind kind);
    /// @p immediate: not from the release that ended the drag, so a pick of another kind may be
    /// armed right after (turned off by its button, Esc or another tool).
    void endVlkbRegionSelect(bool immediate = false);
    /// The pick buttons are checked while the pick is armed: off again when nothing is armed.
    void releaseVlkbPickIfNotArmed();
    void makeVlkbPickAction(QAction *action, void (vtkWindowImage::*arm)());
    void onVlkbSelectPress();
    void onVlkbSelectMove();
    void onVlkbSelectRelease();
    void runVlkbCatalogueQuery(double glonMin, double glonMax, double glatMin, double glatMax);
    void runVlkbCatalogueQueryWholeImage(VlkbOverlayKind kind);   ///< click-without-drag fallback
    bool m_vlkbSelectActive{ false };

    // ── SAMP actions (issue #130, vtkWindowImage_Samp.cpp) ──────────────────
    /// The SAMP menu (this image, the clicked position) and the click watch.
    void setupSamp();
    void fillSampMenu(QMenu *menu, MainWindow *host);
    void sampMousePressed();
    void sampMouseReleased();
    /// ICRS position of full-resolution pixel (@p fullX, @p fullY), 0-based.
    std::optional<visivo::samp::SkyPosition> sampSkyAt(double fullX, double fullY) const;
    /// coord.pointAt.sky of the last pixel clicked; @p quiet: from the click.
    void sendClickedPosition(const QString &recipientId, bool quiet);
    std::array<int, 2> m_sampPressPos{ -1, -1 };   ///< display position of the left press
    /// A tool took the press (seen before the tools' own handlers run).
    bool m_sampPressTaken{ false };
    quint64 m_sampClickSerial{ 0 };   ///< the latest position asked of the backend
    /// A tool whose clicks place or pick something is on: a click there is
    /// not a position to send.
    bool isInteractionToolActive() const;
    bool m_sampHasClick{ false };
    std::array<double, 2> m_sampClickPixel{ 0.0, 0.0 };   ///< full-resolution pixel
    bool m_sampBroadcastClicks{ false };   ///< send every click (off by default)
    bool m_vlkbSelectDragging{ false };
    QString m_vlkbBand{ QStringLiteral("250") };
    int m_vlkbSelStart[2]{ 0, 0 };
    int m_vlkbSelEnd[2]{ 0, 0 };
    unsigned long m_vlkbPressTag{ 0 };
    unsigned long m_vlkbMoveTag{ 0 };
    unsigned long m_vlkbReleaseTag{ 0 };
    vtkSmartPointer<vtkActor2D> m_vlkbRubberActor;
    /// Outline of the inventory row the user last clicked, drawn over the image
    /// so you can see WHERE a dataset falls before downloading it.
    vtkSmartPointer<vtkActor2D> m_inventoryFootprintActor;
    vtkSmartPointer<vtkInteractorObserver> m_vlkbPrevStyle;   ///< restored after selection

    // Stack
    vtkNew<vtkImageStack> stack;
    LayerListModel *layers;
    std::unique_ptr<ImageLayerController> layerController;
    void applyLoadedLayer(const ImageLayerLoadResult &result);
    // preserveView: keep the current camera + large-image mode (viewport-LOD
    // reload of a sub-region); default resets the camera to fit (initial load).
    void applyRemoteMasterLayer(const ImageLayerLoadResult &result, bool preserveView = false);
    void startRemoteFullResolutionLoad();
    void markDisplayStateAdjusted(const char *reason);
    bool isBusy() const;
    /// Say layerQueueIdle when the layer queue has just run dry.
    void announceLayerQueueIdle();
    int m_layerLoadFailures{ 0 };
    /// A layer load was started and its finished handler has not run yet: the
    /// future can be done (isBusy() false) a moment before the handler is.
    bool m_layerLoadInFlight{ false };
    /// The same gap for the master image: its preview / full-resolution load
    /// was started and the finished handler has not run, though the future may
    /// be done. A layer applied in that gap would land before the master exists.
    bool m_remotePreviewInFlight{ false };
    bool m_remoteFullInFlight{ false };
    bool m_handoverActive{ false };
    void showPersistentStatusMessage(const QString &text, int minDurationMs = 400);
    void clearPersistentStatusMessage();
    void setLayerImportEnabled(bool enabled);
    int currentLayerIndex() const;
    /// Re-elide the LAYER SETTINGS caption for the width and font it has NOW.
    void elideLayerSettingsHeader();
    bool eventFilter(QObject *watched, QEvent *event) override;
    /// Tools ▸ Smooth / Regrid… — the legacy's *Filter FITS*, acting on this
    /// window's image and returning the result as a layer over it.
    void openFilterFitsDialog();
    /// Bind the product of a Smooth / Regrid to the layer it just added (#892).
    void recordDerivedLayer(const QString &backendPath);

    /// Tell the user why a layer was not added — non-modally, so no nested
    /// event loop runs while the pending-load queue is being put right. When
    /// the file simply belongs elsewhere, this is also where the choice between
    /// a window of its own and adding it anyway is offered.
    /// @param displayName  the label this load carried, so "Add Anyway" can put
    ///                      it back rather than adding an unnamed layer
    /// @param partOfSet     whether it belonged to an all-or-nothing set
    void showLayerLoadFailure(const ImageLayerLoadResult &result, const QString &displayName,
                              bool partOfSet);

    /// @param ignoreOverlap add the layer even if it covers none of this
    ///        image's sky — the user's answer to the refusal, since the sky
    ///        bounds behind it are a bounding box and can be too narrow.
    void addLayerImage(const std::string &filepath, bool ignoreOverlap = false);
    /// Whether a layer (or an external contour file) at @p path is read and
    /// aligned through the backend rather than from this filesystem: the
    /// choice addLayerImage() makes, shared so both place it the same way.
    bool layerGoesThroughBackend(const QString &path) const;
    /// A layer aligned to the master as addLayerImage() aligns it, read on the
    /// calling thread (blocks: call it on a worker, with copies of the window's
    /// backend settings, never the window itself).
    static ImageLayerLoadResult loadAlignedLayer(bool viaBackend, const QString &backendUrl,
                                                 const QString &backendToken,
                                                 const QString &sessionId,
                                                 const QString &layerPath,
                                                 const QString &masterPath, bool ignoreOverlap);
    /// Says why a layer cannot be added now instead of doing nothing.
    bool refuseWhileBusy(const QString &what);
    bool remoteHasWcsAxis(int axis) const;
    double remoteVoxelToWcs(int axis, double voxelIndex, bool *ok = nullptr) const;
    QString remoteFormatAxisCoordinate(int axis, double voxelIndex) const;
    QString remoteAxisTitle(int axis) const;
    int selectedWcsFrame() const;
    int remoteNativeCelestialFrame() const;
    visivo::SkyFrame remoteNativeSkyFrame() const;
    /// The sky position of a pixel (the units remoteVoxelToWcs takes) in the
    /// file's own frame, through its real projection; false off the projection.
    bool remoteNativeSkyAt(double voxelX, double voxelY, double &lon, double &lat) const;
    /// The open response's linear plane about CRPIX: the stand-in for the
    /// projection until the header has arrived (SkyProjection.h).
    visivo::skyproj::LinearPlane remoteLinearSkyPlane() const;
    /// Starts reading the header the projection comes from, off the GUI thread
    /// (see LinkedDatasetSky::request); the axes and readout redraw when it arrives.
    void requestSkyHeader();
    bool remoteHasCelestialAxes() const;
    /// True, after saying so, when the file is in FK4-NO-E: its sky is never
    /// converted, so a catalogue cannot be placed on it (issue #575).
    bool catalogueBlockedByFrame(const QString &title);
    bool convertRemoteCelestialCoordinates(double nativeX, double nativeY, double &frameX,
                                           double &frameY) const;
    QString formatRemoteOverlayCoordinate(int axis, double value, double axisSpan = -1.0) const;
    QString remoteOverlayAxisTitle(int axis) const;
    QString formatDegreeCoordinate(double value, double axisSpan = -1.0) const;

    // ── Measurement tools (Ruler / Angle) ────────────────────────────────────
    MeasurementMode m_measMode{ MeasurementMode::None };
    std::vector<std::array<int, 2>> m_measPoints;
    vtkNew<vtkLineSource> m_measLine1;
    vtkNew<vtkLineSource> m_measLine2;
    vtkNew<vtkActor> m_measLineActor1;
    vtkNew<vtkActor> m_measLineActor2;
    vtkSmartPointer<vtkTextActor> m_measLabelActor;
    /// Where the pointer is over the image (world), while a measurement waits for its next
    /// point: the rubber band runs from the last point to it. Empty when it is not over the image.
    std::optional<std::array<double, 2>> m_measHover;
    /// What the next click of a ruler, an angle or an annotation does, for the line at
    /// the top of the view and the mode strip's hint; empty when nothing waits for a click.
    QString placementHint() const;
    /// The hint at the top of the image (a text actor): the placementHint(), with "Esc cancels".
    /// What the next click does, at the top of the plot while a ruler, an angle or an
    /// annotation waits for it (#860): the status bar, bottom-left, was easy to miss.
    QPointer<ViewHintLabel> m_viewHint;
    void updateViewHint();
    QMargins viewHintMargins() const;   ///< the plot the hint stands in, inside ui->vtk
    void placeViewHint();
    /// The rubber band of a measurement, from the pointer's world position.
    void updateMeasurementPreview(double worldX, double worldY);
    /// Esc: the placement or measurement in progress ends (a second Esc leaves the tool).
    void cancelPendingPlacement();
    QPointer<QShortcut> m_escapeShortcut;
    QPointer<QAction> m_actRuler;
    /// Moved off the Data Hub's Science menu: single-map tools, resolved by the
    /// host against this window's own dataset.
    /// Members only so imageTools() can list them: they were locals, which is why
    /// they existed in the Tools menu and in no other surface.
    /// One row per tool: the group it belongs to and the action that runs it.
    /// The Tools menu and Inspector ▸ Analysis are both built from this, so a
    /// tool cannot appear on one surface and be missing from the other.
    struct ImageTool
    {
        QString group;
        QAction *action{ nullptr };
    };
    /// Register what a tool just produced, so it survives the window it was
    /// shown in. See vtkWindowImage_Products.cpp for the three kinds.
    /// @p layerIndex >= 0 binds the product to a layer of this window.
    QString registerAnalysisProduct(const QString &kind, const QString &label,
                                    const QVariantMap &params,
                                    const QString &stableId,
                                    const QVariantMap &resultView = {},
                                    int layerIndex = -1,
                                    const QVariantMap &origin = {},
                                    const QList<ReplayStep> &replay = {},
                                    int regionId = -1);
    /// Redraw the region a product was measured on. Returns false when the
    /// product carries no geometry.
    bool restoreProductOrigin(const QVariantMap &origin);
    /// The mapping displayed-voxel -> world for the master layer as it is shown
    /// right now (world = pos + voxel * scale). Recorded with a region so the
    /// overlay can be put back on a different LOD. False if there is no image.
    bool currentVoxelFrame(double scale[2], double pos[2]) const;
    /// Product id scoped to this file AND this window, so two windows on the
    /// same image do not collide.
    QString scopedProductId(const QString &stem) const;
    /// Put a product back on screen: select its layer, open its file, or replay
    /// its recorded result window.
    void openProduct(const QString &productId);
    /// (#883) The visibility box of a product row. Whether the product is on
    /// screen: a plot open in the row under the image, an overlay drawn on it, a
    /// result window; nullopt when there is nothing to show or hide (a file, a
    /// layer, which the layer list shows and hides).
    std::optional<bool> productShown(const AnalysisProduct &product) const;
    /// Untick: put the product away and keep it; tick: what a double-click does.
    void setProductShown(const QString &productId, bool shown);
    /// Write the boxes of Session Data from what is on screen.
    void refreshProductChecks();   ///< queued: many calls in one turn make one walk
    void applyProductChecks();
    bool m_productChecksQueued{ false };
    void showSessionRowContextMenu(const QString &viewTag, const QString &productId,
                                   const QPoint &globalPos);
    /// (#580) Take layer @p row out of the window: the stack, the layer list,
    /// its image, the per-layer state kept by row, and the Session Data product
    /// bound to it. False for the master layer, which every other layer is
    /// aligned to (removeMasterLayer builds the window again without it), and for
    /// the only layer. The one place both the layer list and Session Data end in.
    bool removeLayerRow(int row);
    /// The layer at @p start was dragged to the row @p destinationRow (insert-before,
    /// as rowsMoved reports it). The state the window keeps by row goes with its
    /// layer, and the stack, colour bar and histogram are put back on the layer the
    /// list has selected (#879).
    void onLayerRowsMoved(int start, int destinationRow);
    /// The Colour map panel's title names the layer it edits: kept right when that layer
    /// is renamed, also when a rebuild of the window gives it its name back.
    void refreshLutPanelTitle();
    /// (#577) Removing the image the window is built on: its WCS, backend dataset
    /// and pixel grid are the frame every other layer, region and annotation sits
    /// in, so the window is rebuilt on the next image (rebuildOnLayerRequested)
    /// after asking what that leaves behind. False when the user declines or no
    /// other layer can take its place.
    bool removeMasterLayer();
    /// (#580) What "Remove from Session" does here, as the tree's handler.
    void removeSessionProducts(const QStringList &productIds);
    /// What the window kept for a result row that is not a layer (spectra,
    /// fits, masks, open result windows), then the row itself; quiet.
    void forgetResultProduct(const QString &id);
    /// The statistics (or path profile) measured on a region the list no longer
    /// holds leave Session Data with it, so Provenance does not go on showing them.
    void releaseStatsOfRemovedRegions();
    /// (#580) Hand Session Data this window's removal handler, and give the
    /// layer list the same Delete key and menu entry.
    void setupSessionRemoval();
    /// (#580) A removal asked from the layer list: through Session Data's
    /// question when the layer is one of its products, straight away for a
    /// layer that is just a file the user opened.
    void requestLayerRemoval(int row);
    /// (#580) The Delete key on the layer list. A row number would be stale by
    /// the time the queued request runs (a second key press, a removal in
    /// between), so the layer's actor is carried instead and looked up again.
    void requestLayerRemovalLater(int row);
    /// Row of the layer whose image actor is @p actor, or -1 when it is gone.
    int layerRowOfActor(const vtkImageSlice *actor) const;
    /// (#580) "Remove from Session" at the end of a row's context menu.
    void appendSessionRemoveAction(QMenu &menu, const QString &productId);
    /// The Session Data product bound to layer @p row, or empty.
    QString productIdForLayer(int row) const;

    QVector<ImageTool> imageTools() const;
    /// Rebuild the Tools menu from imageTools(), grouped into submenus.
    void regroupImageToolsMenu();

    /// productId → the layer it produced, for the products that are layers.
    /// The cross-match request that produced the pending result: the finished
    /// handler is generic, so its product would otherwise have no parameters.
    QString m_crossmatchCatalogue;
    double  m_crossmatchRadiusArcsec{ 0.0 };
    int     m_crossmatchRunCount{ 0 };
    void recordCrossmatch(int matches);

    /// Collapse the time axis of a dynamic spectrum into a spectrum. Only
    /// meaningful in dynspec mode; a sky image has no spectral axis.
    void extractSpectrum2D();
    int m_extractedSpectrumCount{ 0 };
    /// The curve behind each extracted-spectrum product, so reopening its row
    /// replots it instead of showing only the summary.
    QHash<QString, QPair<QVector<double>, QVector<double>>> m_extractedSpectra;
    /// The value-axis title each was drawn with ("Mean value (Jy/beam)"): the unit shown when it
    /// was extracted, which Show as may have changed since, and its stats line says so.
    QHash<QString, QString> m_extractedSpectrumYLabels;

    // ── Map texture tools (issue #29): angular power spectrum, skeleton/voids ──
    // Both read this window's backend dataset, so they are what a cube's moment
    // map gets too once written out (vtkWindowCube_Cosmology.cpp).
    QPointer<QAction> m_actAngularPower;
    QPointer<QAction> m_actSkeleton;
    QPointer<AngularPowerSettings> m_angularPowerSettings;
    QPointer<SkeletonSettings> m_skeletonSettings;
    bool m_angularPowerBusy{ false };
    bool m_skeletonBusy{ false };
    ToolRun *m_angularPowerRun{ nullptr };
    ToolRun *m_skeletonRun{ nullptr };
    int m_skeletonRuns{ 0 };
    /// One skeleton or void mask, as the backend returned it (full resolution).
    struct SkeletonMask
    {
        QByteArray data;   ///< float32, 0 or 255, height × width, row 0 = pixel y 0
        int width{ 0 };
        int height{ 0 };
        QString mode;
    };
    /// productId → what reopening its Session Data row puts back on screen.
    QHash<QString, std::shared_ptr<BackendAngularPowerResult>> m_powerSpectra;
    QHash<QString, visivo::PowerSlopeOptions> m_powerSpectrumFits;
    QHash<QString, SkeletonMask> m_skeletonMasks;
    vtkSmartPointer<vtkActor> m_skeletonActor;
    QString m_skeletonShownProduct;
    void setupMapTextureTools();
    void setMapToolOn(QAction *action, const QString &toolName, QWidget *settings, bool on);
    void runAngularPower();
    void runSkeleton();
    void showPowerSpectrum(const QString &productId);
    void showSkeletonOverlay(const QString &productId);
    void clearSkeletonOverlay();
    /// Put a map-texture product back on screen; false when it is not one.
    bool openMapTextureProduct(const QString &productId);

    // ── Gaussian components of a region (issue #493) ──
    // One controller and one Inspector block, shared with the cube viewer
    // (ImageFitController); this window only says which map is fitted, how the
    // request is sent, and how the model and residual maps join its layers.
    QPointer<QAction> m_actImageFit;
    QPointer<ImageFitController> m_imageFit;
    void setupImageFit();

    QHash<QString, int> m_productLayer;
    /// Layer display name per product: the row index above is not an identity,
    /// the layer list can be reordered by drag and drop.
    QHash<QString, QString> m_productLayerName;
    /// The Publication Figure options each figure row was rendered with (#861), by
    /// product id: opening the row puts the dialog back as it was left. Freed with
    /// the row (forgetResultProduct).
    QHash<QString, QVariantMap> m_figureOptions;
    /// Set for the instant the dialog is asked for again from a figure row, so that
    /// publicationFigureContext() starts from those options instead of the window's.
    QVariantMap m_figureReopen;
    /// The image the reopened row was made of is gone: its colours and range are not applied.
    bool m_figureReopenFallback{ false };
    /// Open the Publication Figure dialog again with the options of this row.
    void reopenPublicationFigure(const QString &productId);
    /// The layer's image actor per product: the one identity that survives a
    /// reorder, a rename and two layers called the same (a tool run twice).
    /// Weak, so it reads as gone once the layer is removed.
    QHash<QString, vtkWeakPointer<vtkImageSlice>> m_productLayerActor;
    /// Current row of the layer a product produced, or -1. Resolves by the
    /// layer's actor; a product registered with no actor falls back to the
    /// layer name, then the recorded row.
    int productLayerRow(const QString &productId) const;
    QPointer<QAction> m_actHistogram;
    QPointer<QAction> m_actAddText;
    QPointer<QAction> m_actAddArrow;
    QPointer<QAction> m_actClearAnnot;
    QPointer<QAction> m_actSaveAnnot;
    QPointer<QAction> m_actLoadAnnot;
    QPointer<QAction> m_actPublicationFigure;
    QPointer<QAction> m_actImageQuality;
    /// LTE analysis of CO isotopologues (issue #416, vtkWindowImage_Products.cpp):
    /// a checkable Tools entry, its parameters an Inspector block (#685), the
    /// answer in a window of its own. The block is made when the tool is first
    /// switched on and kept, so a run in flight still has somewhere to report.
    QPointer<QAction> m_actLteCo;
    QPointer<LteInputGate> m_lteGate;   ///< greys it until the session holds two inputs (#885)
    void setupLteTool();
    void setLteToolOn(bool on);
    void showLteResult(const LteRun &run);
    /// The tab of the LTE run recorded as @p productId, built again from the run kept.
    void openLteTab(const QString &productId);
    QPointer<LteParamBlock> m_lteBlock;
    QHash<QString, std::shared_ptr<LteRun>> m_lteRunRecords;   ///< by product: reopen and Remove
    int m_lteRuns{ 0 };
    QPointer<QAction> m_actAngle;
    QPointer<QAction> m_actClearAllMeas;
    void setMeasurementMode(MeasurementMode mode);
    void addMeasurementPoint(int voxelX, int voxelY);
    /// Draws the measurement in hand (the points placed and the pointer as the next one).
    void refreshMeasurementOverlay();
    /// Delete on the image when no region is selected: the measurement in hand, else the one
    /// selected in Session Data (the only one when there is just one).
    void clearMeasurement();
    /// Right-click on a measurement of the image: its menu (Remove).
    void showMeasurementMenu(int id, const QPoint &globalPos);
    /// Esc: drops the measurement in hand and nothing else.
    void clearMeasurementDraft();
    void clearAllMeasurements();
    /// Removes these measurements: their actors, and the row of each.
    void removeMeasurements(const QList<int> &ids);
    void setMeasurementsVisible(const QList<int> &ids, bool visible);
    /// The ids of the measurement rows selected in Session Data.
    QList<int> selectedMeasurementIds() const;
    /// The last click finished the measurement in hand: it joins the list and stays.
    void commitMeasurement();
    /// What a measurement of @p kind through @p world points looks like: the lines, the
    /// label and its place, and the value the row shows.
    struct MeasView
    {
        bool line1{ false };
        bool line2{ false };
        std::array<double, 2> a1{}, b1{}, a2{}, b2{};
        QString label;
        std::array<double, 2> labelAt{};
        QString summary;
    };
    MeasView measurementView(visivo::meas::Kind kind,
                             const std::vector<std::array<double, 2>> &world) const;
    /// Draws the committed measurements that have no actors yet, drops the actors of those
    /// gone, and applies each one's visibility.
    void syncMeasurementActors();
    /// Takes every measurement actor out of the scene and draws them all again: for when the
    /// scene was rebuilt or the renderer changed, which sync alone (it adds only the missing
    /// ones) would leave mapped but not in the scene.
    void rebuildMeasurementActors();
    /// The renderer the measurement actors were added to; syncMeasurementActors rebuilds when
    /// the window's first renderer is not it.
    vtkWeakPointer<vtkRenderer> m_measRenderer;
    visivo::meas::MeasurementList m_measurements;
    struct MeasActors
    {
        vtkSmartPointer<vtkActor> line1;
        vtkSmartPointer<vtkActor> line2;
        vtkSmartPointer<vtkTextActor> label;
        /// The lines' geometry, cut into dashes for a dashed or dotted style (#964): the
        /// ends (world) and the polydata the actor draws.
        std::array<std::array<double, 2>, 2> ends1{}, ends2{};
        vtkSmartPointer<vtkPolyData> data1;
        vtkSmartPointer<vtkPolyData> data2;
    };
    /// Cut the dashed lines (a ruler's, an arrow's shaft) again for the current zoom: a dash is a
    /// length on the screen. @p force even when the zoom is the one they were cut for (a new window).
    void refreshDashedOverlays(bool force = false);
    void cutMeasurementLines(const visivo::meas::Measurement &m, MeasActors &actors);
    double m_measDashScale{ 0.0 };   ///< image pixels per screen pixel they were cut for
    std::map<int, MeasActors> m_measActors;
    /// Measurement Properties (#964): the look of one ruler or angle, in the Inspector. Opened
    /// by Properties… (the image's menu, Session Data's) and a double-click on the line.
    QPointer<MeasurementPropertiesBlock> m_measPropertiesBlock;
    void openMeasurementProperties(int id);
    void closeMeasurementProperties();
    /// Close the block when its measurement is no longer in the list.
    void closeMeasurementPropertiesIfGone();
    /// The block's edit of measurement @p id: drawn at once; the style becomes the one the next
    /// ruler or angle starts with.
    void applyMeasurementEdit(int id, const visivo::meas::MeasurementStyle &style);
    double angularSeparationDeg(double vx1, double vy1, double vx2, double vy2) const;

    // ── Histogram panel ──────────────────────────────────────────────────────
    QPointer<PixelHistogramWidget> m_histogramWindow;
    void showHistogramPanel();
    /// The histogram's sample, from the master image as shown now (unit and values).
    void fillHistogram(PixelHistogramWidget *panel, bool keepMarkers);
    /// The layer the histogram shows: the active one (the one the colour bar is on).
    int histogramLayer() const;
    int m_histogramLayer{ -1 };   ///< the layer its sample was taken from
    /// The colour range was changed outside the histogram or the unit changed: the open
    /// histogram follows.
    void syncHistogramPanel(bool resample);

    // ── Result plots (#862) ──────────────────────────────────────────────────
    // Every plot the tools of this window produce is a tab of one row under the image
    // (ResultPlotRow): row / column profile, path profile, histogram, extracted spectrum,
    // power spectrum. A tab can be popped out and docked back; closing one frees its plot.
    QPointer<ResultPlotRow> m_plotRow;
    /// The products whose result is a tab of m_plotRow (#1005): show, put away, reopen, Remove.
    ResultTabs m_resultTabs;
    void buildPlotRow(QSplitter *outer);
    /// The plots this window can open, for the row's Results menu (#883): each says whether it can
    /// be opened now and, when not, why.
    QList<visivo::resultrow::PlotOffer> plotOffers();
    /// Put @p plot in the row as a tab named @p title; a plot already there under @p key is
    /// replaced.
    void addResultPlot(QWidget *plot, const QString &title, const QString &key = {});
    /// The statistics of an area region (Analyse) as a tab of the row, named @p title: one per
    /// region, a new measurement of it replaces its tab (#883).
    void showRegionStatistics(int regionId, const QString &title, const QVariantMap &record);
    /// After the region list changed: each statistics tab takes its region's name, and says so
    /// when the region was moved or resized since the measurement (as its Session Data row does).
    void refreshRegionStatisticsTabs();

    // ── Annotations ──────────────────────────────────────────────────────────
    struct Annotation {
        enum Type { Text, Arrow };
        int id{ 0 };       ///< 0 until refreshAnnotationOverlay() numbers it; the row is known by it
        int number{ 0 };   ///< the "1" of "Arrow 1": per type, in the order placed
        bool visible{ true };
        Type type{ Text };
        QString text;
        double worldX{ 0 };
        double worldY{ 0 };
        double arrowEndX{ 0 };
        double arrowEndY{ 0 };
        /// Colour, font, halo, arrow width, line and head (#949); the defaults are the look
        /// before there was a style.
        visivo::annot::AnnotationStyle style;
    };
    enum class AnnotPlaceMode { None, Text, ArrowTip, ArrowLabel };
    AnnotPlaceMode m_annotPlaceMode{ AnnotPlaceMode::None };
    QString m_pendingAnnotText;
    double m_pendingArrowTipX{ 0 };
    double m_pendingArrowTipY{ 0 };
    /// The press that set the arrow's tip: its release tells a drag from a click (#891).
    visivo::annot::ArrowGesture m_arrowGesture;
    /// The annotation being moved (its id), 0 when a new one is being placed: the one
    /// placed next takes its place, and Esc leaves it where it was.
    int m_annotMoveId{ 0 };
    /// Press, release and double-click while an annotation waits for a click.
    void annotationPointerEvent(vtkObject *caller, unsigned long eventId, void *callData);
    /// A press at screen (x, y) while an annotation waits for its click: places the text or
    /// sets the arrow's tip. The press and the double-click of a fast second click both end here.
    void annotationPress(int x, int y);
    /// The press that placed (or began placing) an annotation is the tool's, whichever of
    /// the observers ran first: a text is down before the display style sees its press, and
    /// the style must not start a colour-range drag under it. Cleared at the release.
    bool m_annotPressTaken{ false };
    /// Switches off whichever pointer tool is armed (Esc, the Pan segment of the strip).
    void disarmDrawingTools();
    /// The annotation about to be placed takes the pointer: it is a member of the pointer
    /// group through this action, so the group turns off the tool that had it.
    void takePointerForAnnotation();
    QPointer<QAction> m_actAnnotPlacing;
    void removeAnnotations(const QList<int> &ids);
    void setAnnotationRowsVisible(const QList<int> &ids, bool visible);
    void beginMoveAnnotation(int id);
    vtkNew<vtkPolyData> m_annotPreviewData;
    vtkNew<vtkActor> m_annotPreviewActor;
    void updateAnnotationPreview(double worldX, double worldY);
    std::vector<Annotation> m_annotations;
    int m_annotLastId{ 0 };   ///< the highest annotation id given in this window; ids are never reused
    std::vector<vtkSmartPointer<vtkTextActor>> m_annotTextActors;
    std::vector<vtkSmartPointer<vtkActor>> m_annotArrowActors;
    /// Annotation Properties (#949): the words and the style of one annotation, in the
    /// Inspector. Opened by Properties… (the image's menu, Session Data's) and a double-click.
    QPointer<AnnotationPropertiesBlock> m_annotPropertiesBlock;
    void openAnnotationProperties(int id);
    void closeAnnotationProperties();
    /// Close the block when its annotation is no longer in the list.
    void closeAnnotationPropertiesIfGone();
    /// The annotation a right button went down on, and where: the menu opens on the release if
    /// the pointer stayed (a right drag is the zoom).
    /// The block's edit of annotation @p id: the words and the style, drawn at once; the style
    /// becomes the one the next annotation starts with.
    void applyAnnotationEdit(int id, const QString &text, const visivo::annot::AnnotationStyle &style);
    /// The annotation under display pixel (x, y) of the renderer there, 0 for none. A visible
    /// one only; the last placed (on top) wins.
    int annotationAt(int x, int y, vtkRenderer *ren, double *distance = nullptr) const;
    void addTextAnnotation();
    void addArrowAnnotation();
    void placeAnnotationAt(double worldX, double worldY);
    void cancelAnnotationPlacement();
    void clearAnnotations();
    void refreshAnnotationOverlay();
    void saveAnnotationsJson();
    void loadAnnotationsJson();
    QString annotationsJsonPath() const;

    // ── Blend / colour by wavelength (issues #45, #881, vtkWindowImage_Blend.cpp) ──
    /// Overlay draws each layer over the one below by its opacity; Blend sums the
    /// visible layers' colours per pixel (opacity = weight), which is what a
    /// red/green/blue composite needs. The sum is drawn as one
    /// extra image on top of the stack and rebuilt only when something it
    /// depends on changed.
    struct BlendState;
    std::shared_ptr<BlendState> m_blend;
    bool m_blendOn{ false };
    bool m_blendSyncing{ false };
    bool m_blendHidesLayers{ false };   ///< m_visibilitySaved holds what the composite hid
    /// Blend was on when the panels started and turned it off: it comes back with the end
    /// of the panels, unless another way of comparing layers has taken the window (#916).
    bool m_blendBeforePanels{ false };
    QPointer<QAction> m_actBlend;
    QPointer<QAction> m_actMakeRgb;
    QPointer<RgbToolBlock> m_rgbBlock;
    /// The layers "Colour by wavelength" coloured, by actor: the map it gave and the hue
    /// balance of that whole set (visivo::blend::HueMark). Dropped with a removed layer.
    QHash<const vtkImageSlice *, visivo::blend::HueMark> m_hueMarks;
    QPointer<QAction> m_actSaveBlend;
    void setupLayerBlend();
    void setBlendOn(bool on);
    /// Save Blend as PNG and Colour by Wavelength: grey, with their reason, until Blend is on.
    void applyBlendGates(bool blendOn);
    /// The Blend block of the Compare control (Colour by wavelength, Save blend as PNG…, a
    /// line saying what Blend does): shown only while Blend is on.
    QWidget *buildBlendRow(QWidget *parent);
    /// The render window's StartEvent: brings the blend image up to date before
    /// a frame is drawn, so every way a layer can change (the cards, a
    /// window-level drag, a reload) is covered without hooking each one.
    void onBlendRenderStart();
    /// (#580) Forget the layers' resampled pixels (they hold the layers' images
    /// alive) and what the last composite was built from: after a layer is
    /// removed, so none of its pixels stay, and the next blend is built afresh.
    void dropBlendCache();
    /// The composite replaces the layers it sums, so while it is shown the
    /// layers' own actors are hidden (the hidden ones too: they would show
    /// through where the sum is transparent). What the user had on is kept by
    /// layer, like Step and Blink do, and put back when the composite goes.
    /// @p onlyJoined: act only on layers added since (the per-frame call).
    void hideLayersUnderBlend(bool onlyJoined = false);
    void releaseLayersUnderBlend();
    /// Which layers are visible as the user set them: the saved state while the
    /// composite hides them, the actors' own otherwise.
    QList<bool> userLayerVisibility() const;
    /// While the composite hides the layers: the list's boxes show the user's
    /// visibility (the saved one), and go back to the actors' when it ends.
    void showUserVisibility(bool on);
    /// A layer's pixel indices (counted from the first of its extent) -> the plane
    /// the window draws in: the image's own origin and spacing, then the actor's
    /// transform (the layer's rotation). Blend and Swipe both place layers with it.
public:
    static visivo::blend::Affine2D layerDataToWorld(vtkImageData *data, vtkImageSlice *actor);

protected:
    /// Colour by wavelength as an Inspector block (#685, #881): on shows it, off
    /// takes it away; Apply gives the ticked layers their hues.
    void setMakeRgbToolOn(bool on);
    void applyRgbComposite(const std::vector<int> &chosen, const std::vector<int> &left);
    void saveBlendPng();

    // ── Blink / Compare ──────────────────────────────────────────────────────
    /// Blink cycles the visible layers (#577, #48, #881). The cycle is held by layer, not by row, so a layer
    /// removed or dragged meanwhile does not change which layers blink.
    QTimer m_blinkTimer;
    QList<const vtkImageSlice *> m_blinkActors;
    const vtkImageSlice *m_blinkShown{ nullptr };   ///< the layer on screen
    int m_blinkIntervalMs{ 250 };
    QPointer<QAction> m_actBlink;
    void toggleBlink(bool active);
    void blinkTick();

    // ── Step through layers (issue #577, vtkWindowImage_LayerModes.cpp) ─────
    /// One layer on screen at a time; Previous/Next (and PgUp/PgDn over the
    /// image or the layer list) step through the layers. Contours, regions and
    /// annotations are separate actors, so those of the other layers stay.
    /// Step and Blink both drive the layers' visibility: what the user had is
    /// kept (by layer) and put back when the mode ends.
    bool m_stepActive{ false };
    const vtkImageSlice *m_stepActor{ nullptr };   ///< the layer on screen
    int m_stepRowHint{ 0 };                        ///< its row, for when it is removed
    bool m_driveVisibility{ false };               ///< our own change, not the user's
    QHash<const vtkImageSlice *, bool> m_visibilitySaved;
    QPointer<QAction> m_actStepLayers;
    QPointer<QAction> m_actStepPrev;
    QPointer<QAction> m_actStepNext;
    QPointer<QLabel> m_stepLabel;
    /// The actions, the row of controls for the layer dock, and the signals
    /// that keep both true to the layer list.
    void setupLayerSteps();
    QWidget *buildStepRow(QWidget *parent);
    // "Compare [Overlay | Blend | Swipe | Step]" (issue #860): one control for the
    // three modes that show several layers at once, over their own switches.
    QPointer<SegmentedToggle> m_compareStrip;
    QPointer<QWidget> m_compareStepRow;
    QPointer<QWidget> m_compareBlendRow;   ///< the Blend block, shown while Blend is on
    bool m_syncingCompare{ false };
    QWidget *buildCompareRow(QWidget *parent);
    void requestCompareMode(visivo::layersel::CompareMode mode);
    /// Show the mode that is on, grey the ones that need two layers, show the
    /// controls of the active one.
    void syncCompareStrip();
    void setStepMode(bool on);
    void stepLayer(int delta);
    /// Resolve the shown layer again (rows moved, one went, one came) and put
    /// it on screen; @p reveal selects its row and says which layer it is.
    void applyStep(bool reveal);
    void updateStepRow();
    /// Keep what the user had on screen, drive the layers, put it back.
    void rememberVisibility();
    /// Drop what a mode kept for layers that are no longer in the list.
    void forgetGoneLayers();
    void driveVisibility(const QList<bool> &visible);
    void restoreVisibility();
    /// What rememberVisibility() kept, one entry per layer in row order.
    QList<bool> savedVisibilityByRow() const;
    /// The user ticked or cleared a layer's visibility while a mode drives it.
    void onVisibilityEdited(const QModelIndex &first, const QModelIndex &last,
                            const QList<int> &roles);

    // ── Swipe (issue #48, vtkWindowImage_Swipe.cpp) ─────────────────────────
    /// A divider across the image: one layer on each side, dragged with the
    /// mouse. Each of the two layers' mappers is cropped to its side of the
    /// divider, in the plane the window draws in, so the split follows every pan
    /// and zoom; the regions, contours and annotations are other actors and stay.
    /// The other layers are hidden while it runs and put back by the same
    /// remembered-visibility mechanism Step and Blink use.
    bool m_swipeActive{ false };
    visivo::swipe::Orientation m_swipeOrientation{ visivo::swipe::Orientation::Vertical };
    const vtkImageSlice *m_swipeFirst{ nullptr };    ///< left of (or above) the divider
    const vtkImageSlice *m_swipeSecond{ nullptr };   ///< right of (or below) it
    double m_swipeDivider{ 0.0 };                    ///< position in the plane, along the axis
    bool m_swipeDragging{ false };
    bool m_swipeCursorSet{ false };
    vtkSmartPointer<vtkCallbackCommand> m_swipeCommand;
    vtkSmartPointer<vtkActor2D> m_swipeLine;
    QPointer<QAction> m_actSwipe;
    QPointer<SegmentedToggle> m_swipeOrientationStrip;   ///< vertical / horizontal divider, as icons
    QPointer<QWidget> m_swipeRow;                        ///< the Swipe controls, shown while it is on
    QPointer<QLabel> m_swipeHint;
    void setupLayerSwipe();
    QWidget *buildSwipeRow(QWidget *parent);
    void setSwipeMode(bool on);
    void setSwipeOrientation(visivo::swipe::Orientation orientation);
    void setSwipePair(visivo::swipe::Pair pair);
    void centreSwipeDivider();
    bool regionToolHoldsClicks() const;   // another tool owns the click (not Pan mode)
    bool m_swipeClampNext{ false };       // put the divider inside the images at the next apply
    /// The rows of the two layers now, -1 for one that is gone.
    visivo::swipe::Pair currentSwipePair() const;
    /// Crop the two layers to their sides, hide the others, draw the divider.
    /// Outside a render (it changes visibility, which renders).
    void applySwipe();
    /// Only the crop, from the layers' pixels as they are now: the render
    /// window's StartEvent, so a layer whose image was just replaced (a preview
    /// by the full image) is cut on that very frame.
    void onSwipeRenderStart();
    /// Crop @p actor to the low or high side; true when something of it stays.
    bool cropLayerToSide(vtkImageSlice *actor, bool keepLow);
    void releaseSwipeCrop();
    /// The plane the two layers cover along the divider's axis.
    bool swipeSpan(double *lo, double *hi) const;
    void updateSwipeLine();
    /// Tell the layer cards which two layers are the sides (their L / R chips).
    void syncSwipeSides();
    void updateSwipeRow();
    static void swipeCallback(vtkObject *caller, unsigned long eventId, void *clientData,
                              void *callData);
    /// The press, drag and release of the divider. True when consumed.
    bool handleSwipeEvent(unsigned long eventId);

    // ── Panels (issue #48, vtkWindowImage_Panels.cpp) ────────────────────────
    /// The window cut into 1x2, 2x1 or 2x2 panels, one layer in each. Every panel
    /// is a renderer of the same render window with ONE camera, so a pan or a zoom
    /// in any of them moves all of them, and the layers (already placed in the base
    /// image's plane) line up on the sky with nothing to link. The first renderer
    /// stays the panel at the top left: what the window draws on it (axes, regions,
    /// contours, catalogue, cursor) is copied onto the other panels at each frame
    /// by onPanelsRenderStart, so every tool that adds to the first renderer keeps
    /// working. The layers' own pictures are the exception: each panel draws its
    /// layer's slice, and the main stack is hidden. Mutually exclusive with Step,
    /// Blink, Blend and Swipe, and driving visibility like them.
    visivo::panels::Layout m_panelLayout{ visivo::panels::Layout::OneByOne };
    /// What the layout was last set to when on, so the menu entry switches back to it.
    visivo::panels::Layout m_panelLastLayout{ visivo::panels::Layout::TwoByTwo };
    visivo::panels::Assignment m_panelRows;               ///< the layer row of each panel
    std::vector<vtkSmartPointer<vtkRenderer>> m_panelRenderers;   ///< panels 1.. (0 is the first renderer)
    std::vector<vtkSmartPointer<vtkImageSlice>> m_panelActors;    ///< the slice each renderer draws
    std::vector<LutColourBar *> m_rgbBars;                ///< one colour bar per blended layer
    std::vector<unsigned long long> m_rgbBarKey;          ///< the tables and gains they were made for
    std::vector<LutColourBar *> m_panelBars;              ///< one colour bar per panel, right of its plot
    std::vector<int> m_panelGutterPx;                     ///< what each panel's bar takes of its width
    std::vector<std::array<int, 3>> m_panelGutterKey;     ///< (width, bar room, height) it was measured for
    int m_activePanel{ 0 };                               ///< the panel last clicked
    int m_panelMaximised{ -1 };                           ///< the panel that fills the view, -1 for none
    visivo::panels::Extent m_panelKept;                   ///< what the plain view showed, to keep whole in a plot
    double m_panelStartScale{ 1.0 };                      ///< the camera's parallel scale when the panels began
    double m_panelZoomOut{ 1.0 };                         ///< what the camera stands further out for the panels
    double m_panelShift[2]{ 0.0, 0.0 };                   ///< how far its focal point moved for them (world)
    /// What a panel refit moved the pictures by from the plain fit, taken back with the panels.
    double m_panelHomeShift[2]{ 0.0, 0.0 };
    std::array<double, 6> m_panelFitKey{ -1, -1, -1, -1, -1, -1 };   ///< viewport and gutters the fit is for
    bool m_panelSelectionHooked{ false };
    vtkSmartPointer<vtkCallbackCommand> m_panelCommand;
    QPointer<QAction> m_actPanels;
    /// The strip above the view the cube and particle windows have too (PaneToolbar): 1 / 2 / 4
    /// panels, and a second click on 2 flips side by side / stacked.
    QPointer<PaneToolbar> m_panelToolbar;
    /// The header, border and bar host of each panel (ImagePanelChrome).
    QPointer<ImagePanelChrome> m_panelChrome;
    /// The user's choice of the split of two panels (a second click on 2), over the width rule.
    std::optional<bool> m_panelStackedOverride;
    bool panelsActive() const { return m_panelLayout != visivo::panels::Layout::OneByOne; }
    void setupLayerPanels();
    /// The toolbar above the view and the chrome over the panels.
    void buildPanelsChrome();
    /// Two panels one above the other: the user's choice, else by the width of the view.
    bool panelsStacked() const;
    /// The toolbar's 1 / 2 / 4 choice: switches the layout.
    void requestPanelCount(int panes);
    /// A second click on the toolbar's 2: side by side becomes stacked and back.
    void flipPanelSplit();
    void syncPanelToolbar();
    /// Turn panels on with the layout last used (or the one that fits the layers),
    /// or off.
    void setPanelsMode(bool on);
    /// Switch to @p layout, OneByOne ending the panels.
    void setPanelLayout(visivo::panels::Layout layout);
    /// Put the panels' renderers, slices, headers, bars and the layers' visibility
    /// in line with m_panelRows. Outside a render.
    void applyPanels();
    /// Each frame: viewports for the window's size, every panel with its own
    /// layer's slice, and the first renderer's other props copied onto the panels.
    void onPanelsRenderStart();
    void syncPanelProps();
    /// Where each panel, its header and its plot sit in the view, from the pure geometry
    /// (ImagePanels.h): sets the renderers' viewports and places the chrome.
    void layoutPanels();
    /// What a panel's bar takes of its width (0 with none), measured when it changed.
    int panelGutterPx(int panel, int bodyWidthPx, int panelHeightPx);
    /// Stand the camera so that what the plain view showed whole is still whole inside the WCS
    /// axes of the first renderer's plot; the user's own zoom is kept (a layout change, a
    /// maximise, a resize, a wider y label).
    void refitPanelCamera();
    /// resetImageView() with the panels on: the pictures whole in every panel.
    void refitPanelsToPictures();
    /// The box around every layer's picture, in world units.
    visivo::panels::Box layersPictureBox() const;
    /// The same without the render, and only when the plot or the axes' room changed since
    /// the last fit (@p force: whatever changed). Called with every layout of the panels, so
    /// the fit does not depend on the path that led to it.
    void applyPanelFit(bool force);
    void releasePanels();
    void resumeBlendAfterPanels();   ///< Blend back once the panels ended alone (#916)
    void updatePanelBars();
    /// The headers: each panel's layer, its unit, the active one.
    void updatePanelChrome();
    void setPanelLayer(int panel, int row);
    /// Make @p panel the active one and select its layer in the list.
    void selectPanel(int panel);
    /// The header's maximise button: that panel fills the view, or the layout comes back.
    void toggleMaximisedPanel(int panel);
    // ── Panels popped out to windows of their own (#883) ──
    // A panel is a viewport, not a widget (PaneGrid cannot hold it), so what it pops out to is a
    // display-only 2-D view of its layer (Pane2DView) under the pane's header; the panel stays
    // in the grid, empty, until it is docked back.
    struct PanelPopOut
    {
        QPointer<QWidget> window;
        QPointer<QObject> view;      ///< the Pane2DView inside it
        QString key;                 ///< what the view was last filled with
        const void *filledFor{ nullptr };   ///< the layer its pixels are of: another one is framed afresh
        const void *layer{ nullptr };   ///< identity (the layer's actor) of what it was popped out for; compared, never used
        QByteArray geometry;         ///< where the window was left, for the next pop-out
    };
    std::array<PanelPopOut, 4> m_panelPopOuts;
    bool m_popSyncQueued{ false };   ///< a sync after this frame is already waiting
    bool panelDetached(int panel) const;
    /// The header's pop-out button: pop the panel out, or dock it back.
    void onPanelDetachToggled(int panel);
    void detachPanel(int panel);
    void dockPanel(int panel);
    void dockAllPanels();
    /// Each frame: a popped-out view follows its layer's image, colour map, stretch and range,
    /// and a panel whose layer is gone or that left the layout is docked.
    void syncPoppedPanels();
    void fillPanelPopOut(int panel);
    /// The layer actor panel @p panel shows now, null for none.
    const void *layerIdentityOfPanel(int panel) const;
    void onPanelLayersInserted(int first, int last);
    void onPanelLayersRemoved(int first, int last);
    void onPanelLayersMoved(int start, int destinationRow);
    static void panelsCallback(vtkObject *caller, unsigned long eventId, void *clientData,
                               void *callData);
    /// A press on a panel makes it the active one and selects its layer in the list.
    void activatePanelAt(int displayX, int displayY);
    int layerRowOfPanel(int panel) const;
    /// The renderer of panel @p panel (the first renderer for 0), null when there is none or
    /// it is not on screen (another panel fills the view; that one is drawn by the first).
    vtkRenderer *panelRenderer(int panel) const;
    /// The renderer under the display point: the panel it is in, or the first
    /// renderer when the window has no panels. Every conversion from a mouse
    /// position to the sky goes through it.
    vtkRenderer *rendererAt(int displayX, int displayY) const;

    // ── Stokes / Radio polarimetry analysis ──────────────────────────────────
public:
    /// Result of the companion directory listing, which runs OFF the GUI thread:
    /// BackendClient is synchronous, and a remote backend that is slow to answer
    /// would otherwise freeze the window inside a nested event loop.
    struct StokesListing
    {
        QSet<QString> names;
        QString error;
    };

    using StokesRole = visivo::stokes::Role;   ///< what a layer of a polarisation set is

private:
    QHash<int, StokesRole> m_stokesRoles;  ///< layer index → Stokes role
    /// Grey the polarisation tools that lack their layers, and say what they need
    /// (issue #858). Called wherever a layer or a Stokes role comes or goes.
    void refreshPolarisationActions();
    double m_beamMajorDeg{ std::numeric_limits<double>::quiet_NaN() };
    double m_beamMinorDeg{ std::numeric_limits<double>::quiet_NaN() };
    double m_beamPaDeg{ std::numeric_limits<double>::quiet_NaN() };
    QString m_intensityUnitNote;
    QString m_intensityUnitSource;   ///< "header", "user", "inferred", "none" or empty
    QString m_beamSource;
    QPointer<QLabel> m_unitValueLabel;
    QPointer<DatasetBeamControl> m_beamControl;
    QPointer<DatasetUnitControl> m_unitControl;
    void refreshUnitAndBeamRows();
    void refreshLayerCountRow();

    // ── The brightness unit shown (issue #582; vtkWindowImage_DisplayUnits.cpp) ──
    /// The choice, its UNITS row and View menu, and the file's memory of it: the
    /// control the cube window uses too. Made on first use.
    QPointer<BrightnessUnitControl> m_brightness;
    QPointer<QMenu> m_menuUnits;
    BrightnessUnitControl *brightnessControl();
    void addBrightnessDisplaySection(QVBoxLayout *rootLay);
    /// The unit the values are named in: the one chosen, else the file's own.
    QString shownBunit() const;
    /// The unit a layer's own values are in, for its colour bar: the brightness unit shown for
    /// that layer for an intensity map, degrees for a polarisation angle, none for a ratio or
    /// an index, rad/m^2 for a rotation measure.
    QString layerValueUnit(int layerRow);
    /// The unit the values of layer @p layerRow are named in: the base image's choice, or the
    /// one chosen for that layer (#882), else the unit of its file.
    QString layerShownUnit(int layerRow);
    /// The name of the base layer, elided and marked "(base)", when the window holds more than one
    /// layer; empty with one. A region's numbers are measured on the base only, so they say so (#948).
    QString baseLayerLabel(int maxChars = 34) const;
    /// The unit of the file of layer @p layerRow: the base image's, or the BUNIT of another
    /// layer's own file, whatever the layer is shown in.
    QString layerFileUnit(int layerRow);
    /// Point the Show-as row at the selected layer: the base image, another layer (its own
    /// file unit and choice), or nothing for a map computed in this window (#882).
    void syncBrightnessRow();
    /// A unit was chosen for the selected layer, not the base: its values, colour range and
    /// contours are rescaled in place and the layer keeps the unit.
    void onLayerUnitChosen(const QString &unit, const QString &fits, double scale);
    /// The plain view's colour bar says the unit of the layer it shows (layerValueUnit).
    void refreshColourBarTitle();
    /// The BUNIT spelling of the unit shown, empty for the file's own (what an export
    /// is asked to come out in).
    QString brightnessDisplayUnit() const;
    /// The colour bar and the Inspector name the unit shown.
    void refreshShownUnit();
    /// Rescale what the user fixed by @p factor and read the image again in the unit now shown.
    void reloadForBrightnessUnit(double factor);
    /// The unit beside the colour map editors' Min and Max.
    void refreshValueUnits();
    void reloadBaseImage();
    void startRemotePreviewLoad();
    /// The next loads keep the camera: they are the same image in another unit.
    bool m_reloadKeepsView{ false };
    /// The file of the selected layer (the window's own file for the base image).
    QString selectedLayerPath() const;
    /// The BUNIT of the selected layer: the base image's from its metadata, another
    /// layer's from its FITS header, read once per file.
    QString selectedLayerBunit();
    QHash<QString, QString> m_layerBunit;   ///< layer file -> BUNIT ("" when it has none)
    /// Layer file -> its header cards (empty when the read failed), read once:
    /// the unit and the beam of a selected layer come from them.
    QHash<QString, QStringList> m_layerCards;
    QStringList selectedLayerCards();
    /// A layer file's header cards, read once per file and cached (also when the
    /// read failed): the one reader for the unit, beam and wavelength of layers.
    QStringList layerCardsForPath(const QString &path);
    /// A layer's wavelength in metres from its header (WAVELENG…, or a FREQ/WAVE
    /// axis), NaN when it gives none: orders the RGB composite's channels.
    /// With @p fetch false only the header cards already read are used (NaN until
    /// then): nothing goes to the backend on the calling, GUI, thread.
    double layerWavelengthMetres(int row, bool fetch = true);
    /// Read a layer file's header cards on a worker thread, once per file, and
    /// cache them; the polarisation gate is refreshed on the GUI thread when they are
    /// in. A header already cached or already being read is not asked for again.
    void readLayerCardsAsync(const QString &path);
    QSet<QString> m_layerCardsPending;
    /// The Dataset card's two fields that follow the selected layer.
    QPointer<QLabel> m_activeLayerValueLabel;
    QPointer<QLabel> m_layerCountValueLabel;

    // Polarization vector overlay
    vtkNew<vtkPoints> m_polVecPoints;
    vtkNew<vtkCellArray> m_polVecCells;
    vtkNew<vtkPolyData> m_polVecData;
    vtkNew<vtkActor> m_polVecActor;
    bool m_polVecsVisible{ false };
    int m_polVecGridStep{ 12 };
    double m_polVecScale{ 1.0 };
    double m_polVecSnrMin{ 3.0 };

    QPointer<QAction> m_actExportCatalogue;
    QPointer<QAction> m_actVlkbSources;
    QPointer<QAction> m_actVlkbFilaments;
    QPointer<QAction> m_actVlkbBubbles;
    QPointer<QAction> m_actVlkbQuery;
    QPointer<QAction> m_actLoadStokesCompanions;
    QPointer<QAction> m_actComputeStokesP;
    QPointer<QAction> m_actComputeStokesPA;
    QPointer<QAction> m_actComputeStokesFrac;
    QPointer<QAction> m_actComputeStokesPdebiased;
    QPointer<QAction> m_actComputeSpectralIndex;
    QPointer<QAction> m_actComputeFaradayRM;
    QPointer<QAction> m_actTogglePolVecs;

    void detectAndLoadStokesCompanions();
    QFutureWatcher<StokesListing> m_stokesListingWatcher;
    void onStokesListingReady(const StokesListing &listing);
    /// Queue of (path, "Stokes Q"-style label) waiting for the single layer
    /// loader. Loading is asynchronous through one watcher, so companions have
    /// to go in one at a time or all but the last are silently dropped.
    /// One layer waiting for the single layer-load pipeline.
    struct PendingLayerLoad
    {
        QString path;
        QString displayName;
        /// True for a member of an all-or-nothing set (the Stokes companions):
        /// if one fails the rest are abandoned, because half a Stokes set is
        /// worse than none and the user cannot see which half they got. False
        /// for independent layers — six VLKB cutouts are six answers, and one
        /// failing is no reason to drop the other five.
        bool partOfSet{ false };
        /// Set by the "Add Anyway" answer to a refused layer: the queue is the
        /// only way back in when another load started while the dialog was up.
        bool ignoreOverlap{ false };
        /// What the layer had before its window was rebuilt (#861); invalid for a
        /// layer that is new.
        visivo::removal::LayerDisplay display;
    };
    /// What the layer now loading is to look like once it is in (from the queue).
    visivo::removal::LayerDisplay m_pendingLoadDisplay;
    /// The base image's settings to put on it when its pixels arrive (see
    /// setBaseDisplayAfterLoad); cleared once applied.
    visivo::removal::LayerDisplay m_pendingBaseDisplay;
    /// The layers that were opened as a cube (one plane of it is shown), by actor.
    QList<vtkWeakPointer<vtkImageSlice>> m_cubeLayerActors;
    bool layerIsCube(int row) const;
    visivo::removal::LayerDisplay captureLayerDisplay(int row) const;
    void applyLayerDisplay(int row, const visivo::removal::LayerDisplay &display);
    /// Used by the Stokes companion sequence and by a multi-dataset VLKB
    /// download, which would otherwise drop every layer after the first — the
    /// viewer loads one at a time, and "busy" used to mean "discarded".
    QList<PendingLayerLoad> m_pendingLayerLoads;
    /// The failure message currently on screen. A batch of cutouts can fail one
    /// after another, and one dialog per failure buries the window.
    QPointer<QMessageBox> m_layerFailureDialog;
    /// Failures not shown because that dialog was already up.
    int m_suppressedLayerFailures{ 0 };
    /// Whether the load currently running belongs to such a set.
    bool m_currentLoadPartOfSet{ false };
    /// True while the companion search is inside a nested event loop (backend
    /// listing, file chooser), which leaves the menu action clickable.
    bool m_stokesDiscoveryActive{ false };
    void startNextQueuedLayerLoad();
    /// Start the next queued layer IF nothing is loading. Called wherever the
    /// viewer stops being busy — the layer loader, the preview and full-res
    /// image loads, the Stokes listing — because a cutout that arrived during
    /// any of those was queued and then waited for a pump that never came.
    void pumpLayerQueue();
    int findLayerByStokesRole(StokesRole role) const;
    /// What a layer's values are multiplied by to be in the unit the base layer is
    /// shown in (a brightness unit rescales the base only; see StokesUnits.h).
    double layerUnitFactor(int layer) const;
    void computeStokesP();
    void computeStokesPA();
    void computeStokesFractional();
    void computeStokesPdebiased();
    void computeSpectralIndex();
    void computeFaradayRM();
    void addDerivedLayer(vtkSmartPointer<vtkImageData> data,
                         const QString &name, StokesRole role,
                         const QString &colorMap,
                         double rangeMin, double rangeMax);
    /// False when there is nothing valid to draw (missing or mismatched Q/U):
    /// the caller must then not switch the overlay on.
    bool rebuildPolarizationVectors();
    void setPolVectorsVisible(bool vis);
    double beamAreaPixels() const;
    bool hasBeamInfo() const;
    QString stokesRoleLabel(StokesRole r) const;
};

#endif
