#ifndef vtkWindowCatalogue3D_h
#define vtkWindowCatalogue3D_h

#include "Catalogue3DParser.h"
#include "CatalogueToolGate.h"
#include "CataloguePlacement.h"
#include "CatalogueSelectionKey.h"
#include "CatalogueSelectionState.h"
#include "LinkedCameraSync.h"
#include "PaneGrid.h"
#include "ResultTabs.h"
#include "ParticlePaneState.h"
#include "ParticleSplatDefaults.h"
#include "SharedRows.h"
#include "SnapshotTimelineSteps.h"
#include "ToolSettingsStack.h"

#include "app/BackendClient.h"
#include "app/SampProtocol.h"
#include "app/CosmologyModel.h"
#include "app/PointTableDisplay.h"
#include "app/VrLink.h"

#include <vtkFloatArray.h>   // vtkSmartPointer<vtkFloatArray>::New() in a member initialiser
#include <vtkNew.h>
#include <vtkPoints.h>   // vtkSmartPointer<vtkPoints>::New() in a member initialiser
#include <vtkSmartPointer.h>

#include <QDockWidget>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QJsonObject>
#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QPointer>
#include <QStringList>
#include <array>
#include <string>
#include <functional>
#include <optional>

#include "Bar3dPlacement.h"
#include "SubfindTargetFraming.h"

#include <vector>

class ObjectPropertiesDialog;
class BlackHoleHistoryDialog;
class SimulationDiagnosticsDialog;
class FieldFilterEditor;
class RegionFilterEditor;
class ParticleSmoothBlock;
class WorkspaceChrome;
class PaneToolbar;

// VTK forward declarations
class vtkActor;
class vtkBillboardTextActor3D;
class vtkCellArray;
class vtkCamera;
class vtkCubeAxesActor;
class vtkCubeSource;
class vtkGenericOpenGLRenderWindow;
class vtkFloatArray;
class vtkGlyph3DMapper;
class vtkIntArray;
class vtkLookupTable;
class vtkMaskPoints;
class vtkOrientationMarkerWidget;
class vtkPoints;
class vtkPolyData;
class vtkPolyDataAlgorithm;
class vtkPolyDataMapper;
class vtkRenderer;
class vtkSphereSource;
class vtkArrowSource;
class vtkAppendPolyData;
class QAction;
class VrHeadsetDialog;
class QCheckBox;
class QComboBox;
class QDialog;
class QDoubleSpinBox;
class QListWidget;
class QPushButton;
class QLabel;
class QToolButton;
class QTextEdit;
class QTableView;
class Catalogue3DTableModel;
class MainWindow;
class QMenu;
class InspectorPanel;
class QStackedWidget;
class QSlider;
class QSpinBox;
class QNetworkReply;
class QTimer;
class QFormLayout;
class LUTCustomizerDialog;
class VolumeColorbar;
class ColourBarColumn;
class vtkImageData;
class RemotePointView;
class RaytraceOutput;
namespace visivo {
struct SimulationContext;
}
class RaytraceSettingsPanel;
class RaytraceViewport;
class ParticleLayersPanel;
class QFrame;
struct AnalysisProduct;
class QFormLayout;
class QVBoxLayout;
class RemoteRenderWidget;
class vtkPointGaussianMapper;
class vtkToneMappingPass;
class vtkPiecewiseFunction;
class AssistantPanel;
QT_BEGIN_NAMESPACE
namespace Ui {
class vtkWindowCatalogue3D;
}
QT_END_NAMESPACE

// Result struct for the background filter query task
struct Catalogue3DFilterTaskResult
{
    bool valid{ false };
    QString error;
    std::vector<Catalogue3DEntry> entries;
    std::vector<Catalogue3DEntry> unplaced;   ///< rows with no distance (issue #265)
    QString statusMsg;
    int totalRows{ 0 };
    /// Rows the backend returned, before invalid ones were skipped: what a
    /// page consumed, which is what the next page's offset moves by.
    int returnedRows{ 0 };
    int step{ 1 };   ///< number of disjoint sample phases
    int limit{ 0 };  ///< the page size that step was taken for
    QMap<QString, int> skippedByReason;   ///< rows left out of the page, and why (issue #864)
};

// Result struct for the background cosmology recalculation task
struct Catalogue3DCosmologyTaskResult
{
    bool valid{ false };
    QString error;
    QString model;
    /// The custom model the distances were computed with, when model is "Custom".
    visivo::cosmology::Model custom;
    /// Rows with a redshift above the custom-model route's z ≤ 20: they HAVE a
    /// redshift, so they are not "without a usable one", and they are placed
    /// by the fallback (catalogue distance, else local Planck18).
    int beyondRange{ 0 };
    // Computed comoving distances in Mpc, same order as the entries vector at
    // submission time.  Empty on error.
    std::vector<double> distancesMpc;
};

// How to name a catalogue that is not a file the user picked: a table
// received over SAMP is staged on the backend under a hashed name, which means
// nothing to the user. Empty: the file's own name.
struct Catalogue3DLabel
{
    QString displayName;          ///< shown wherever the file's name would be
    bool temporaryCopy{ false };  ///< a staged copy: its path is not shown as the data's
};

// ---------------------------------------------------------------------------
// vtkWindowCatalogue3D
//
// A standalone QMainWindow that renders a CSV catalogue in 3D space.
// Each source is positioned via RA/Dec/distance (or redshift) converted to
// Cartesian coordinates. Morphology drives discrete color coding; hover and
// click interaction expose source metadata in a side panel.
// ---------------------------------------------------------------------------
class vtkWindowCatalogue3D : public QMainWindow
{
    Q_OBJECT

public:
    // `paths` (optional) opens several catalogue files of the same format as ONE
    // concatenated catalogue; `filepath` is the primary/label path. Empty or
    // single-element `paths` behaves as a normal single-file open.
    // `label` (optional) names a catalogue whose file name means nothing to
    // the user (one received over SAMP).
    explicit vtkWindowCatalogue3D(const QString &filepath, const QString &backendUrl,
                                  const QString &backendToken,
                                  const QStringList &paths = QStringList(),
                                  const Catalogue3DLabel &label = Catalogue3DLabel(),
                                  QWidget *parent = nullptr,
                                  vtkWindowCatalogue3D *comparisonSource = nullptr);
    ~vtkWindowCatalogue3D() override;

    // ── SAMP row linking (issue #130, vtkWindowCatalogue3D_Samp.cpp) ──────────
    /// The key SAMP row messages are matched on: the backend path of a
    /// single-file catalogue. Empty for a combined (multi-file) one: its rows
    /// are numbered across all its files, which no other tool's table is.
    QString sampTableKey() const;
    /// Rows of the whole table on the backend (not only those loaded here).
    qint64 tableRowCount() const
    {
        return this->m_tableRows > 0 ? this->m_tableRows : static_cast<qint64>(this->m_totalCount);
    }
    QString cataloguePath() const { return this->filepath; }
    /// The catalogue opened on the backend and some rows loaded.
    /// The catalogue opened and its first rows loaded (a failed open leaves a
    /// window saying so).
    bool catalogueOpened() const
    {
        return !this->remoteDatasetId.isEmpty() && this->m_openFailedAtMs < 0;
    }
    /// When the first load failed, just before its error box (ms since the
    /// epoch; -1: it did not fail).
    qint64 openFailedAtMs() const { return this->m_openFailedAtMs; }
    /// Time the byte-order question (issue #165) was up during the open: the
    /// user's, not the open's ("Last 5 jobs").
    qint64 byteOrderPromptMs() const { return this->m_byteOrderPromptMs; }
    bool hasLoadedRows() const { return !this->remoteDatasetId.isEmpty() && !this->entries.empty(); }
    /// table.highlight.row: select the source of original-table row @p row and
    /// fly to it, as a click on it would. False (and a status line saying so)
    /// when that row is not among the rows loaded here.
    bool highlightSampRow(qint64 row, const QString &from);
    /// table.select.rowList: mark the sources of @p rows (original-table
    /// rows) and say how many there are; an empty list clears the marks.
    void selectSampRows(const QList<qint64> &rows, const QString &from);
    /// The particle picked here and the SubFind object selected in the session
    /// as places to centre a 3-D region on (#414); none when there is none.
    std::optional<visivo::selection::RegionCentre> pickedRegionCentre() const;
    std::optional<visivo::selection::RegionCentre> subfindRegionCentre(QString *why = nullptr) const;

private slots:
    void toggleLabels(bool checked);
    void toggleMorphColors(bool checked);
    void scaleChanged(int value);
    void resetCamera();
    void applyCameraPreset(double azimuth, double elevation);
    void updateGeometryMode();
    void updateSizeMode();
    void toggleSceneAxes(bool checked);
    void toggleBoundingBox(bool checked);
    void toggleShells(bool checked);
    void syncTableSelection(int index);

    /// Apply scientific-copilot visualisation directives to this catalogue view.
    /// Only camera control (reset_camera) applies to a point cloud; other
    /// directives (colormap/threshold/render mode — cube/image only) are ignored.
    /// The camera is snapshotted first so undoCopilotActions() can restore it.
    void applyCopilotActions(const QList<QJsonObject> &actions);
    void undoCopilotActions();   ///< revert the last copilot camera change

signals:
    void sourceSelectionChanged(int index);
    /// The user selected the source of original-table row @p row (a click in
    /// the view or the table, never a SAMP message): for table.highlight.row.
    void sampRowActivated(const QString &tableKey, qint64 row);
    /// Emitted when a session-expiry error is detected and the user requests
    /// that the dataset be reopened.  Connect to MainWindow::doOpenCataloguePath.
    void reopenRequested(const QString &filepath, const QStringList &paths = QStringList());
    /// The filters the rows were last queried with changed (Apply, or a
    /// failed query that put the previous ones back): Selection Diagnostics
    /// follows these, not the list being edited.
    void appliedFiltersChanged(const std::vector<BackendTabularFilter> &filters);

protected:
    // Refuse to close (and self-delete via WA_DeleteOnClose) while a large scene
    // build is pumping the event loop — that would delete the window under
    // buildScene() and use-after-free its members.
    void closeEvent(QCloseEvent *event) override;

private:
    enum class GeometryMode
    {
        Ellipsoid,
        Sphere,
        Point,
        Cross,
        Velocity,   // arrows oriented by vx/vy/vz, scaled by speed
        Gaussian,   // emissive Gaussian splats (a simulation's particles)
        Raytraced,  // ray-traced on the GPU (RaytraceViewport, issue #101)
        Components, // several particle types composed on the backend (issue #394)
    };

