#ifndef SIMULATIONDIAGNOSTICSDIALOG_H
#define SIMULATIONDIAGNOSTICSDIALOG_H

#include "app/BackendClient.h"
#include "app/DatasetUsers.h"
#include "app/ParticleProfiles.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QFuture>
#include <QPointer>
#include <QVector>

#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace visivo {
struct BackendTaskControl;
}

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;
class QTimer;
class QCustomPlot;
class QCPMarginGroup;
class PlotColourBar;
class ToolParamBlock;

/// Exact diagnostics of the particles a catalogue window has selected, over
/// the complete population on the backend: a histogram, a profile
/// (spherical, cylindrical or along an axis), a phase diagram, the
/// physical totals and the star formation of one object (issues #448, #426,
/// #597). One run at a time, as a backend task with progress and Cancel.
///
/// Two layouts of the same controls (issue #685). Alone, as the Data Hub's
/// gas diagram uses it, the dialog is the parameters above the result in each
/// tab. In a catalogue window, detachParameters() takes the parameters, with
/// Compute and Cancel, out as a block for the Inspector's Parameters tab and
/// the dialog is left as the result window: summary, plot or table, and the
/// exports. Every request, run and dataset life-cycle is the same in both.
class SimulationDiagnosticsDialog : public QDialog
{
    Q_OBJECT
public:
    /// What can be computed, in the order of the tabs.
    enum class Kind { Histogram, Profile, Phase, Totals, Star };

    /// @p filters: the filters the window's rows were last queried with (the
    /// applied ones, not the list being edited).
    SimulationDiagnosticsDialog(const QString &backendUrl, const QString &backendToken,
                                const QString &sessionId, const QString &datasetId,
                                const QStringList &numericFields,
                                const std::vector<BackendTabularFilter> &filters,
                                QWidget *parent = nullptr);
    ~SimulationDiagnosticsDialog() override;

    /// The window applied other filters: the population line follows, and a
    /// result on show (or a run under way) is computed again for them.
    void setFilters(const std::vector<BackendTabularFilter> &filters);

    /// Where a profile can be centred besides the shrinking sphere: the
    /// position of the particle selected in the window, and the SubFind
    /// target selected in another window of the same session. Asked each
    /// time they are needed, so they follow the selections.
    using PointSource = std::function<std::optional<std::array<double, 3>>()>;
    using TargetSource = std::function<std::optional<visivo::profiles::CentreChoice>()>;
    void setCentreSources(PointSource pickedPoint, TargetSource subfindTarget);

    /// What the dialog's dataset is, for the star formation of an object (#597):
    /// the reference it was opened as, the format the backend read and its
    /// description of the component. The star formation needs the gas and the
    /// stars of the same snapshot: @p openSibling answers the dataset of the
    /// other type that a window of this session holds open (empty: none), and
    /// otherwise the backend opens it when the run starts.
    using SiblingSource = std::function<QString(int particleType)>;
    void setSnapshot(const QString &path, const QString &format, const QJsonObject &component,
                     SiblingSource openSibling);

    /// Opens on the Profile tab (@p starFormation false) or on the Star
    /// formation tab, with the SubFind target selected in the session as the
    /// centre: the short path of "Profiles of this object" (#597).
    void showObject(bool starFormation);

    /// The SubFind object @p target of the table @p datasetId is what this dialog
    /// shows (or would compute) on the Profile or Star formation tab: the menu entry
    /// of the same object reuses it instead of opening a second window.
    bool canShowObject(const QString &datasetId, const visivo::profiles::CentreChoice &target,
                       bool starFormation) const;
    /// Brings the dialog back for the same object: the tab asked for is shown, and
    /// computed only when it has nothing yet (what is on show is the object's result).
    void showObjectAgain(bool starFormation);

    /// The dialog of the "Phase Diagram (all gas)" preset (#594): opens on the
    /// Phase diagram tab with the density choice and the preset button, titled
    /// with @p snapshotName, and computes density against temperature of the
    /// complete gas population. Call it once, after construction, with an
    /// empty filter list, for a preset that is available.
    void setGasPhasePreset(const visivo::profiles::GasPhasePreset &preset,
                           const QString &snapshotName);