    enum class SizeMode
    {
        Fixed,
        MajorAxis,
        Lls,
        Flux,
    };

    // ── Control pages ─────────────────────────────────────────────────────────
    // Built once, then mounted in the two docks the image and cube viewers use:
    // the view controls in the LEFT column under Session Data (design #1d — the
    // rendering controls live beside what is being rendered), the source info
    // and the filters in the RIGHT Inspector. They used to live in a rail of
    // their own that existed nowhere else in the application.
    QPointer<QWidget> m_pageViz;
    QPointer<QWidget> m_pageFilters;
    QPointer<QAction> actionShowControlsSidebar;   ///< "Inspector Panel"
    QPointer<QAction> m_actionSessionPanel;        ///< "Session Data Panel"
    void buildControlPages();

    // ── Shared viewer chrome ──────────────────────────────────────────────────
    // The command bar (path · kind tag · ⌘K · backend chip) and the status rail
    // the image and cube viewers have always had. This window is a viewer too.
    WorkspaceChrome *m_workspaceChrome{ nullptr };
    void setupViewerChrome();
    /// Session Data on the left, Inspector on the right — the same two docks as
    /// the image and cube viewers, with this window's pages mounted in them.
    void setupWorkspaceDocks();
    /// The filter list widget shows @p activeFilters (a pane that took the host's).
    void syncFilterList();
    /// Re-word the command bar's kind tag and the cosmology status line from the
    /// CURRENT state. Both were written once at startup, so a filter or another
    /// page of sources left the bar claiming the number the window opened with.
    void refreshViewerChrome();
    /// "3D Catalogue, <name>  (100000 of 150000 sources)".
    void updateWindowTitle();
    Catalogue3DLabel m_label;
    /// "win N" in the VISIVO_PANE_DEBUG timing log (#625): the order the windows were made in.
    QString m_debugName;
    /// The catalogue's name as shown: the label's, else the file's.
    QString shownName() const;
    /// The command bar's tag of a table of particles: VBT, GADGET (#31).
    QString particleTag() const;
    /// Show Load more / Load all when the backend holds more rows than loaded.
    void updateLoadMoreButtons();
    /// A full local materialisation is useful for modest tables, but becomes
    /// counterproductive once rows x columns would create tens of millions of
    /// QVariant values in the desktop process.  The backend can still query the
    /// complete table and Load more can refine its representative sample.
    bool canLoadAllLocally() const;
    QPointer<QToolButton> m_kindTag;
    /// The two Inspector rows that do not stay put: the count changes with a
    /// filter or another page of sources, and the session changes when an
    /// expired one is recovered. Held as widgets because re-running
    /// setProperties() would delete the Source Info section mounted under them.
    QPointer<QLabel> m_propSources;
    QPointer<QLabel> m_propSession;
    /// Metadata returned for a Gadget snapshot and its selected particle type.
    /// Kept so the Inspector can state stored units and physical conversions.
    QJsonObject m_snapshotMetadata;
    QJsonObject m_componentMetadata;
    /// What the kind tag opens: the catalogue's columns and which of them the
    /// backend recognised as coordinates — this window's answer to the image
    /// viewer's FITS header.
    void showCatalogueFieldsDialog();
    /// Under the cosmology controls: which model the positions on screen were
    /// computed with, and how many sources it moved.
    QPointer<QLabel> m_cosmologyStatus;
    /// Under it (issue #265): how many sources are placed, unplaced for want of
    /// a distance, and placed from cz < 1000 km/s. The list of the unplaced ones
    /// is a tool (Tools > Cosmology), no longer a button of the left dock.
    QPointer<QLabel> m_placementStatus;
    QPointer<QAction> m_actionUnplaced;
    int m_unplacedCount{ 0 };   ///< sources left out for want of a distance
    /// A plain table of points may be marked as particles or as objects
    /// (ParticleTableRule.h); a snapshot or a VBT is not asked.
    bool m_particleChoiceOffered{ false };
    /// Particles by the rule or the user's choice, not by the file's format:
    /// no snapshot timeline (its files are not known to be a run's outputs).
    bool m_particlesByRule{ false };
    void setParticleChoice(bool particles);
    void refreshPlacementStatus();
    /// The "Unplaced sources" table: Name, RA, Dec, cz [km/s], Reason.
    void showUnplacedSources();
    QPointer<QDialog> m_unplacedDialog;
    /// The rows the open table lists, to rebuild it when they change.
    std::vector<qint64> m_unplacedDialogKey;
    std::vector<qint64> unplacedRowKey() const;
    /// H0 of the applied cosmology into the schema, for the redshift-space
    /// distance (issue #260). Called wherever m_appliedCosmologyModel changes.
    void applyHubbleConstant();

    // ── Scientific copilot ────────────────────────────────────────────────────
    AssistantPanel *m_copilot{ nullptr };
    /// State captured before the copilot's last batch of changes, so Undo can
    /// restore exactly that batch. Each ``*Captured`` flag guards its own field.
    struct CopilotUndo
    {
        bool cameraCaptured{ false };
        double position[3]{ 0, 0, 0 };
        double focalPoint[3]{ 0, 0, 0 };
        double viewUp[3]{ 0, 0, 1 };
        double parallelScale{ 1.0 };
        QJsonObject rayCamera;   // the ray-traced or components view's, when shown
        bool scaleCaptured{ false };
        QString scaleText;
        bool colorFieldCaptured{ false };
        QString colorFieldText;
    } m_copilotUndo;

    // ── Setup ──────────────────────────────────────────────────────────────
    void setupRenderer();
    /// Apply: the edited filter list becomes the applied one, then the rows
    /// are queried with it.
    void applyFilter();
    /// Adds ``field = value`` to the filters and applies them (the
    /// ray-traced view's "Show gas only").
    void addAndApplyFilter(const QString &field, const QString &value);
    /// The rows queried again with the applied filters (Load all, attribute
    /// hydration): edits not yet applied stay unapplied.
    void queryAppliedFilters();
    /// @p why decides whether the camera is kept (rebuildKeepsCamera).
    void buildScene(SnapshotTimelineSteps::Rebuild why = SnapshotTimelineSteps::Rebuild::NewRows);
    /// Linked, and another window of the group is still open.
    bool linkedWithPeers() const;
    void buildLabels();
    void buildShells();
    void updateGlyphPipeline();
    void updateGlyphScales();
    /// ``newSplatBasis``: the points moved, so the splats' box and number of
    /// points are taken again; false keeps those of the table with no filter.
    void updatePointPositions(bool newSplatBasis = true);
    void updateColorMapping();
    void ensureCatalogueDock();
    /// The line above the table that says why it is empty (a first query that
    /// failed, issue #723) with a Retry, or hides it again.
    void showTableNotice(const QString &text);
    void hideTableNotice();
    /// What the user should know about the rows that came in: what the backend
    /// did to the table (repeated rows merged) and the rows left out, with the
    /// reason. Shown above the table and in the status line's tooltip.
    QString loadNoteText() const;
    void refreshLoadNote();
    /// A table whose positions are Galactic l/b (the VLKB's): opens in that
    /// frame, and has no redshift for the cosmology controls to act on.
    void applyGalacticLayout();
    void refreshCatalogueTable();
    void populateMappingControls();
    void updateDockSelectionDetails();
    QStringList numericRawFieldNames() const;
    bool rawFieldValue(const Catalogue3DEntry &entry, int fieldIndex, double &value) const;
    double mappedAxisValue(const Catalogue3DEntry &entry, const QString &mappingKey) const;
    double mappedSizeValue(const Catalogue3DEntry &entry, bool &ok) const;
    double mappedColorValue(const Catalogue3DEntry &entry, bool &ok) const;
    QString fallbackDetailsText(const Catalogue3DEntry &entry) const;

    // ── Morphology LUT ─────────────────────────────────────────────────────
    void buildMorphologyLut();
    // Returns the RGB triple for a given morphology string (deterministic).
    static std::array<double, 3> morphologyColor(const QString &morph, int fallbackIndex);

    // ── Interaction ─────────────────────────────────────────────────────────
    // Called by the VTK mouse observer (MouseMove / LeftButton Press+Release).
    void onMouseEvent(unsigned long eid);
    // Projects all source points to display space; returns index of nearest
    // within hoverThresholdPx, or -1.
    int pickNearestSource(int displayX, int displayY) const;
    /// The same over a view of @p width x @p height pixels seen by @p camera
    /// (the Remote or ray-traced view's, not this window's renderer).
    int pickNearestSource(vtkCamera *camera, double width, double height, int displayX,
                          int displayY) const;
    void setHoveredSource(int idx);
    void setSelectedSource(int idx);
    /// Brings source @p idx to the middle of the view on screen (local,
    /// Remote or ray-traced). @p frame: a SubFind target is framed by its
    /// radius; otherwise the distance is divided by @p zoomFactor. A SAMP
    /// highlight only recentres (recentreLocalView) and never reframes.
    void centerOnSource(int idx, double zoomFactor = 3.0);
    /// SAMP: the local view looks at source @p idx from where it is.
    void recentreLocalView(int idx);
    /// The radius a SubFind target is framed by, and its column; 0 when the
    /// table is not a SubFind catalogue or the row has none.
    double framingRadius(int idx, QString *field = nullptr) const;
    /// The x, y, z columns of the selected row, as a profile centre
    /// (issue #426); none without a selection or those columns.
    std::optional<std::array<double, 3>> selectedPosition() const;
    /// The SubFind group or subhalo selected in a catalogue window of the
    /// same backend session, as a profile centre; none when there is none.
    std::optional<visivo::profiles::CentreChoice> subfindTargetInSession() const;
    /// The row @p entry of this SubFind catalogue as a profile centre, with the
    /// columns of the catalogue (which radii it can give).
    visivo::profiles::CentreChoice centreChoiceOf(const Catalogue3DEntry &entry) const;
    /// The object selected in THIS window as a centre (none when this is no
    /// SubFind catalogue or nothing is selected): "Profiles of this object".
    std::optional<visivo::profiles::CentreChoice> selectedSubfindObject() const;
    /// What a movie of this view needs to know of the simulation (issue #395):
    /// the date and scale of the output on screen, the run's outputs, and the
    /// SubFind object picked in a catalogue of the session to follow.
    visivo::SimulationContext simulationContext() const;
    /// The dataset of another open table of the same snapshot and backend
    /// session holding the particles of Gadget @p type, empty when none is open.
    QString openParticleDatasetInSession(int type) const;
    /// The open gas of the snapshot this SubFind catalogue belongs to, for the
    /// profiles and star formation of its object; null with @p why when there is none.
    vtkWindowCatalogue3D *gasWindowOfSnapshot(QString *why) const;
    /// The Selection Diagnostics dialog of this table (not shown); @p target
    /// replaces the SubFind target of the session as the centre when given.
    SimulationDiagnosticsDialog *createDiagnosticsDialog(
            std::function<std::optional<visivo::profiles::CentreChoice>()> target = {});
    /// "Profiles of this object" / "Star formation of this object" from this
    /// SubFind catalogue: the diagnostics of its gas with the selected object as the
    /// centre. The window of the tool's last run when it is for the same object, else a
    /// new one, parameters detached; null, with a message, when it cannot run.
    SimulationDiagnosticsDialog *openObjectDialog(bool starFormation);
    // ── Diagnostics tools, parameters in the Inspector (issue #685) ──────────
    /// The stack behind Inspector > Parameters, as the cube and image windows have it.
    ToolSettingsStack m_toolSettings{ [this]() { return m_workspaceChrome; } };
    /// The result window of each diagnostics tool, while the tool is on or its
    /// result is still on show; the dialog also owns the tool's block.
    std::array<QPointer<SimulationDiagnosticsDialog>, CatalogueToolGate::kToolCount>
            m_diagnostics;
    /// Switch a diagnostics tool (CatalogueToolGate::hasParameterBlock) on or off: its
    /// block mounted in, or taken off, the Inspector's Parameters tab. On, when the tool
    /// cannot run, says why and puts its action back off.
    void setDiagnosticsToolOn(CatalogueToolGate::Tool tool, bool on);
    /// The same for Smoothed Slice / Cube and Velocity Field (issue #818): the block is
    /// made when the tool goes on, and deleted, with a run still out given up, when it goes
    /// off or the window closes.
    void setSmoothToolOn(CatalogueToolGate::Tool tool, bool on);
    /// The smoothing block of each of the two tools (Smoothed Slice / Cube, Velocity Field),
    /// while the tool is on.
    std::array<QPointer<ParticleSmoothBlock>, 2> m_smoothBlocks;
    /// The Parameters tab's caption of a diagnostics tool.
    static QString diagnosticsCaption(CatalogueToolGate::Tool tool);
    /// "Object Properties…": the stellar mass, black-hole mass and SFR of every object of
    /// this SubFind/FoF catalogue (issue #596). One dialog per window, raised again when asked
    /// for again; it selects and frames objects here, and follows the selection made here.
    void openObjectProperties();
    /// "Black-Hole History…" from a black-hole particle table (issue #708): the history of the
    /// black hole selected here, by its ID, from the run's `blackhole_details` logs. One window
    /// per table, which draws the next black hole picked as well.
    void openBlackHoleHistory();
    /// Whether this table is a snapshot's black holes (Gadget type 5) with an ID column.
    bool isBlackHoleTable() const;
    /// Selects the object at row @p sourceRow of this catalogue (its row in the table as
    /// opened on the backend) and, with @p frame, frames it as a double-click does. False,
    /// with a line on the status bar, when the row is not among those loaded here.
    bool selectCatalogueRow(qint64 sourceRow, bool frame);
    /// The same object as a group or subhalo of its catalogue, to copy its
    /// particles out of the snapshot (#601).
    std::optional<visivo::crop::Object> subfindObjectInSession() const;
    /// The catalogue window and the source in it that both answer from.
    /// @p ofThisSnapshot: only a catalogue of the snapshot this table is of (a
    /// Gadget particle table; the files and headers tell, see
    /// visivo::profiles::catalogueMatchesSnapshot), so an object of another
    /// output open beside it is never taken; @p why then says what is missing.
    const vtkWindowCatalogue3D *subfindWindowInSession(const Catalogue3DEntry **picked,
                                                       bool ofThisSnapshot = false,
                                                       QString *why = nullptr) const;
    /// Whether the SubFind catalogue @p catalogue is of this table's snapshot.
    bool isSnapshotOf(const vtkWindowCatalogue3D *catalogue) const;
    /// A double-click on the Remote or ray-traced view (they have no VTK
    /// picker): picks the nearest marker with that view's camera and frames it.
    void frameSourceAtViewPoint(QWidget *view, const QPoint &pos);
    /// centerOnSource once the shown view's @p camera is known (@p error:
    /// why there is none).
    void frameSourceWithCamera(const CatalogueSelection::Key &key, double zoomFactor,
                               const QJsonObject &camera, const QString &error);
    bool eventFilter(QObject *watched, QEvent *event) override;

    // ── UI helpers ──────────────────────────────────────────────────────────
    void updateInfoPanel();
    /// "Distance 12.3 Mpc, from z (comoving, Planck18)", and "cz < 1000 km/s:
    /// uncertain" when that applies (issue #265): the pick readout's lines.
    QStringList pickDistanceLines(const Catalogue3DEntry &e) const;
    /// After the rows were placed again (model, distance mode): the selected
    /// source's marker, panel and table row follow it (issue #298).
    void refreshSelectionAfterReplacement();
    // Reposition and resize a highlight sphere to sit on source[idx].
    /// The marker's radius from the data alone: the glyph it wraps, or a
    /// fraction of the particles' mean spacing (highlightRadius then keeps it
    /// to a few pixels on screen, SelectionMarkerSize.h).
    double highlightRadiusInData(int idx, double radiusFactor, bool wrapsGlyph) const;
    /// Re-sizes the hover and selection markers for the current camera.
    void refreshHighlightSizes();
    /// Leaves out the box axis the camera looks along, whose title and labels
    /// would be drawn as a streak (CubeAxesEdgeOn.h).
    void hideEdgeOnAxes();
    /// Gives each box axis its title, or blanks it while it is looked along.
    void applyCubeAxesFaces();
    std::array<std::string, 3> m_cubeAxisTitle;
    std::array<bool, 3> m_cubeAxisShown{ true, true, true };
    unsigned m_cubeAxesRefreshes{ 0 };   ///< see visivo::boxAxisRangeTop
    unsigned long m_markerObserverTag{ 0 };   ///< renderer StartEvent → markers, edge-on axes
    void updateHighlightSphere(vtkSphereSource *sphere, vtkActor *actor, int idx,
                               double radiusFactor);

    // ── Coordinate frame ────────────────────────────────────────────────────
    enum class CoordFrame { FK5_J2000, Galactic, Supergalactic };
    CoordFrame activeFrame{ CoordFrame::FK5_J2000 };
    // Recompute sceneX/Y/Z for all current entries using activeFrame.
    // FK5_J2000: no-op (parser already computes in this frame).
    // Galactic:  converts raw raDeg/decDeg → (l,b) then to Cartesian.
    void applyFrameToEntries();

    // ── Cosmology ────────────────────────────────────────────────────────────
    // Trigger async recalculation of distances using the selected model.
    // For Planck18 simply clears the per-entry distanceMpc override (reuses
    // the local computation), otherwise calls the backend batch endpoint.
    void triggerCosmologyUpdate();
    void onCosmologyFinished();
    /// The model the selector names, as a full model: a preset, or the custom
    /// model the user handed over from the calculator (issue #29).
    visivo::cosmology::Model selectedCosmology() const;
    /// The backend draws the positions itself (the server-side point view or
    /// the ray-traced view) and knows the presets only.
    bool serverDrawsPositions() const;
    /// Put the selector back on Planck18 when a server-drawn view is turned on
    /// under the custom model, and say why.
    void dropCustomCosmologyForServerView(const QString &view);
    /// Tools ▸ Cosmology Calculator, opened on the model the sources use.
    void openCosmologyCalculator();
    /// Open a second quantity of this simulation without reopening its backend dataset.
    void openQuantityComparison();