    /// Splits the window in two. Returns the parameters block (the diagnostic to
    /// compute when @p offered has more than one, its controls, Compute, Run again,
    /// Cancel and the progress) to mount in the Inspector; the dialog keeps the results
    /// and the exports, hides instead of closing, and shows itself when a run starts.
    /// The block belongs to the dialog: it is deleted with it, whoever it was re-homed
    /// under. Once, right after construction; @p offered must not be empty.
    ToolParamBlock *detachParameters(const QVector<Kind> &offered);
    /// The block detachParameters() returned, or null before it and after it is gone.
    ToolParamBlock *parametersBlock() const;
    /// The tool is on (again): the same block, and the window no longer deletes itself
    /// when closed.
    ToolParamBlock *claimParameters();
    /// The tool is switched off: the result window goes with it unless it is on show,
    /// and then it stays until closed. The block is the caller's to take off the Inspector.
    /// True when the window stays (the tool can be switched on again for it).
    bool releaseParameters();
    /// Brings the result window to the front, or into the viewer's Results row when the
    /// window gave it a host (#1005): the host takes the dialog as a tab, and showing it
    /// again selects that tab. Only the results go there; the parameters are in the Inspector.
    void showResults();
    void setResultHost(std::function<void(QWidget *)> host) { m_resultHost = std::move(host); }
    /// The selection the centre controls read has moved (another window's SubFind pick):
    /// their labels follow.
    void refreshCentreControls();

    /// The dataset this dialog was given is a temporary registration of its
    /// own (the Data Hub's ρ–T, no window holds it): the dialog closes it on
    /// the backend when it closes, once its last worker has returned.
    void setOwnsDataset(bool owns) { m_ownsDataset = owns; }

    /// DELETE the dataset on the backend, fire and forget, after @p after (a
    /// worker still using it) has finished. Never once the application quits.
    static void closeDatasetInBackground(const QString &backendUrl, const QString &backendToken,
                                         const QString &sessionId, const QString &datasetId,
                                         QFuture<void> after = {});

private:
    struct Outcome
    {
        Kind kind{ Kind::Histogram };
        BackendCatalogueDiagnosticsResponse histogram;
        visivo::profiles::ProfileResult profile;
        visivo::profiles::PhaseResult phase;
        visivo::profiles::PhaseRequest phaseAsked;
        std::vector<BackendTabularFilter> phaseFilters;
        visivo::profiles::TotalsResult totals;
        visivo::profiles::StarFormationResult star;
        visivo::profiles::StarFormationRequest starAsked;
        /// A dataset of the other particle type that the run opened on the
        /// backend, for this dialog to keep (and close with itself).
        QString openedSibling;
        /// The dataset the run was for (the dialog's table when it went out).
        QString ownDataset;
        /// A Save FITS run: the diagram is not shown again, its export was
        /// copied to exportPath (exportError says why not).
        bool exportOnly{ false };
        quint64 exportFor{ 0 };
        QString exportPath;
        QString exportError;
    };

    /// A run, validated and with everything it needs, as asked when the
    /// user asked: it can wait for the previous worker unchanged.
    struct Job
    {
        Kind kind{ Kind::Histogram };
        std::vector<BackendTabularFilter> filters;
        BackendCatalogueDiagnosticsRequest histogram;
        visivo::profiles::ProfileRequest profile;
        visivo::profiles::PhaseRequest phase;
        visivo::profiles::StarFormationRequest star;
        /// Star formation: the other particle type of the snapshot, when a
        /// dataset of it is known; else the reference the backend opens it from.
        QString siblingDatasetId, siblingPath;
        /// Not empty: asks the diagram on show (generation exportFor) again
        /// with a FITS export, and copies it here; nothing is presented.
        QString exportPath;
        quint64 exportFor{ 0 };
    };
    std::optional<Job> buildJob(Kind kind);
    void start(const Job &job);
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void setVisible(bool visible) override;
    /// A tab of the Results row (ResultPlotRow sets the property): no Close button, and the
    /// tab strip's own show/hide is not a window closing.
    bool event(QEvent *event) override;
    void done(int result) override;
    bool hostedInRow() const;
    bool m_placed = false;   ///< the first show put the window inside its screen