    // ── Comparison panes (#604, vtkWindowCatalogue3D_Panes.cpp) ──────────────
    // The window is the HOST of a 1 / 2 / 4 pane grid (PaneGrid, with the toolbar above it
    // PaneToolbar, both shared with the cube window) from the moment it opens, on one pane:
    // itself. Compare Quantity (or choosing 2 / 4 in the toolbar) adds a PANE to this window
    // rather than opening another one. Each pane is the view of a comparison window of the same
    // group; that window stays, hidden, as the owner of the pane's controls, rows and
    // link state. So the linking above (camera, selection, representation, unlink per
    // view) is unchanged: a pane is a group member whose view sits in the host's grid.
    QPointer<PaneGrid> m_paneGrid;                 ///< host only (a pane made for comparison has none)
    QPointer<QWidget> m_paneRoot;                  ///< the toolbar + grid that replaced the view
    QPointer<PaneToolbar> m_paneToolbar;           ///< 1/2/4, Linked, chips: the cube's strip
    /// A second click on the "2" segment flips the split: the user's choice for two panes
    /// (true: one above the other) over the width heuristic. Not kept between windows.
    std::optional<bool> m_paneStackedOverride;
    QPointer<QToolButton> m_paneRenderChip;        ///< the toolbar's "render" chip (Match rendering)
    std::array<QPointer<vtkWindowCatalogue3D>, 4> m_paneWindows;   ///< host: slot -> window
    int m_paneCount{ 1 };
    int m_activePane{ 0 };
    /// Whether the two-pane layout drawn now is one above the other: decided in setPaneCount
    /// from the width at that moment, and used by everything that asks which slots are shown.
    bool m_paneStacked{ false };
    /// A saved layout is being rebuilt: nothing is stored until it is complete.
    bool m_restoringPanes{ false };
    /// A second pane was added at some point: only then does a change of layout rewrite (or
    /// clear) the comparison saved for the table.
    bool m_hadComparisonPanes{ false };
    /// The window whose grid shows this window's view (a pane), else null.
    QPointer<vtkWindowCatalogue3D> m_paneHost;
    /// This window's product scope in ProductRegistry: its Session Data lists what it owns.
    QString m_ownerScope;
    /// The controls page the host's left dock shows now (the active pane's).
    QPointer<QWidget> m_paneControlsPage;
    QPointer<QWidget> m_paneFiltersPage;   ///< the Inspector's filter section: the active pane's
    /// closeEvent ran: a second close (a timeline step closes every old window, and
    /// a host closes its panes) must not release the dataset twice.
    bool m_closed{ false };
    QPointer<QTimer> m_paneRestoreTimer;
    /// The window that adds panes: this one, or the host of the grid this view sits in.
    vtkWindowCatalogue3D *paneHostOrSelf();
    const vtkWindowCatalogue3D *paneHostOrSelf() const;
    vtkWindowCatalogue3D *activePaneWindow();
    int paneSlotOf(const vtkWindowCatalogue3D *window) const;
    void ensurePaneGrid();
    // ── Results row (#1005) ─────────────────────────────────────────────────
    // What a tool of this window produces (the diagnostics plots and tables, the black-hole
    // history, the object properties) is a tab of one row under the view, the row the cube and
    // image windows have (ResultPlotRow). A window that is a pane in another's grid uses its
    // host's row.
    void buildResultRow();
    /// Take @p result into a tab named @p title; the same @p key replaces its tab. Without a
    /// row (a window with no grid) it is a window of its own, as before.
    void addResultPlot(QWidget *result, const QString &title, const QString &key);
    /// Show a tool's result in the row: select its tab, bring it back from where its X put
    /// it away, or add it. Registers its Session Data row so it can be shown again and removed.
    void showResultTab(const QString &productId, const QString &label, const QString &key,
                       QWidget *result);
    /// The black-hole history and the object properties, as tabs of the row.
    void showBlackHoleTab(QWidget *history);
    /// Make @p dialog's result a tab of the row (call before it can run).
    void hostDiagnostics(SimulationDiagnosticsDialog *dialog, CatalogueToolGate::Tool tool);
    void showObjectPropertiesTab(QWidget *properties);
    /// A Session Data row of a result is removed: its tab and what it holds are freed.
    void releaseResultTab(const QString &productId);
    /// The product id and tab key of a diagnostics tool's result.
    QString diagnosticsProductId(CatalogueToolGate::Tool tool) const;
    QPointer<ResultPlotRow> m_resultRow;
    bool m_resultRefreshHeld{ false };   ///< a tab is being replaced: its row is not pruned half-way
    ResultTabs m_resultTabs;
    QHash<QString, QString> m_resultRowLabels;   ///< Session Data label of each result, by product
    /// Add @p peer's view as a new pane (growing the layout 1 -> 2 -> 4). False: no room.
    bool addPaneWindow(vtkWindowCatalogue3D *peer, int slot = -1);
    void mountPane(int slot);
    /// Give the view back to this window (before it is closed or put in another grid).
    void returnPaneView();
    void removePane(int slot);
    /// A pane's window closed (or is about to): its view comes back, the layout shrinks.
    void forgetPane(vtkWindowCatalogue3D *window);
    bool m_closingPanes{ false };   ///< the host is closing: its panes' bookkeeping is moot
    /// The page of this window the view sat in before a grid took it.
    QPointer<QWidget> m_viewHome;
    /// Made from another window (a comparison peer): not a window that restores a session.
    bool m_madeAsPeer{ false };
    /// The view whose rows this one was made from (#604): while both look at the same
    /// rows and place them by the same axes, this one takes its positions instead of
    /// computing and holding another copy.
    QPointer<vtkWindowCatalogue3D> m_geometryDonor;
    /// A pane whose view the layout hides gives its backend session back after a grace
    /// period and takes one again when shown (RemotePointView::pause).
    QPointer<QTimer> m_streamPauseTimer;
    void onRenderStackVisibility(bool visible);
    /// The axes the positions in sourcePoints were computed for; empty while they are
    /// being (re)computed, so nobody adopts half-written points.
    QString m_positionKey;
    /// sourcePoints is a view's own, not yet shared: updatePointPositions may fill it in place.
    bool m_pointsPrivate{ false };
    QString currentPositionKey() const;
    /// Takes the donor's points, vertex cells, velocities and positions when they are the same
    /// for these rows; false when this view has to build its own. The vertex cells and the
    /// velocities come back in @p out; the points and positions are set here, all four from
    /// the same revision of the donor.
    struct DonorGeometry;
    bool adoptDonorGeometry(DonorGeometry &out);
    void setActivePane(int slot);
    void setPaneCount(int panes);
    bool paneStacked() const;
    void refreshPaneHeaders();
    /// Panes that hold a view now (the host's own counts).
    int livePaneCount() const;
    /// Toolbar 1 / 2 / 4: a layout with more slots than panes adds panes with the next
    /// quantities, as Compare Quantity does; fewer slots hide panes (they keep their quantity).
    void requestPaneCount(int panes);
    /// The toolbar's Linked and the render chip follow the panes' own link state.
    void refreshPaneToolbar();
    /// Linked in the toolbar: every pane joins the comparison group's camera, selection and
    /// filters (or leaves it).
    void setPanesLinked(bool linked);
    /// The "render" chip: every pane matches the group's rendering (or keeps its own).
    void setPanesRenderingLinked(bool linked);
    void showPaneControls(vtkWindowCatalogue3D *window);
    void populatePaneMenu(int slot, QMenu *menu);
    /// Session Data rows of the host: the particle type, a row per pane's quantity, and
    /// the SubFind catalogue of this session when one is open.
    void refreshPaneProducts();
    QStringList m_paneProductIds;
    QString m_componentProductId;
    /// A row per layer of the components view (#394): its id, and the layer it names.
    QString layerProductId(const QString &reference) const;
    QString layerReferenceOfProduct(const QString &productId) const;
    QString paneProductId(const vtkWindowCatalogue3D *window) const;
    /// Removal from Session Data (#580), the two halves a visivo::removal::Handler takes:
    /// why a row of this window cannot be removed (empty: it can), and removing rows (a
    /// quantity row closes its pane). Installed in setupWorkspaceDocks.
    QString paneRemovalRefusal(const AnalysisProduct &product) const;
    void removePaneProducts(const QStringList &productIds);
    void onSessionRowActivated(const QString &viewTag, const QString &productId);
    visivo::particlepanes::PaneSession paneSession() const;
    void savePaneSession() const;
    /// The panes of the last session on this table, once its rows are loaded.
    /// Rebuild the comparison saved for this table (asked for from the Tools menu; a table
    /// opens on one quantity).
    void scheduleRestorePanes();
    /// "Compare quantities" (#598): three linked panes showing density, temperature and
    /// sound speed of a gas component, on the camera, selection and filters the window has.
    /// Panes already open are reused (in slot order) before new ones are added.
    void openCompareQuantitiesPreset();
    /// "Object maps" (#393): the same three linked panes with density, temperature and
    /// entropy as projected maps (surface density, mass-weighted means) on one framing, depth
    /// and size, centred on the SubFind object selected in the session when there is one.
    void openObjectMapsPreset();
    /// The two presets: three linked panes showing @p kind's quantities.
    void runQuantityPreset(visivo::particlepanes::PresetKind kind);
    /// Turn the trio into the maps of one object: each pane a projected map, the camera
    /// framed on the target (or on what the view shows), one depth for all.
    void configureObjectMaps(const QList<QPointer<vtkWindowCatalogue3D>> &trio,
                             vtkWindowCatalogue3D *reference);
    /// The columns the group's panes show, in pane order: the maps "Save Maps" writes. Empty
    /// unless this pane draws a projected map.
    QStringList mapQuantityColumns() const;
    /// What the saved maps name as their object: the snapshot, and the SubFind target when
    /// one is selected in the session.
    QString objectMapsLabel() const;
    /// The column this pane colours by (empty for a built-in mode).
    QString quantityColumn() const;
    /// Which of the preset's three quantities this table offers, and whether it can run.
    visivo::particlepanes::ComparePreset quantityPreset(
            visivo::particlepanes::PresetKind kind = visivo::particlepanes::PresetKind::Quantities)
            const;
    /// The toolbar buttons and the Tools actions follow the presets' availability.
    void refreshComparePresetAction();