    /// A tab as two halves: what to compute (null for the totals, which take no
    /// parameter) and what it gave. Alone they are stacked in the tab; detached,
    /// the first half goes to the Inspector.
    struct Page
    {
        QWidget *params{ nullptr };
        QWidget *result{ nullptr };
    };
    Page buildHistogramTab(const QStringList &numericFields);
    Page buildProfileTab(const QStringList &numericFields);
    Page buildPhaseTab(const QStringList &numericFields);
    Page buildTotalsTab();
    Page buildStarTab();
    /// The parameters block's own page of the diagnostic on show (and its caption).
    void showParametersOfCurrent();
    void updateResultTitle();
    void updateRadiusUnitChoices();
    void updateStarControls();
    void updateStarCentreControls();
    std::optional<visivo::profiles::CentreChoice> centreFrom(
            visivo::profiles::CentreMode mode, const std::array<double, 3> &point, QString *why);
    /// Fills the Star formation request from the controls; the dataset of the
    /// other particle type is resolved when the run goes out.
    std::optional<Job> buildStarJob();
    void updateGeometryControls();
    Kind currentKind() const;
    void run();
    void runKind(Kind kind);
    void cancel();
    void finishRun();
    void clearResult(Kind kind);
    void clearAllResults();
    void updatePopulation();
    void updateSaveButtons();
    /// "Run again on newest snapshot" (issue #601): the last run of the tab
    /// shown, asked again, unchanged, on the newest complete snapshot of the
    /// series this dialog's snapshot belongs to; the snapshot is opened on the
    /// backend (this dialog then works on it) and the result shown as any.
    void rerunOnNewest();
    void updateRerunButton();
    /// The population line for the snapshot the dialog is on now.
    void showGasPopulation();
    void updateCentreControls();
    std::optional<visivo::profiles::CentreChoice> chosenCentre(QString *why);
    void present(const Outcome &outcome);
    void presentHistogram(const BackendCatalogueDiagnosticsResponse &result);
    void presentProfile(const visivo::profiles::ProfileResult &result);
    void presentPhase(const visivo::profiles::PhaseResult &result);
    void presentTotals(const visivo::profiles::TotalsResult &result);
    void presentStar(const visivo::profiles::StarFormationResult &result);
    void plotStar();
    void setStarSummary(const QString &extra = QString());
    /// The dataset of the other particle type a run opened is kept for the
    /// next ones and closed with the dialog (or when it moves to another snapshot).
    void adoptSibling(const QString &datasetId);
    void closeSibling();
    void closeIfLastUser(const std::optional<visivo::DatasetLease::Ref> &letGo);
    void plotProfile();
    /// The save panel; the dialog is brought back to the front when it closes (the
    /// platform otherwise leaves the Data Hub on top).
    QString pickSaveFile(const QString &title, const QString &name, const QString &filter);
    void saveCsv();
    void savePng();
    void savePdf();
    void saveFits();
    /// Draws the phase diagram on show (m_phase) with the options as they are
    /// now: the contours follow their check box without a new run.
    void drawPhase();
    /// The gas preset's controls say the density chosen: axes, weight and
    /// scales of the preset, and the run.
    void applyGasPhasePreset();
    /// The export the backend wrote with the run, streamed to a file the user
    /// chose, on a worker (a remote backend takes a while).
    void downloadExport(const QString &workspaceFilename, const QString &localPath,
                        Kind kind = Kind::Phase);
    /// The answer of a Save FITS run: the file is saved, or the diagram on
    /// show now lists the export so the next Save copies it again.
    void finishExportRun(const Outcome &outcome);
    /// The phase summary: the closure text, then @p extra (the last save).
    void setPhaseSummary(const QString &extra = QString());
    QString defaultFigureName(const QString &suffix) const;
    QLabel *summaryOf(Kind kind) const;
    QCustomPlot *plotOf(Kind kind) const;

    QString m_backendUrl;
    QString m_backendToken;
    QString m_sessionId;
    QString m_datasetId;
    std::vector<BackendTabularFilter> m_filters;
    PointSource m_pickedPoint;
    TargetSource m_subfindTarget;

    BackendCatalogueDiagnosticsResponse m_histogram;
    visivo::profiles::ProfileResult m_profile;
    visivo::profiles::PhaseResult m_phase;
    bool m_hasHistogram = false;
    bool m_hasProfile = false;
    bool m_hasPhase = false;
    visivo::profiles::TotalsResult m_totals;
    bool m_hasTotals = false;
    /// What the phase diagram on show was asked for: its axes, scales and
    /// weight, which the controls may no longer say.
    visivo::profiles::PhaseRequest m_phaseAsked;
    /// The filters m_phaseAsked was computed with (a Save FITS asks again
    /// for the same population, not for the one the window has now).
    std::vector<BackendTabularFilter> m_phaseAskedFilters;
    /// Bumped whenever the diagram on show changes: an export answer is only
    /// added to the diagram it was asked for.
    quint64 m_phaseGeneration = 0;
    QPointer<QCPMarginGroup> m_phaseMargins;

    /// Bumped by every run and by Cancel: an answer for an older one is
    /// dropped.
    quint64 m_runId = 0;
    /// A run is shown as under way (the bar, Cancel), and of which kind.
    bool m_running = false;
    Kind m_runningKind = Kind::Histogram;
    bool m_runningExportOnly = false;   ///< the run is a Save FITS: the diagram on show stays
    /// A worker is still out, maybe one given up on: the next run waits for
    /// it, so the backend is never asked for two passes at once from here.
    bool m_inFlight = false;
    bool m_rerunQueued = false;
    Job m_queuedJob;
    /// The out worker's task: its progress, and the abort that cancels it on
    /// the backend (shared: it outlives this dialog).
    std::shared_ptr<visivo::BackendTaskControl> m_control;
    QFuture<Outcome> m_future;   ///< the last worker, waited for before the dataset closes
    bool m_ownsDataset = false;
    /// The last run of each kind (not a Save FITS), the request "run again on the
    /// newest snapshot" repeats.
    std::array<std::optional<Job>, 5> m_lastJob;
    /// A look for the newest snapshot (and its open) is out.
    bool m_findingNewest = false;
    /// What the population line says of the snapshot after a rerun moved the
    /// dialog to another one (empty before).
    QString m_snapshotNote;
    void showProgress();
    QElapsedTimer m_elapsed;
    QPointer<QTimer> m_tick;

    QPointer<QTabWidget> m_tabs;
    /// Split layout (#685): the parameter halves, in tab order, and the block that
    /// holds them while detached.
    std::array<QPointer<QWidget>, 5> m_params;
    QPointer<ToolParamBlock> m_block;
    QPointer<QComboBox> m_kindChoice;
    QPointer<QWidget> m_runBar;
    bool m_detached = false;
    std::function<void(QWidget *)> m_resultHost;
    QPointer<QPushButton> m_closeButton;
    bool m_presetTitle = false;   ///< the gas preset named the window; the kind does not
    QPointer<QLabel> m_population;
    QPointer<QProgressBar> m_progress;
    QPointer<QPushButton> m_run;
    QPointer<QPushButton> m_rerun;
    QPointer<QPushButton> m_cancel;
    QPointer<QPushButton> m_saveCsv;
    QPointer<QPushButton> m_savePng;
    QPointer<QPushButton> m_savePdf;
    QPointer<QPushButton> m_saveFits;

    // Histogram
    QPointer<QComboBox> m_field;
    QPointer<QComboBox> m_weight;
    QPointer<QSpinBox> m_bins;
    QPointer<QLabel> m_summary;
    QPointer<QCustomPlot> m_plot;