    // ── Tools (issue #684) ───────────────────────────────────────────────────
    /// One tool, as it appears everywhere the tools are offered.
    struct CatalogueTool
    {
        QString group;
        QPointer<QAction> action;   ///< carries its own text, tooltip and state
    };
    /// THE list of this window's tools, grouped: CatalogueToolGate::kTable with
    /// each tool's QAction. It feeds the Tools menu and Inspector > Analysis, as
    /// cubeTools() and imageTools() do; a tool is added to the table, once.
    QVector<CatalogueTool> catalogueTools() const;
    /// Make the actions and the Tools menu. Before the docks: the Inspector
    /// lists these actions.
    void setupToolsMenu();
    /// List every tool in @p panel's Analysis tab.
    void mountToolsInInspector(InspectorPanel *panel);
    /// What the gate needs to know, from the window's state.
    CatalogueToolGate::Inputs toolGateInputs() const;
    /// Offer and enable each tool as CatalogueToolGate::decide() says, and keep
    /// the tooltips that carry a reason up to date. Cheap; called when the menu
    /// opens and when the rows, the dataset or the unplaced count change.
    void refreshToolStates();
    /// The phase diagram's tooltip (what it draws, or why it cannot).
    QString gasPhaseTip(bool *ready = nullptr) const;
    /// Tools > Filter Rows: the filter list is in the Inspector; show it.
    void revealFilters();
    std::array<QPointer<QAction>, CatalogueToolGate::kToolCount> m_toolActions;
    QPointer<QMenu> m_toolsMenu;
    QHash<QString, QPointer<QMenu>> m_toolSubmenus;   ///< by group
    QPointer<QToolButton> m_paneCompareButton;     ///< the toolbar's "compare" button
    QPointer<QAction> m_compareQuantitiesAction;   ///< Tools > Compare Quantities
    QPointer<ObjectPropertiesDialog> m_objectProperties;   ///< Tools > Object Properties
    QPointer<BlackHoleHistoryDialog> m_blackHoleHistory;   ///< Tools > Black-Hole History
    QPointer<QToolButton> m_paneObjectMapsButton;  ///< the toolbar's "object maps" button
    QPointer<QDoubleSpinBox> m_objectMapsBoxSpin;  ///< its box size, physical kpc
    /// How the last Object maps run framed the object (box and centre): a line of the saved
    /// figure and FITS headers. Kept by the window that runs the preset.
    QString m_objectMapsFraming;
    quint64 m_objectMapsRun{ 0 };     ///< the Object maps run in progress (late replies check it)
    QJsonObject m_objectMapsCamera;   ///< the camera that run set: the framing holds while it does
    /// A centre search for the object's maps on its way (the backend reads the potential of
    /// the whole component): a second run replaces it.
    QPointer<QNetworkReply> m_objectCentreReply;
    /// How the group's last Object maps run framed the object (this one's, or the host's).
    QString objectMapsFraming() const;
    /// Ask the backend where the deepest potential of this window's table is near a point
    /// (POST /v1/particle_maps/centre); @p done gets the answer or the reason it failed.
    void requestObjectCentre(const QJsonObject &request,
                             std::function<void(const QJsonObject &, const QString &)> done);
    QPointer<QAction> m_objectMapsAction;          ///< Tools > Object Maps
    /// The comparison saved for this table; empty (no panes) when there is none.
    visivo::particlepanes::PaneSession savedPaneSession() const;
    /// A timeline step replaced the windows of the group: put the new ones where the old
    /// ones were. @p slots: the old slot of each of @p windows (-1: not a pane).
    /// Puts the panes just made (session order) into the slots @p targets; empty or equal:
    /// nothing moves.
    void placeRestoredPanes(const QList<QPointer<vtkWindowCatalogue3D>> &panes,
                            const QList<int> &targets);
    /// The left dock's controls and the Inspector's filters show those of the active pane.
    void swapPaneControlsPage(QWidget *next);
    void swapPaneFiltersPage(QWidget *filters);
    void rebuildPanesFor(const QList<QPointer<vtkWindowCatalogue3D>> &windows,
                         const QList<int> &paneSlots, int count, int active);
    void setupComparisonLink(vtkWindowCatalogue3D *source);
    void teardownComparisonLink();
    /// Keep the persistent comparison card and window title in step with the group.
    void updateComparisonUi();
    /// updateComparisonUi() of every window of this one's group: the card on show is the
    /// active pane's, so a pane-count change refreshes them all (#738).
    void refreshComparisonGroupUi();
    /// Whether @p window's pane is in a slot the layout shows (a window not in a grid: yes).
    bool paneShown(const vtkWindowCatalogue3D *window) const;
    struct ComparisonRepresentation
    {
        QString geometry;
        int sizeSlider{ 100 };
        int renderBudget{ 1000000 };
        bool raytraced{ false };
        /// The splats' width and its N (ParticleSplatDefaults::splatWidthKey).
        QString splatWidth{ QStringLiteral("uniform") };
        int splatNeighbours{ ParticleSplatDefaults::kDefaultNeighbours };
        bool splatPeriodic{ true };
        /// A ray-traced pane draws a projected map, this deep (0: everything): the panes of
        /// an object's maps keep one depth (#393). The hue stays each pane's own.
        bool projectedMap{ false };
        double mapDepth{ 0.0 };
        /// The SPH kernel of those maps (#709): the panes compare one reconstruction.
        QString mapKernel{ QString::fromLatin1(visivo::smooth::kAutoSphKernel) };
    };
    ComparisonRepresentation comparisonRepresentation() const;
    void applyComparisonRepresentation(const ComparisonRepresentation &representation);
    void broadcastComparisonRepresentation();
    /// @p reference: the window a relinking pane adopts when it is a linked member of the
    /// group (the preset picks one for all its panes); none: the first linked one.
    void setComparisonLinked(bool linked, vtkWindowCatalogue3D *reference = nullptr);
    void setComparisonRepresentationLinked(bool linked);
    void setupSnapshotTimeline(vtkWindowCatalogue3D *source);
    void updateSnapshotTimelineUi();
    void switchSnapshotIndex(int index);
    void stepSnapshot(int delta);
    void toggleSnapshotPlayback();
    /// Ask the backend for the series again, with the state of its newest
    /// outputs (#601): the reply updates this window and its comparison group.
    void requestSnapshotSeries();
    /// Look for new outputs now (@p force) or when the interval has passed,
    /// the window is on screen and the application is in front.
    void pollSnapshotSeries(bool force);
    void ensureSeriesPolling();
    /// The outputs the timeline can step to: those the backend lists as
    /// openable, less the ones still being written or broken.
    QVector<bool> timelineAvailability() const;
    void broadcastComparisonSelection(int index);
    void broadcastComparisonRaytraceCamera(const QJsonObject &camera);
    void onComparisonCameraFrame();
    void applyComparisonCamera(const LinkedCameraSync::Pose &pose);
    void applyComparisonRaytraceCamera(const QJsonObject &camera);
    LinkedCameraSync::Pose comparisonCameraPose() const;
    /// The camera of this window's VTK view in the ray-traced/remote views' terms.
    QJsonObject localCameraJson() const;
    /// Show the VTK camera just set in the view actually on screen: the
    /// ray-traced view, or the backend's when the points are drawn there.
    void followCameraInShownView(const QJsonObject &camera);
    /// The points are drawn on the backend and streamed (Remote, or Auto with
    /// more rows than loaded): their camera turns there, not in this window.
    bool drawnOnBackend() const;
    /// A window of the comparison group (or this one) is busy with something a
    /// step would cut short: its scene, a query, its rows' other columns.
    QString timelineBusyReason() const;
    /// Stop Play in every view of the group.
    void stopSnapshotPlayback();
    /// Ask the backend for the rest of the first rows' columns (particles open
    /// with positions and one quantity first).
    void startAttributeHydration();
    /// What the views sharing this dataset and still waiting for the rows'
    /// other columns do when this window's wait ends: take the rows from
    /// here (they arrived), keep the rows they have (they will not come), or
    /// ask for them themselves (this window's rows changed meanwhile).
    enum class HydrationShare { Rows, StopWaiting, LoadOwn };
    void shareHydratedRows(HydrationShare how);
    /// Take @p source's rows, now with every column: same rows, same camera.
    void adoptHydratedRows(const vtkWindowCatalogue3D &source);
    /// Put @p source's rows, offsets and totals in this view and build its scene again.
    void replaceRowsFrom(const vtkWindowCatalogue3D &source, SnapshotTimelineSteps::Rebuild how);
    /// The other panes of this window's grid that follow this pane's filters (linked,
    /// same table); empty for a pane that is not linked or not in a grid.
    QList<QPointer<vtkWindowCatalogue3D>> linkedPaneWindows();
    /// A filter was answered here: the linked panes take these rows (one query, one copy
    /// of the rows) instead of asking the backend for the same ones each.
    void shareFilteredRows();
    /// Take @p source's filters and the rows they gave. A pane that is loading or building
    /// is tried again until it is free: the filter is never skipped.
    void adoptFilteredRows(vtkWindowCatalogue3D *source, quint64 revision, int attempt = 0);
    /// Filter revisions order the filters of linked panes by when Apply was pressed, so an
    /// older query that answers last never replaces a newer one across the group.
    static quint64 nextFilterRevision();
    /// The revision of this pane's own last Apply.
    quint64 m_ownFilterRevision{ 0 };
    /// The newest revision this pane follows: its own, or one it is adopting.
    quint64 m_filterRevision{ 0 };
    /// The revision of the rows this pane shows.
    quint64 m_rowsRevision{ 0 };
    /// The user's filter query is out: its answer is shared with the linked panes.
    bool m_shareFilterResult{ false };
    /// The pane whose filtered rows this one is waiting to take (the latest filter wins).
    QPointer<vtkWindowCatalogue3D> m_filterShareSource;
    /// Release this window's hold on its backend dataset, closing it there
    /// when no other window holds it (closeEvent, a step that failed).
    void releaseDataset();
    void openInVrHeadset();   // issue #190: vtkWindowCatalogue3D_VrHeadset.cpp
    QPointer<VrHeadsetDialog> m_vrHeadsetDialog;
    /// The applied frame, distance mode and cosmology the headset places a
    /// sky catalogue with (issue #260); empty for a Cartesian table or a VBT.
    VrLink::Sky vrSky() const;
    /// The same, and whether the applied model is Custom (refused).
    CataloguePlacement::HeadsetSky headsetSky() const;
    /// An open headset dialog follows a change of them (its next show).
    void pushSkyToVrDialog();
    /// What the headset dialog is given: this window's backend identity,
    /// dataset and sky placement as they are now.
    VrLink::Inputs vrHeadsetInputs() const;
    /// The dataset was reopened in a new session: an open headset dialog
    /// drops the expired one and pairs with the new one (issue #305).
    void pushSessionToVrDialog();
    /// The custom model the positions on screen were computed with (valid
    /// when m_appliedCosmologyModel is "Custom").
    visivo::cosmology::Model m_appliedCustomCosmology;
    // Recompute every source's scene position from entryDistanceMpc() (which now
    // honours schema.distanceMode) and rebuild the scene/labels. Does NOT touch the
    // per-entry distanceMpc overrides — callers clear those first when they must.
    void recomputeScenePositionsAndRebuild();

    // ── Data ────────────────────────────────────────────────────────────────
    Ui::vtkWindowCatalogue3D *ui;
    QString filepath;
    QStringList m_cataloguePaths;   // multi-file open (>1 → concatenated); else empty/single
    QString backendUrl;
    QString backendToken;
    QString remoteDatasetId;
    qint64 m_openFailedAtMs{ -1 };
    /// The dataset opened but its first rows could not be read: the window is
    /// there with an empty table, a notice and a Retry (issue #723).
    bool m_firstQueryFailed{ false };
    QPointer<QWidget> m_tableNotice;
    QPointer<QLabel> m_loadNoteLabel;
    QStringList m_openNotes;                ///< the backend's notes on the table it opened
    QMap<QString, int> m_skippedByReason;   ///< rows left out so far, and why
    QPointer<QLabel> m_tableNoticeText;
    QPointer<QPushButton> m_tableRetry;
    qint64 m_byteOrderPromptMs{ 0 };
    QString remoteSessionId;
    /// Windows made with Compare Quantity share this non-empty group.
    QString m_comparisonGroup;
    bool m_comparisonLinked{ false };
    bool m_comparisonRepresentationLinked{ true };
    bool m_applyingComparisonUpdate{ false };
    LinkedCameraSync::Tracker m_comparisonCameraTracker;
    unsigned long m_comparisonCameraObserverTag{ 0 };
    BackendPointSeriesResult m_snapshotSeries;
    QFutureWatcher<BackendPointSeriesResult> m_snapshotSeriesWatcher;
    bool m_snapshotSwitching{ false };
    bool m_snapshotPlaying{ false };
    /// The scene was framed once: later rebuilds may keep the camera
    /// (SnapshotTimelineSteps::rebuildKeepsCamera).
    bool m_sceneFramed{ false };
    /// The loaded rows lack columns that a background query (this window's,
    /// or the window this comparison view was made from) is bringing.
    bool m_awaitingHydration{ false };
    /// That query is this window's and in flight (also while its rows rebuild).
    bool m_hydratingAttributes{ false };
    /// Opened by a timeline step: a failed open is reported by the step, not
    /// by a modal box per output (Play would stack them), and the step hands
    /// it the series instead of the backend listing it again.
    bool m_openedByStep{ false };
    /// Why the open failed, for the step's message.
    QString m_openError;
    /// Set around the construction of a step's windows (see m_openedByStep).
    static bool s_openingStep;
    /// Seconds between two looks for new outputs of a running simulation; 0: none.
    static int s_snapshotPollSeconds;
    /// The group's camera for the view drawn on the backend, at most every
    /// 50 ms during a drag (followCameraInShownView).
    QPointer<QTimer> m_remoteCameraThrottle;
    QJsonObject m_remoteCameraPending;
    /// The copilot's actions reach this window by this key: comparison views
    /// share their dataset id, so it cannot be the key.
    QString m_copilotRouteKey;
    /// The loaded rows. The panes of a particle window look at the same rows (a
    /// comparison view adopts its source's, no row is copied): reads are free, a
    /// change goes through entries.mut() and leaves the others as they were (#604).
    SharedRows<Catalogue3DEntry> entries;
    /// Rows with no distance (issue #265), never in entries: not drawn.
    SharedRows<Catalogue3DEntry> unplacedEntries;
    Catalogue3DSchema schema;
    QStringList rawHeaders;
    std::vector<int> numericRawFieldIndices;
    // Column indices of vx/vy/vz when the catalogue carries velocity components
    // (-1 if absent) → enables the "Speed |v|" colour mapping (peculiar-velocity
    // magnitude), the cosmic-flow quantity. Recomputed from rawHeaders whenever
    // the column set changes (BEFORE any buildScene/updateColorMapping).
    int m_velocityColIdx[3]{ -1, -1, -1 };
    void detectVelocityColumns();
    /// Where each entry sits in this view; shared by the panes that place the rows alike.
    SharedRows<std::array<double, 3>> mappedPositions;
    // Ordered list of unique morphology names (determines LUT index).
    QStringList morphologyNames;
    // Name → LUT index
    QMap<QString, int> morphologyIndexOf;
    // Default glyph radius derived from bounding box of all sources.
    double defaultGlyphRadius{ 1.0 };
    double maxDistanceMpc{ 1.0 };
    double sizeNormalizationValue{ 1.0 };
    GeometryMode geometryMode{ GeometryMode::Ellipsoid };
    SizeMode sizeMode{ SizeMode::Fixed };
    double fixedFallbackDistanceMpc{ 300.0 };

    // ── VTK rendering ───────────────────────────────────────────────────────
    vtkNew<vtkGenericOpenGLRenderWindow> renderWindow;
    vtkNew<vtkRenderer> renderer;

    // Main source cloud — GPU-instanced glyphs (vtkGlyph3DMapper) so large
    // catalogues render fast without materialising per-point geometry on the CPU.
    // Published, never changed in place once another pane may look at it: a pane of the same
    // rows adopts the points, the vertex cells and the velocities of the view it was made from
    // (adoptDonorGeometry), a view that places or builds them again makes new ones.
    vtkSmartPointer<vtkPoints> sourcePoints = vtkSmartPointer<vtkPoints>::New();
    // One scalar per source feeding the active colour LUT. Float (not int) so
    // continuous colour modes (raw columns, "Speed |v|") aren't truncated;
    // morphology stores integer class indices, which float holds exactly.
    vtkNew<vtkFloatArray> morphScalars;
    vtkNew<vtkFloatArray> glyphScaleVectors;
    vtkSmartPointer<vtkFloatArray> velocityVectors = vtkSmartPointer<vtkFloatArray>::New();   // vx/vy/vz per source (named "VelocityVector"); see sourcePoints
    vtkNew<vtkPolyData> sourcesPolyData;
    vtkNew<vtkSphereSource> sphereSource;
    vtkNew<vtkArrowSource> arrowSource;       // glyph source for the Velocity mode
    vtkNew<vtkCubeSource> pointCubeSource;
    vtkNew<vtkAppendPolyData> crossSource;
    // Render LOD: when the catalogue exceeds m_renderBudget points, the mappers
    // are fed a deterministic stride subsample of about this many points (full
    // data is kept for picking / stats / camera framing). 0 = unlimited.
    vtkNew<vtkMaskPoints> renderDecimator;
    int m_renderBudget{ 1000000 };
    bool m_renderDecimated{ false };
    long long m_renderStride{ 1 };   ///< every m_renderStride-th point is drawn
    void applyRenderBudget();
    /// Status text when the GPU point budget is thinning the cloud (empty when
    /// the full cloud is drawn). Reassures that picking/stats use every source.
    QString renderBudgetStatusText() const;

    vtkNew<vtkGlyph3DMapper> glyphMapper;
    vtkNew<vtkActor> glyphActor;
    vtkNew<vtkLookupTable> morphologyLut;
    vtkNew<vtkLookupTable> valueLut;
    vtkNew<vtkPolyDataMapper> pointsMapper;
    vtkNew<vtkActor> pointsActor;
    // Gaussian splats (GeometryMode::Gaussian), sized and faded as the former
    // VBT point viewer did; an actor of their own.
    vtkNew<vtkPointGaussianMapper> gaussianMapper;
    vtkNew<vtkPiecewiseFunction> gaussianOpacity;
    vtkNew<vtkActor> gaussianActor;
    /// The renderer's pass in Gaussian mode only (ParticleSplatVtk).
    vtkSmartPointer<vtkToneMappingPass> m_splatPass;
    void updateSplatPass();
    void updateGaussianSplats();
    /// Point size of the Point shape, in pixels (1..16).
    double pointSizeFromScale() const;
    /// Bounds and number of the points with no filter: the splats are sized on
    /// them (over the render budget's stride), so that a filter removes points
    /// without restyling the others.
    double m_splatBounds[6]{ 0, 0, 0, 0, 0, 0 };
    vtkIdType m_splatCount{ 0 };
    double m_splatOccupied{ 1.0 };   ///< share of m_splatBounds the points occupy (issue #690)
    QString m_splatBasisKey;   ///< the table m_splatBounds/m_splatCount belong to
    void captureSplatBasis();
    /// The size slider holds a value the viewer chose (the Gaussian default
    /// for a large table), not the user: a change of shape may change it
    /// (ParticleSplatDefaults::automaticSliderValue).
    bool m_sliderAutomatic{ false };

    // ── Splat width (issue #603) ──────────────────────────────────────────────
    // The splats' width: one for all (the mean spacing), or per particle as the
    // ray-traced view sizes its Gaussians, from the backend's widths of every
    // row of the table (/v1/particle_render/lengths), × the size slider.
    QPointer<QComboBox> m_splatWidthCombo;
    QPointer<QWidget> m_splatWidthRow;   // "Splat width" label above the combo
    QPointer<QSpinBox> m_splatNeighbours;
    QPointer<QCheckBox> m_splatPeriodic;
    ParticleSplatDefaults::SplatWidth m_splatWidth{ ParticleSplatDefaults::SplatWidth::Uniform };
    /// Per table row (NaN: none) for the request ``m_splatLengthsKey``.
    std::vector<float> m_splatLengths;
    QString m_splatLengthsKey;
    qint64 m_splatPopulation{ 0 };   ///< the rows that have a width
    QString m_splatLengthsAsked;     ///< the request in flight, or failed
    QPointer<QNetworkReply> m_splatLengthsReply;
    vtkSmartPointer<vtkFloatArray> m_splatSizeArray;
    vtkSmartPointer<vtkFloatArray> m_splatWeightArray;
    vtkNew<vtkPiecewiseFunction> m_splatWeightOpacity;
    /// Per-particle widths on screen: their weights are the opacity array's,
    /// which VTK reads only through mapped scalars, so a mapper with its
    /// scalar colours off (one colour for all) is given a table of that one
    /// colour (keepSplatWeights).
    bool m_splatAdaptive{ false };
    bool m_splatSolidOverride{ false };
    vtkNew<vtkLookupTable> m_splatSolidLut;
    void keepSplatWeights();
    /// The backend's request for the widths, empty when this table cannot
    /// have them (not open there, a velocity or other geometry mode).
    QJsonObject splatLengthsRequest() const;
    /// The SPH kernel the splats of smoothing lengths have the width of: the ray-traced panel's
    /// choice, ``auto`` (the run's, else the cubic spline) before the panel exists (#728).
    QString splatKernel() const;
    /// The request as text: what an answer is kept under (empty: none).
    QString splatLengthsKeyNow() const;
    bool hasSmoothingLengthColumn() const;
    void setSplatWidth(ParticleSplatDefaults::SplatWidth width);
    /// Enables the choices the table allows, shows N, and the lead-in of the
    /// size row; the choice follows a table that cannot give it.
    void updateSplatWidthControls();
    void ensureSplatLengths();
    void applyAdaptiveSplats(const ParticleSplatDefaults::SplatStyle &style);
    void clearAdaptiveSplats();
    /// "visual smoothing (Gaussian, uniform/adaptive width)" for the view, or
    /// empty when it is not a splat view (the colour bar's note).
    QString smoothingNote() const;

    // Hover highlight (wireframe, yellow)
    vtkNew<vtkSphereSource> hoverSphere;
    vtkNew<vtkPolyDataMapper> hoverMapper;
    vtkNew<vtkActor> hoverActor;

    // Selection highlight (wireframe, red-white)
    vtkNew<vtkSphereSource> selectSphere;
    vtkNew<vtkPolyDataMapper> selectMapper;
    vtkNew<vtkActor> selectActor;

    // Billboard text labels (world-space, camera-facing)
    std::vector<vtkSmartPointer<vtkBillboardTextActor3D>> labelActors;
    bool m_labelsSkippedDueToScale{ false };  // per-point labels not built (too many sources)
    bool m_sceneBuilding{ false };            // a large buildScene() is in progress
    bool m_cosmologyFinishDeferred{ false };  // a cosmology result arrived mid-build → apply after
    /// During a large buildScene(), pump the event loop + show progress every
    /// few hundred-k points so the UI stays responsive (no OS "not responding").
    void pumpSceneBuild(int processed);