    // Profile
    QPointer<QComboBox> m_geometry;
    QPointer<QComboBox> m_centreMode;
    QPointer<QDoubleSpinBox> m_pointX, m_pointY, m_pointZ;
    QPointer<QPushButton> m_usePicked;
    QPointer<QLabel> m_targetLabel;
    /// The point the user typed, kept while the fields show a SubFind target's
    /// position, and put back when they are typed into again.
    std::array<double, 3> m_typedPoint{};
    bool m_showingTarget{ false };
    QPointer<QDoubleSpinBox> m_rMin, m_rMax;
    QPointer<QLabel> m_rangeLabel, m_binsLabel, m_heightLabel, m_axisLabel;
    QPointer<QCheckBox> m_useHeight;
    QPointer<QDoubleSpinBox> m_zMin, m_zMax;
    QPointer<QWidget> m_heightRow;
    QPointer<QSpinBox> m_profileBins;
    QPointer<QComboBox> m_profileAxis;
    QPointer<QListWidget> m_profileColumns;
    QPointer<QComboBox> m_profileShow;
    QPointer<QLabel> m_profileSummary;
    QPointer<QCustomPlot> m_profilePlot;
    QPointer<QComboBox> m_radiusUnit;
    QPointer<QLabel> m_radiusReason;   ///< why a unit of the choice is greyed

    // Phase diagram
    QPointer<QComboBox> m_phaseX, m_phaseY, m_phaseWeight;
    QPointer<QCheckBox> m_phaseXLog, m_phaseYLog;
    QPointer<QSpinBox> m_phaseXBins, m_phaseYBins;
    QPointer<QCheckBox> m_phaseContours;   ///< draw the mass-fraction contours
    QPointer<QCheckBox> m_phaseExport;     ///< the backend also writes FITS and CSV
    /// The gas preset (#594): present only in its dialog.
    QPointer<QWidget> m_gasRow;
    QPointer<QLabel> m_gasLabel;
    QPointer<QComboBox> m_gasDensity;
    QPointer<QPushButton> m_gasApply;
    QString m_snapshotName;
    QString m_phaseClosure;   ///< the summary's closure text, for setPhaseSummary()
    QPointer<QLabel> m_phaseSummary;
    QPointer<QCustomPlot> m_phasePlot;
    QPointer<PlotColourBar> m_phaseBar;

    // Totals
    QPointer<QLabel> m_totalsSummary;
    QPointer<QTableWidget> m_totalsTable;

    // Star formation of one object (#597)
    /// The SubFind object of the Profile and Star formation result on show (set only
    /// when a result is accepted) and of the run under way (set when it starts).
    visivo::profiles::ObjectIdentity m_profileObject, m_starObject;
    visivo::profiles::ObjectIdentity m_pendingProfileObject, m_pendingStarObject;
    QString m_snapshotPath, m_snapshotFormat;
    QJsonObject m_snapshotComponent;
    SiblingSource m_siblingSource;
    /// The other particle type, opened by this dialog (its to close).
    QString m_openedSibling;
    /// The other particle type when it is a window's table: held (counted as a user) so the
    /// window closing does not delete it under this dialog.
    visivo::DatasetLease m_borrowedSibling;
    visivo::profiles::StarFormationResult m_star;
    visivo::profiles::StarFormationRequest m_starAsked;
    bool m_hasStar = false;
    /// Bumped whenever the history on show changes (as m_phaseGeneration).
    quint64 m_starGeneration = 0;
    QPointer<QLabel> m_starAvailability;
    QPointer<QWidget> m_starControls;
    QPointer<QComboBox> m_starCentreMode;
    QPointer<QDoubleSpinBox> m_starX, m_starY, m_starZ;
    QPointer<QLabel> m_starTargetLabel;
    std::array<double, 3> m_starTypedPoint{};
    bool m_starShowingTarget{ false };
    QPointer<QDoubleSpinBox> m_aperture, m_binWidth;
    QPointer<QComboBox> m_apertureUnit, m_starTime;
    QPointer<QLabel> m_starUnitReason;
    QPointer<QLabel> m_starSummary;
    QPointer<QCustomPlot> m_starPlot;
};

#endif