    // Orientation axes corner widget
    vtkNew<vtkOrientationMarkerWidget> axesWidget;
    vtkNew<vtkCubeAxesActor> cubeAxesActor;
    std::vector<vtkSmartPointer<vtkActor>> shellActors;
    QPointer<QDockWidget> catalogueDock;
    QPointer<QTableView> catalogueTableView;
    QPointer<Catalogue3DTableModel> catalogueTableModel;
    /// The table of a pane (a hidden window) is filled when its dock is first shown: it was
    /// asked for while hidden and is out of date until then (#625).
    bool m_catalogueTableStale{ false };
    QPointer<QTextEdit> catalogueDetailsView;
    QPointer<QComboBox> comboMapX;
    QPointer<QComboBox> comboMapY;
    QPointer<QComboBox> comboMapZ;
    QPointer<QComboBox> comboMapSize;
    QPointer<QComboBox> comboMapColor;
    QPointer<QComboBox> comboColorScale;       // Linear / Log / Sqrt / Square / Power
    QPointer<QComboBox> comboColormap;         // the generated ramp, or a named map
    QPointer<QDoubleSpinBox> spinColorGamma;   // exponent for the Power mode
    QPointer<QComboBox> comboGeometry;
    QPointer<QComboBox> comboRenderBudget;     // GPU point budget (render LOD)
    QPointer<QComboBox> comboSizeMode;
    QPointer<QWidget> m_comparisonCard;   ///< its section (CollapsibleSection)
    QPointer<QLabel> m_comparisonSummary;
    QPointer<QFrame> m_timelineCard;
    QPointer<QWidget> m_timelineSection;   ///< the section that holds it
    QPointer<QLabel> m_timelineSummary;
    QPointer<QSlider> m_timelineSlider;
    QPointer<QPushButton> m_timelinePrevious;
    QPointer<QPushButton> m_timelineNext;
    QPointer<QPushButton> m_timelinePlay;
    QPointer<QTimer> m_timelineTimer;
    QPointer<QWidget> m_timelineStates;           // one wrapped line per output: the newest outputs and their state (#601)
    QPointer<QPushButton> m_timelineNewest;       // Go to newest (snap_NNN)
    QPointer<QSpinBox> m_timelinePollSeconds;
    QPointer<QTimer> m_seriesPollTimer;
    bool m_seriesWatcherConnected{ false };
    QPointer<QComboBox> comboFrame;
    QPointer<QComboBox> comboCosmology;
    QPointer<QComboBox> comboDistanceMode;     // R-14: real-space vs redshift-space
    QPointer<QCheckBox> chkShowAxes;
    QPointer<QCheckBox> chkShowBoundingBox;
    QPointer<QCheckBox> chkShowShells;
    // Multi-filter UI
    QPointer<QListWidget> filterList;
    QPointer<QPushButton> btnFilterAdd;
    QPointer<QPushButton> btnFilterAddSpatial;
    QPointer<QPushButton> btnFilterRemove;
    QPointer<QPushButton> btnFilterClearAll;
    QPointer<QPushButton> btnFilterApply;
    /// The fields of Add field filter / Select 3-D region / editing one, under the list
    /// (issue #818); one is open at a time, for the row m_filterEditRow of the list (-1: new).
    QPointer<FieldFilterEditor> m_fieldFilterEditor;
    QPointer<RegionFilterEditor> m_regionFilterEditor;
    int m_filterEditRow{ -1 };
    /// Close the editors without applying (the rows they were for may be gone).
    void closeFilterEditors();
    QPointer<QLabel> filterStatusLabel;
    /// The filter list as edited; Apply copies it into m_appliedFilters.
    std::vector<BackendTabularFilter> activeFilters;
    /// What the rows on screen, the next page, the Remote view and Selection
    /// Diagnostics are filtered by.
    visivo::selection::AppliedFilters m_appliedFilters;
    /// Bumped by every framing request: a backend camera that arrives after a
    /// newer one was asked for is dropped.
    quint64 m_frameRequest{ 0 };
    bool filterBusy{ false };
    QFutureWatcher<Catalogue3DFilterTaskResult> filterWatcher;
    // ── Pagination ────────────────────────────────────────────────────────────
    int m_currentOffset{ 0 };
    // Every catalogue loads a stable randomized sample spanning all rows.
    // Each "Load more" adds a disjoint phase, until every row is loaded.
    int m_sampleStep{ 1 };
    int m_samplePhase{ 0 };
    int m_sampleLimit{ 100000 };   ///< the page size the step was taken for
    /// Rows left to load: phases of the sample, or pages.
    bool hasMoreRows() const
    {
        return this->m_sampleStep > 1 ? this->m_samplePhase < this->m_sampleStep
                                      : this->m_currentOffset < this->m_totalCount;
    }
    int m_pageSize{ 50000 };
    int m_totalCount{ -1 };
    bool m_loadingMore{ false };
    QPointer<QPushButton> btnLoadMore;
    QPointer<QPushButton> btnLoadAll;
    QPointer<QWidget> m_loadIndicator;
    QPointer<QLabel> m_loadMessage;
    QFutureWatcher<Catalogue3DFilterTaskResult> m_loadMoreWatcher;
    void loadMoreEntries();
    /// Load every remaining row in one query (no paging). ``askAlways``: the
    /// View-menu item confirms with the memory estimate whatever the size; the
    /// Load all button only above 500 000 rows.
    void loadAllEntries(bool askAlways = false);
    // ── Session-expiry auto-recovery ──────────────────────────────────────────
    QFutureWatcher<BackendCatalogueInfo> m_reopenWatcher;
    void autoReopenThenLoadMore();
    QString m_cosmologyModel{ QStringLiteral("Planck18") };
    /// The model the loaded rows were last placed with (the one the backend is
    /// told): a request that fails leaves it, and the selector goes back to it.
    QString m_appliedCosmologyModel{ QStringLiteral("Planck18") };
    /// Rows replaced (a filter, Load more) arrive with the local Planck18
    /// distances: another model is computed for them again.
    void reapplyCosmologyAfterReload();
    bool m_cosmologyBusy{ false };
    QFutureWatcher<Catalogue3DCosmologyTaskResult> m_cosmologyWatcher;
    bool syncingTableSelection{ false };
    /// Set while a click in the table drives the selected source: the
    /// table's (multi-row) selection is then left as the user made it.
    bool tableDrivenSelection{ false };
    bool updatingMappingControls{ false };
    QString mapXKey{ QStringLiteral("computed:x") };
    QString mapYKey{ QStringLiteral("computed:y") };
    QString mapZKey{ QStringLiteral("computed:z") };
    QString mapSizeKey{ QStringLiteral("builtin:fixed") };
    QString mapColorKey{ QStringLiteral("builtin:morphology") };

    // ── SAMP row linking ──────────────────────────────────────────────────────
    /// Original-table row ↔ entry; rebuilt when the entries change.
    SampRowMap m_sampRowMap;
    bool m_sampRowMapDirty{ true };
    std::size_t m_sampRowMapSize{ 0 };
    void ensureSampRowMap();
    /// False while the streamed (backend) or ray-traced view is on screen.
    bool sampShowsLocalView() const;
    /// Appended to a SAMP status line when the view on screen is not the
    /// local one: how to get back to it, which depends on what replaced it.
    QString sampLocalViewNote() const;
    /// The status line a selection last wrote (SAMP's or a click's): a newer
    /// selection replaces it, any other status is left alone.
    QString m_selectionStatus;
    void showSelectionStatus(const QString &text);
    /// Set while a SAMP message drives the selection, so it is not sent back.
    bool m_applyingSampSelection{ false };
    /// The last table.select.rowList, as original rows: re-marked after a
    /// filter or another page of rows changes what is loaded.
    QList<qint64> m_sampSubsetRows;
    QString m_sampSubsetFrom;
    vtkNew<vtkPoints> m_sampSubsetPoints;
    vtkNew<vtkFloatArray> m_sampSubsetScales;
    vtkNew<vtkPolyData> m_sampSubsetData;
    vtkNew<vtkSphereSource> m_sampSubsetSphere;
    vtkNew<vtkGlyph3DMapper> m_sampSubsetMapper;
    vtkNew<vtkActor> m_sampSubsetActor;
    /// Rebuild the marks of m_sampSubsetRows on the current positions;
    /// @p report: also write the count in the status line.
    void updateSampSubset(bool report);
    /// Radius of a highlight on source @p idx (the selection sphere's).
    double highlightRadius(int idx, double radiusFactor);

    // ── SAMP actions (issue #130, vtkWindowCatalogue3D_Samp.cpp) ─────────────
    /// The SAMP menu of this window, and the table's context menu.
    void setupSampMenu();
    /// Send this catalogue, a selection of it, or a source's position.
    /// @p selectionOnly: the table's context menu (no whole-table items).
    void fillSampMenu(QMenu *menu, MainWindow *host, bool selectionOnly);
    /// Original rows of the rows selected in the table, ascending; the
    /// selected source's when the table has no selection.
    QList<qint64> sampSelectedRows();
    /// Original rows of every source loaded here (a filter, a sample or a
    /// partial load make that fewer than the table's).
    QList<qint64> sampShownRows();
    /// How many rows sampSelectedRows() would list, without listing them.
    qsizetype sampSelectedCount() const;
    bool sampShowsFewerRows() const;
    /// coord.pointAt.sky of the selected source; @p quiet: from a click,
    /// so nothing is said when it cannot be sent.
    void sendSelectedSourcePosition(const QString &recipientId, bool quiet);
    /// Send coord.pointAt.sky for every source the user clicks (off by default).
    bool m_sampBroadcastClicks{ false };
    /// The positions are RA/Dec columns (not X/Y/Z, not l/b).
    bool m_skyCoordinates{ false };

    // Interaction state
    int hoveredIndex{ -1 };
    int selectedIndex{ -1 };
    QElapsedTimer m_hoverThrottle;   // rate-limits hover picking during motion
    // Left-button drag tracking (to distinguish click from camera rotate)
    bool leftButtonDown{ false };
    bool leftClickCandidate{ false };
    int pressPickIndex{ -1 };
    int pressX{ 0 };
    int pressY{ 0 };
    static constexpr int clickDragThresholdPx = 5;

    static constexpr double hoverThresholdPx = 14.0;

    // ── Drawn on the backend (issue #83, vtkWindowCatalogue3D_Remote.cpp) ─────
    // A VBT point table with more rows than this window loaded, on a remote
    // backend that renders, is drawn whole there and streamed; the loaded rows
    // stay here for picking, the table and statistics. With the local backend
    // the view is always local.
    enum class RenderMode { Auto, Local, Remote };
    RenderMode m_renderMode{ RenderMode::Auto };
    bool m_serverSideRendering{ false };   ///< from the open: a VBT, a backend that renders
    int m_tableRows{ 0 };                  ///< rows of the whole table
    /// Rows the backend's view says it draws (-1: not said): the render badge.
    qint64 m_remoteDrawnRows{ -1 };
    QPointer<QStackedWidget> m_renderStack;
    /// The views and the strip of their colour bars side by side (#682): what a pane
    /// grid takes and gives back, so the bars never cover the data.
    QPointer<QWidget> m_renderHost;
    /// Aspect the local camera is framed for (CubeGeom::reframeForPaneShape); 0 until a resize.
    double m_localAspect{ 0. };
    QPointer<ColourBarColumn> m_barColumn;
    QPointer<RemoteRenderWidget> m_remoteWidget;
    QPointer<RemotePointView> m_remoteView;
    /// The streamed session's camera as the backend last reported it (RemotePointView::cameraRead),
    /// kept through a failed read, and how its reads have gone: the colour bars follow the camera,
    /// and stand beside the view on the streamed page only once it is blind for good (#846).
    std::optional<visivo::framing::Camera> m_streamCamera;
    visivo::colourbar::StreamCameraHealth m_streamHealth;
    QPointer<QAction> m_actRenderRemote;
    QPointer<QAction> m_actLoadAllRows;   ///< View > Rendering > Load all rows here...
    QPointer<QLabel> m_renderBadge;
    void setupRemoteRendering();
    bool wantsRemote() const;
    /// What the chosen mode does for this table now (PointTableDisplay.h).
    visivo::pointtable::RenderPlan renderPlan() const;
    QString m_renderNote;   ///< why the mode chosen is not the one drawn, or ""
    int rowsToShow() const;
    qint64 loadedRowCount() const;   ///< rows held here, placed or not

    // ── A table of points (issue #83): a VBT, cartesian ──────────────────────
    // The same window as a catalogue, without what only a sky catalogue has:
    // no name/type/RA/Dec/distance columns, no frame, no cosmology, no shells;
    // it opens drawn as points coloured by its first quantity.
    bool m_pointTable{ false };   ///< a simulation's particles: a VBT of points, a snapshot's particle type
    QString m_tableFormat;        ///< the format the backend read ("vbt", "gadget", "csv", ...)
    bool m_defaultScaleChosen{ false };   ///< the opening Log/Linear choice, made once
    bool m_defaultColourPending{ false }; ///< chooseDefaultColour waits for the other columns
    bool m_choosingDefaultColour{ false };
    /// The one value of the colour column when it does not vary over the rows
    /// drawn: the bar shows it alone, not the range made around it.
    std::optional<double> m_colourConstant;
    bool m_cartesian{ false };    ///< positions are X/Y/Z columns
    /// A table of points without classes: colour means a column, or one
    /// colour for all (no morphology checkbox).
    bool m_noMorphology{ false };
    QPointer<QWidget> m_cosmoCard;
    void applyPointTableLayout();
    void choosePointTableDefaults();
    /// The colour a table of points opens with: its preferred quantity, unless
    /// that is constant over the rows loaded (a mass every dark-matter particle
    /// shares), then one that varies, or none (#563). Asked again when the
    /// other columns have arrived and none was known to vary.
    void chooseDefaultColour();
    /// The axis titles, from the unit each mapped column is stored in (#563).
    /// The same words go to the backend's view (set_axis_titles).
    QStringList axisTitles(const QString &xKey, const QString &yKey, const QString &zKey) const;
    void updateAxisTitles(const QString &xKey, const QString &yKey, const QString &zKey);
    /// A requested axis mapping, or @p fallbackKey when its column has fewer
    /// than three finite values or does not vary.
    QString validatedAxisKey(const QString &requestedKey, const QString &fallbackKey) const;

    // ── Colour bar and LUT editor, as in the cube viewer's 3-D view ───────────
    QPointer<VolumeColorbar> m_colorbar;
    QPointer<LUTCustomizerDialog> m_lutEditor;
    vtkSmartPointer<vtkImageData> m_lutEditorData;   ///< the colour column, for the histogram
    /// Min..Max set in the editor; empty (lo >= hi): the column's range.
    double m_colorUserRange[2]{ 0.0, 0.0 };
    /// Drawn on the backend: the colour column's range over every row drawn
    /// there, as it reports it (the rows loaded here are only a page).
    double m_colorRemoteRange[2]{ 0.0, 0.0 };
    /// Set with that range when the column has the one value throughout: the
    /// range is then the one made around it (visivo::pointtable::colourSpan).
    std::optional<double> m_colorRemoteConstant;
    void clearRemoteColourRange()
    {
        m_colorRemoteRange[0] = m_colorRemoteRange[1] = 0.0;
        m_colorRemoteConstant.reset();
    }
    void refreshColorbar();
    /// The strip's bar from the ray-traced view's overlay (its colour bar or, with none, the
    /// note on how its particles are drawn); false when that view is not the one shown.
    bool refreshRaytraceBar();
    void queueRaytraceBarFit();
    bool m_raytraceBarFitQueued = false;
    /// Save View As… (#528): the particle view as PNG, PDF or SVG.
    void saveViewAs3d();
    void showLutEditor();
    /// @p chosen: from View > Rendering (a refusal says why), not a reload of the rows.
    void applyRenderMode(RenderMode mode, bool chosen = false);
    /// A read of the streamed camera failed (or gave none): see m_streamHealth.
    void noteStreamCameraFailure();
    void updateRenderBadge();
    /// The view's state as commands for the backend (sent when changed).
    void pushRemoteState();
    /// The view's state as the backend's point commands: positions, filters,
    /// colours, style. ``textFiltersSkipped``: set when a text filter could not
    /// be sent (the backend filters on numbers).
    QList<QVariantMap> pointViewCommands(bool *textFiltersSkipped = nullptr) const;
    /// The view's state in a ray-traced render request's terms.
    QJsonObject raytraceViewState() const;
    /// The three velocity columns' names (an empty one: not found).
    QStringList velocityColumnNames() const;
    /// The camera of the view on screen (asks the backend's view for its own).
    /// Without one, the string is the line for the status bar.
    void viewCamera(std::function<void(const QJsonObject &, const QString &)> done);
    QStringList numericColumns() const;
    /// Why Tools, Smoothed Slice / Cube is unavailable for these rows; empty
    /// when it is offered (ParticleSmooth.h).
    QString smoothUnavailableReason() const;
    /// The same for Tools, Velocity Field (issue #34).
    QString velocityUnavailableReason() const;
    /// Copy Region to This Computer (issue #601): empty when it is offered.
    QString cropUnavailableReason() const;
    void openCropDialog();
    /// The Parameters block that makes the SPH-smoothed slice or cube of these rows, or,
    /// with @p velocity, starts on the product that grids their velocity. Null, with a
    /// message, when the rows cannot take it. Parentless: setSmoothToolOn() mounts it.
    ParticleSmoothBlock *createSmoothBlock(bool velocity);
    // Ray-traced light: the view on the GPU, its settings in the sidebar. A
    // way of drawing, not a shape: its own check under the Shape, as in the
    // cube viewer; the shape is kept for when it is turned off.
    void setRaytraced(bool on);
    /// This window's own view takes the camera a ray-style view was turned to.
    void takeRayCamera(const QJsonObject &camera);
    /// The view cannot be drawn (no camera, or a backend without the routes):
    /// turned off, with `why` in the status bar.
    void leaveRaytraced(const QString &why);
    QPointer<QCheckBox> m_rtLightCheck;
    /// The camera request the ray-traced view waits for: an answer to an
    /// earlier one (the check cleared and ticked again meanwhile) is dropped.
    quint64 m_rtCameraRequest{ 0 };
    /// A camera the ray-traced view opens on instead of asking the view on screen for one
    /// (set for one activation by Object maps, #393).
    QJsonObject m_rtCameraOverride;
    /// The stack's page for a render mode; the ray-traced view while it is on.
    void showRenderPage(int index);
    int m_renderPage{ 0 };
    QPointer<RaytraceViewport> m_rtView;
    QPointer<RaytraceSettingsPanel> m_rtPanel;
    QPointer<RaytraceOutput> m_rtOutput;
    QPointer<QWidget> m_rtCard;           ///< its section (CollapsibleSection)
    QPointer<QVBoxLayout> m_vizPageLayout;
    QPointer<QWidget> m_reprCard;         ///< its section (CollapsibleSection)
    // What only the drawn points use, disabled while the view is ray-traced.
    QPointer<QWidget> m_sceneCard;        ///< its section (CollapsibleSection)
    void enablePointOnlyControls(bool enabled);

    // ── Several components in one picture (issue #394, vtkWindowCatalogue3D_Components.cpp) ──
    // A snapshot's particle types (gas, dark matter, stars, black holes), each a layer with
    // its own colour map, composed on the backend (/v1/particle_layers/preview) and shown
    // in a RaytraceViewport that has no GPU view. Like ray-traced light it is a way of
    // drawing the table, not a shape: a check of its own, the two exclusive.
    /// The snapshot offers several components and this table is open on the backend.
    bool componentsAvailable() const;
    void setComponentsView(bool on);
    void leaveComponents(const QString &why);
    /// The ray-style view on screen (ray-traced or components), or null.
    RaytraceViewport *shownRayView() const;
    /// What "r" frames in the ray-traced and components views (issue #1073): the bounds
    /// this window's own view would reset to.
    std::array<double, 6> rayFrameBox() const;
    /// The camera the ray-style views were last turned to; empty when none is.
    QJsonObject rayCamera() const;
    /// The stack's page and camera hand-over, as for the ray-traced view.
    void buildComponentsView();
    QPointer<QCheckBox> m_componentsCheck;
    QPointer<QWidget> m_layersCard;       ///< its section (CollapsibleSection)
    QPointer<RaytraceViewport> m_layersView;
    QPointer<ParticleLayersPanel> m_layersPanel;
    QPointer<RaytraceOutput> m_layersOutput;
    quint64 m_layersCameraRequest{ 0 };
    /// A snapshot's particle types as the backend listed them at open, and their rows.
    QList<QPair<QString, QString>> m_snapshotComponents;
    QHash<QString, qint64> m_componentRows;
};

#endif // vtkWindowCatalogue3D_h
