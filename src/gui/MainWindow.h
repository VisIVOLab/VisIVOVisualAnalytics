#ifndef MainWindow_h
#define MainWindow_h

#include "app/RecentDatasetsManager.h"
#include "app/SampProtocol.h"
#include "app/SessionRemoval.h"
#include "BusyStatus.h"
#include "VlkbLayerOrder.h"

#include <QDateTime>
#include <QElapsedTimer>

#include <optional>
#include <QHash>
#include <QSet>
#include <QMainWindow>
#include <functional>
#include <QPointer>
#include <QStringList>
#include <QUrl>
#include <QString>
#include <QTimer>

#include <memory>

class AuthWrapper;
class BackendClient;
struct BackendMcutoutItem;
struct BackendSampSendResult;
class CommandPalette;
class DataHubWidget;
class DiagnosticsWindow;
class HiPSWindow;
class SampClient;
class SampMessageHandler;
namespace visivo::figure { struct Context; }
class QAction;
class QLabel;
class QMenu;
class QNetworkAccessManager;
class ToolRun;
class QTabWidget;
class Settings;
class SourceFindDialog;
class VLKBInventoryTree;
class vtkWindowCatalogue3D;
class vtkWindowCube;
class vtkWindowImage;
struct BackendNode;
struct SkavaRoute;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class UpdateNotifier;

/// One open as it runs, for the Data Hub's "Last 5 jobs" (#133): how it ended
/// and whether it reached the backend. Owned by the open's entry point and
/// handed explicitly to the steps that continue it, so an open started from
/// another one's nested event loop, or a callback of another open, cannot
/// write into it. Times in ms since the epoch.
struct OpenRecord
{
    QString path;
    QString status{ QStringLiteral("failed") };   ///< until it is shown or cancelled
    bool reachedBackend{ false };
    bool record{ true };           ///< false: not a job (a dismissed chooser, async VBT)
    qint64 requestedMs{ 0 };       ///< when the user asked
    qint64 endedMs{ -1 };          ///< when the result was presented (-1: at the record's end)
    qint64 excludedMs{ 0 };        ///< time the user spent choosing a viewer
    QString backendUrl;            ///< the backend it was opened on
    QString backendToken;
    /// The window's busy indicator for this open (BusyStatus.h): told the
    /// outcome with the record, so it stops before an error box comes up.
    /// Not owned; null for an open that shows none.
    visivo::BusyStatus *busy{ nullptr };
};

/// The open's result is on screen (a viewer) or about to be (an error box):
/// its status, and its end, so a box's reading time is not counted.
inline void noteOpenEnded(OpenRecord *record, const QString &status)
{
    if (!record)
        return;
    record->status = status;
    record->endedMs = QDateTime::currentMSecsSinceEpoch();
    if (record->busy)
        record->busy->finish(status == QLatin1StringView("done")        ? visivo::BusyOutcome::Done
                             : status == QLatin1StringView("cancelled") ? visivo::BusyOutcome::Cancelled
                                                                        : visivo::BusyOutcome::Failed);
}

inline void noteOpenReachedBackend(OpenRecord *record, bool reached = true)
{
    if (record)
        record->reachedBackend = reached;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    /// An open refused before anything was asked of the backend, outside the
    /// open functions (a command-line path that is not a file here): listed
    /// in the Data Hub's "Last 5 jobs" as failed. @p requestedMs: when it was
    /// asked for (ms since the epoch; -1: now).
    void recordOpenRefusedHere(const QString &path, qint64 requestedMs = -1);

    /// Recent-datasets model, shared with viewer windows (dataset switcher).
    RecentDatasetsManager *recentDatasetsManager() const { return recentMgr; }

    // ── SAMP for the viewer windows (issue #130, MainWindow_Samp.cpp) ────────
    // One hub connection for the application, held here; a viewer sends ITS
    // data through these, naming itself as @p from so that the progress and
    // the answers show in its own status bar. An empty @p recipientId sends to
    // every tool that takes it, else to that tool only (a hub client id).
    bool sampConnected() const;
    /// The other tools that take @p mtype, as the hub last listed them.
    QList<Samp::Recipient> sampRecipients(const QString &mtype) const;
    /// SAMP ▸ Connect To Hub.
    void connectSampHub();
    /// A file is being staged, or the hub asked who takes one: one at a time.
    bool sampSendBusy() const;
    /// image.load.fits of the backend FITS @p path, named @p name.
    void sendFitsViaSamp(const QString &path, const QString &name, const QString &recipientId,
                         QMainWindow *from);
    /// table.load.* of the whole catalogue at @p path.
    void sendCatalogueFileViaSamp(const QString &path, const QString &name,
                                  const QString &recipientId, QMainWindow *from);
    /// A new VOTable of rows @p rows (0-based, in the table as opened) of the
    /// catalogue at @p path. Its rows stay linked to the catalogue's: a
    /// highlight in either tool is mapped through the subset.
    void sendCatalogueRowsViaSamp(const QString &path, const QString &name,
                                  const QList<qint64> &rows, const QString &recipientId,
                                  QMainWindow *from);
    /// Do other tools hold the catalogue @p tableKey (sent or received)?
    bool sampToolsHoldTable(const QString &tableKey) const;
    /// table.select.rowList of @p rows (catalogue rows) to every table the
    /// other tools hold of @p tableKey, renumbered for a subset copy. Returns
    /// how many tables were named.
    int selectRowsInSampTools(const QString &tableKey, const QList<qint64> &rows);
    /// coord.pointAt.sky. False (nothing sent) when not connected or not a
    /// sky position.
    bool sendSkyPositionViaSamp(double raDeg, double decDeg, const QString &recipientId);

public slots:
    /// Open a local dataset the DESKTOP asked for: a double-clicked FITS file, a
    /// drop on the Dock icon, a path on the command line. Public because the
    /// request arrives outside the UI (main()'s FileOpen relay). Raises the
    /// window first — the app may not be in front — and reports an unreadable
    /// path itself rather than failing silently.
    void openDatasetPath(const QString &path);
    /// Reopen a previously opened dataset (dataset switcher / Recent panel).
    void reopenDataset(const RecentDataset &dataset);
    /// The phase diagram of all the gas of a recent Gadget snapshot (#594): the
    /// backend reads the gas from the files, and the diagnostics dialog shows
    /// it, without opening the particles in a 3-D window.
    void showGasPhaseDiagram(const RecentDataset &dataset);

protected:
    void closeEvent(QCloseEvent *event) override;
    /// A window on a cluster (--connect-cluster): asks before closing it, which
    /// closes the tunnel and cancels the job. True to go ahead.
    bool confirmClusterDisconnect();
    /// Hides every window and leaves the event loop, without the per-window prompts.
    void exitApplication();

private slots:
    void setApplicationTheme();
    /// One *Open…* for every file: browse, ask the backend what it is, and
    /// send it to the viewer that suits it. Replaces the split between
    /// ``openData``/``openCatalogue3D``/``openVbt``, which made the user
    /// classify the file before opening it — and could not be answered for a
    /// `.fits`, since two of the three accepted one.
    void openAnything();
    void openData();
    void openCatalogue3D();
    void openVbt();
    void openVelocityField();   ///< F1: open a cosmic-flow velocity field (3-component FITS)
    /// Open the velocity field at @p path (a backend path) in the vector-field viewer:
    /// what the menu entry does once a file is chosen, and what Open… does when the
    /// classifier recognises one.
    /// @p backendUrl / @p backendToken: the backend that holds the file, when it is not
    /// the one Settings names (a product a task wrote); @p boxMpc the box to show it in
    /// (0: grid units), for a field gridded from particles (issue #34).
    void openVelocityFieldPath(const QString &path, OpenRecord *record = nullptr,
                               const QString &backendUrl = QString(),
                               const QString &backendToken = QString(), double boxMpc = 0.0);
    void openHiPS();
    /// Data ▸ HiPS Cutout — a FITS out of any HiPS survey (CDS hips2fits).
    void openHips2Fits();
    /// Data ▸ Cone Search — a VO Simple Cone Search, saved as a catalogue.
    void openConeSearch();
    /// Data ▸ ALMA Science Archive — search it and open an image or cube from
    /// it, fetched by the backend (issue #497).
    void openAlmaArchive();
    /// Browse an AREPO snapshot on the backend and extract a uniform cube.
    void openArepoSnapshot();
    /// Resample a PLUTO output on polar, cylindrical, spherical or stretched
    /// cells onto a uniform Cartesian grid (issue #527) and open the cube.
    void openPlutoCartesianView();
    /// Resample one field of an AMR output (RAMSES...) onto a uniform grid at a
    /// level, over the box or a region of it (issue #550), and open the cube.
    void openAmrUniformView();
    void openSettingsDialog();
    void openAboutDialog();
    void loadPanoramicView();
    void changeViewSelectionMode();
    void skyRegionSelected(const QString &point, const QString &area);
    void queryVlkb();   ///< Triggered by btnQuery in the VLKB panel
    /// VLKB cutouts for a list of sources read from a TSV file (legacy "user table").
    void openSourceTableCutouts();
    /// One asynchronous VLKB cutout job for @p items, in its own window.
    void startMcutoutJob(const QVector<BackendMcutoutItem> &items, const QStringList &labels);
    /// File > Replay Recipe…: a visivo-recipe/1 file's service calls, posted again to
    /// the backend in use against the dataset it names (RecipeReplay.h).
    void replayRecipe();
    /// Keep the VLKB panel honest: say which region the Query button will
    /// actually send, and refuse to send one that has no size.
    void refreshVlkbQueryPreview();

private:
    /// Live description of the region the VLKB Query button would send, shown
    /// under the coordinate fields. Which SHAPE is sent is decided by which
    /// fields are filled — radius means a cone, dl/db a box — and nothing said
    /// so, least of all the "Selection" radios, which only control what the sky
    /// view draws.
    QPointer<QLabel> m_vlkbQueryPreview;
    /// Progress affordance for a VLKB inventory query, and the watchdog that
    /// ends it if the service never answers at all.
    ToolRun *m_vlkbQueryRun{ nullptr };   ///< the VLKB search, shown beside the Query button
    ToolRun *m_decompressRun{ nullptr };  ///< decompressing a .fits.gz / dataset directory before an open
    ToolRun *m_openRun{ nullptr };        ///< the open request itself; one strip, for the first open in flight
    QPointer<QTimer> m_vlkbQueryWatchdog;

    void buildDataMenu();
    void buildSampMenu();
    /// Builds the Data Hub's "Combine" menu: the operations that take SEVERAL
    /// of the session's datasets and produce a new one, and so have no owning
    /// viewer window. Single-view tools live in the viewers (see the comment on
    /// the implementation for what moved where).
    void buildCombineMenu();
    /// Enable/disable Combine's entries from what the session actually holds.
    void refreshCombineMenuState();
    void syncDataHubSettings();
    void syncSampSettings();
    void updateSampActions();
    void handleSampImageLoad(const QString &url, const QString &name,
                             const QString &replyToken);
    void handleSampTableLoad(const QString &url, const QString &tableId, const QString &name,
                             const QString &mtype, const QString &replyToken);
    void handleSampSkyCoord(double raDeg, double decDeg);
    void handleSampHighlightRow(const QString &tableId, const QString &url, qint64 row,
                                const QString &senderId);
    void handleSampSelectRows(const QString &tableId, const QString &url,
                              const QList<qint64> &rows, const QString &senderId);
    /// A row the user selected in a catalogue viewer, for table.highlight.row.
    void sendSampRowHighlight(const QString &tableKey, qint64 row);
    /// Make the file at a received SAMP @p url a path the backend can open,
    /// then call @p done with it (never on failure, which is reported here,
    /// and answered to the sender when @p replyToken is a call's).
    /// @p staged: the path is a copy in the backend's SAMP store (which
    /// cleans it up), not the sender's own file read where it is.
    /// A hub-local http URL cannot be fetched by a remote backend, so the
    /// client downloads it and uploads it; a file: URL is used in place by a
    /// local backend.
    void stageSampUrl(const QString &url, const QString &mtype, const QString &fileName,
                      const QString &what, const QString &replyToken,
                      std::function<void(const QString &backendPath, bool staged)> done);
    /// Stage a file on the backend off the GUI thread (@p stage runs on a
    /// worker), then ask every SAMP tool to load it with a call, and report
    /// who was asked and what each answered. @p what: "catalogue", "image".
    /// @p pendingTableId: the table-id a table send was registered under in
    /// m_sampPendingTables; forgotten again on every path where it fails.
    void sendViaSamp(const QString &what, const QString &name, const QString &recipientId,
                     QMainWindow *from,
                     std::function<BackendSampSendResult(const BackendClient &)> stage,
                     const QString &pendingTableId = QString());
    /// Show a SAMP send's progress here and in the viewer it came from.
    void showSampStatus(QMainWindow *from, const QString &text, int timeoutMs = 0);
    /// The name a SAMP sender goes by (its samp.name), else its id.
    QString sampSenderName(const QString &senderId) const;
    void sendCurrentFitsViaSamp();
    /// The large-table question, then the staging and the send.
    void sendCatalogueViaSamp(const QString &path, const QString &format, const QString &name,
                              const QString &recipientId, QMainWindow *from);
    void sendCurrentCatalogueViaSamp();

    // Path-based open helpers (skip the file browser dialog, used for reopen).
    /// False when the backend is unreachable or could not open @p path (the
    /// user has been told why).
    /// @p record: the open this continues (dispatchOpenForPath), or null
    /// for an open of its own, which then records itself.
    bool doOpenDataPath(const QString &path, OpenRecord *record = nullptr);
    /// A failed open that needs no choice: red text on the status-bar strip, full reason on hover.
    void reportOpenFailureOnStrip(const QString &path, const QString &reason);
    /// A compressed FITS (.fits.gz, .fz) is decompressed on the backend first,
    /// behind a progress window with Cancel (issue #57). False when the open
    /// must stop: cancelled or refused because another file is being
    /// decompressed (said in the status bar), or failed (said in a box).
    bool decompressBeforeOpen(const BackendClient &client, const QString &path,
                              OpenRecord *record = nullptr);
    /// Ask the backend for the Data Hub's activity now, once the current open
    /// has returned (see the call sites).
    void refreshDataHubAfterOpen();
    /// When the user asked for @p path to open, for the decompression's
    /// clock: dispatchOpenForPath() notes it before its health check and
    /// classification; an open that did not come through it starts now.
    QElapsedTimer openRequestedAt(const QString &path) const;
    QElapsedTimer m_openRequestClock;   ///< set while dispatchOpenForPath() runs
    QString m_openRequestPath;
    /// A record of the open under way, for "Last 5 jobs", from the request
    /// at @p requestedAt (invalid: now), against the configured backend.
    OpenRecord startOpenRecord(const QString &path, const QElapsedTimer &requestedAt) const;
    /// Hand the record to the Data Hub and refresh its list.
    void endOpenRecord(const OpenRecord &record);
    /// Classify ``path`` on the backend and open it accordingly, asking the
    /// user only when the content itself is ambiguous (a FITS table can be a
    /// catalogue or an overlay) or unrecognised.
    void dispatchOpenForPath(const QString &path);
    /// Several files picked at once (#577): the 2-D images become the layers of
    /// one window (the first is its image), every other file opens as it does
    /// when picked alone, in a window of its own.
    void openSelection(const QStringList &paths);
    /// The image window @p old lost the image it was built on (#577): open
    /// @p path, its next layer, in a window of its own with @p layerPaths on it,
    /// move the regions and annotations over, and close @p old.
    void rebuildImageWindowOn(vtkWindowImage *old, const QString &path,
                              const QStringList &layerPaths, const QStringList &layerLabels,
                              const QList<visivo::removal::LayerDisplay> &layerDisplays,
                              const visivo::removal::LayerDisplay &baseDisplay);
    /// The image window the last open created, or null: how openSelection and
    /// rebuildImageWindowOn find the window dispatchOpenForPath made.
    QPointer<vtkWindowImage> m_lastImageWindow;
    /// A recent dataset from another backend than this window's: offer to open
    /// a window on its cluster, or say where it is.
    void reopenOnItsBackend(const RecentDataset &dataset);
    /// The entry's file is gone (on this machine, or on the remote backend
    /// @p where names): say so on the open strip and list it as a failed open. The entry
    /// is forgotten from its own row in the Data Hub, which the text points to.
    void reportMissingRecent(const RecentDataset &dataset, const QString &where);
    /// The new viewer (it may hold no rows when the open failed: see
    /// vtkWindowCatalogue3D::hasLoadedRows()).
    /// @p displayName (optional): the name to show instead of the file's (a
    /// table received over SAMP). @p temporaryCopy: the file is a staged copy
    /// that may be cleaned up, so it is neither shown as a path nor kept
    /// among the recent datasets.
    vtkWindowCatalogue3D *doOpenCataloguePath(const QString &path,
                                              const QStringList &paths = QStringList(),
                                              const QString &displayName = QString(),
                                              bool temporaryCopy = false);
    /// Resolve a remote URL → download via VisIVO backend → open. Used by
    /// the SKAVA Discovery tab after a DataLink lookup. ``obsId`` is the
    /// SKAVA-side identifier, used as a filename hint in the cache and as
    /// the display name for the Recent Datasets panel.
    void doOpenDataFromUrl(const QString &url, const QString &obsId,
                           const QString &remoteBearerToken = QString());
    /// Backend-aware open driven by a full SKAVA DataLink response. When
    /// SKAVA advertises a ``visivo-backend`` service descriptor that
    /// matches a registered backend, route the open through that backend
    /// (compute next to data, no download); a backend that refuses is
    /// followed by the next one in SKAVA's ranking. When no descriptor
    /// matches, fall back to ``doOpenDataFromUrl`` (download via local
    /// backend). ``preferredNode`` (a SKAVA node code) is tried first.
    /// See docs/technical/design/distributed-backend-design.md §4.2.
    void doOpenSkavaDataset(const QString &obsId,
                              const struct SkavaDatalinkResponse &datalink,
                              const QString &preferredNode = QString());
    /// Open on ``candidates[index]``; on refusal, on the next candidate, with
    /// the refusal added to ``reasons``; past the last one, explain
    /// (``openSkavaWithoutRoute``).
    void openSkavaOnCandidate(const QString &obsId,
                              const struct SkavaDatalinkResponse &datalink,
                              const QList<SkavaRoute> &candidates, int index,
                              const QStringList &reasons);
    /// An operation next to the data, chosen in the SKAVA tab: ``kind`` is
    /// "cutout", "moment", "pv" or "sourcefind". Dispatches to the handlers
    /// below.
    void doSkavaNodeOperation(const QString &kind, const QString &obsId,
                              const struct SkavaDatalinkResponse &datalink);
    /// SKAVA "SODA subset": prompt for a POS/BAND/TIME region, run the cutout
    /// on the dataset's node (the SODA job service SKAVA advertises for it,
    /// else the co-located backend's own cutout route) and open the result
    /// in place. Falls back with a clear message when the dataset has no
    /// co-located backend / non-file replica. Kept distinct from the
    /// VLKB-specific cutout flow in ``queryVlkb``.
    void doSkavaSodaSubset(const QString &obsId,
                             const struct SkavaDatalinkResponse &datalink);
    /// A product computed on the node next to the data ("moment" or "pv"),
    /// through the SODA job service SKAVA advertises for the dataset, then
    /// opened in place on that node.
    void doSkavaNodeProduct(const QString &kind, const QString &obsId,
                            const struct SkavaDatalinkResponse &datalink);
    /// A source finder run next to the data: the dataset is opened on its
    /// node and the finder runs there; its mask and catalogue open from the
    /// node.
    void doSkavaSourceFind(const QString &obsId,
                           const struct SkavaDatalinkResponse &datalink);
    /// No registered backend could open a SKAVA dataset: download an http(s)
    /// copy through the local backend, or — for a file:// copy that exists
    /// only on its node — explain why (``reasons``) and offer to register the
    /// backend SKAVA advertises for that node, then retry.
    void openSkavaWithoutRoute(const QString &obsId,
                               const struct SkavaDatalinkResponse &datalink,
                               const QStringList &reasons);
    /// Open a backend-side FITS produced by an advanced product (map math,
    /// mosaic) in the viewer, using the science backend that computed it.
    void openBackendProductFits(const QString &backendUrl, const QString &backendToken,
                                  const QString &path, const QString &displayName);
    /// Open the SoFiA-2 source-finding dialog for a dataset and wire its mask-cube
    /// overlay. Shared by the Science menu action and the copilot's show_sources.
    /// Returns the dialog (deleted on close) so the cube viewer can record its
    /// runs; null when there is no dataset.
    SourceFindDialog *openSourceFinder(const QString &backendUrl, const QString &backendToken,
                                       const QString &sessionId, const QString &datasetId);
    /// Action handlers for the advanced 2-D product use cases.
    /// @p onDone, when given, receives the rendered file's path so the calling
    /// viewer can record the figure as a product of its own.
    /// @p context is what the viewer that asks shows (its colour map and range,
    /// its contours, regions and annotations): the dialog starts from it.
    void runPublicationFigure(const QString &backendUrl, const QString &backendToken,
                              const QString &sessionId, const QString &datasetId,
                              const visivo::figure::Context &context,
                              std::function<void(const QString &outputPath, const QVariantMap &options)> onDone = {});   ///< UC 1.3, #41
    /// @p onDone receives the metrics: the calling viewer records and shows them.
    void runImageQuality(const QString &backendUrl, const QString &backendToken,
                         const QString &sessionId, const QString &datasetId,
                         std::function<void(const QVariantMap &metrics)> onDone = {});        ///< UC 4.2
    void runPixelMath();           ///< UC 3.2
    void runMosaic();              ///< UC 3.3
    /// Shared viewer-creation logic used by both ``doOpenDataPath`` (local
    /// path open) and ``doOpenDataFromUrl`` (SKAVA HTTP open). ``path`` is
    /// the *display* identifier — window title, Recent Datasets entry,
    /// SAMP metadata — and may be a SKAVA obs_id rather than a real file
    /// path when the dataset came in through ``openDatasetFromUrl``.
    /// Connect an image viewer's product requests (Publication Figure, Image
    /// Quality) to this window, binding them to THAT viewer's dataset. Every
    /// path that creates a vtkWindowImage must call it.
    void wireImageViewerProducts(vtkWindowImage *window,
                                 const QString &backendUrl, const QString &backendToken,
                                 const QString &sessionId, const QString &datasetId);
    /// Record the backend session a newly opened dataset belongs to, and refresh
    /// the Combine menu from it.
    void adoptSessionContext(const QString &backendUrl, const QString &backendToken,
                             const QString &sessionId, const QString &datasetId,
                             int depth, const QString &spectralAxisType,
                             const QString &spectralAxisUnit);
    void openViewerFromOpenedDataset(const QString &path,
                                       const struct BackendOpenDatasetResult &opened,
                                       const class BackendClient &client,
                                       OpenRecord *record = nullptr,
                                       vtkWindowCube *replacing = nullptr);
    /// The timeline of a cube window stepped to another output (issue #586) and
    /// it is open on the backend: the window that replaces @p from is made by
    /// the open path every cube takes, and @p from is closed.
    void openSeriesOutput(vtkWindowCube *from, const QString &backendUrl,
                          const QString &backendToken, const QString &sessionId);
    /// @p userStarted: an open the user asked for (the byte order chosen for
    /// the file earlier is not sent, so the backend can warn again, issue
    /// #165); false for the automatic ones (a reopen after a session expiry,
    /// the reopen after the byte-order question).
    void doOpenVbtPath(const QString &path, bool userStarted = true);

    /// Open a VLKB 2D cutout (backend path) in a new vtkWindowImage, label its
    /// master layer with @p displayName, and associate the window with @p tree
    /// so subsequent 2D items from the same inventory session are added as layers.
    /// @p tree is a QPointer, not a raw pointer: the inventory has
    /// WA_DeleteOnClose and the backend calls in here spin an event loop, so it
    /// can be closed while they run.
    /// What to do with a VLKB cutout once it has been fetched.
    enum class VlkbCutoutMode {
        Layer,       ///< add to the inventory's shared viewer (the default)
        NewWindow,   ///< a viewer of its own, for side-by-side comparison
        SaveOnly,    ///< keep the file, do not open it
    };
    /// Fetch one inventory dataset and act on it. The fetch, the error report
    /// and the dialog's "requesting…" bookkeeping are identical for all three
    /// modes, so they are written once.
    void fetchVlkbCutout(const QString &ivoID, const QString &pos,
                         const QString &displayName, const QString &type,
                         QPointer<VLKBInventoryTree> tree, VlkbCutoutMode mode);

    /// Put the layers a VLKB inventory has released (in selection order) into
    /// its shared viewer: the first one opens it, the rest follow, and a
    /// window that cannot be opened is reported, not forgotten.
    void drainVlkbLayers(QPointer<VLKBInventoryTree> tree);
    /// Layers the selection order has released: parked in the inventory's shared viewer, or,
    /// when the inventory was closed meanwhile, added to the orphan viewer.
    void addReleasedVlkbLayers(QPointer<VLKBInventoryTree> tree,
                               const QList<visivo::VlkbLayerOrder::Layer> &released);
    /// A cutout whose inventory window was closed while it was in flight: the
    /// ones that follow join the viewer the first of them opens, instead of a
    /// window each.
    void addOrphanVlkbLayer(const QString &backendPath, const QString &displayName);
    QPointer<vtkWindowImage> m_vlkbOrphanWindow;
    bool m_vlkbOrphanOpening{ false };
    QList<QPair<QString, QString>> m_vlkbOrphanParked;

    /// Keep a fetched cutout as a file, without opening it. The cutout lives on
    /// the BACKEND, which may be another machine, so it travels: workspace copy,
    /// then download to the path the user picked.
    void saveVlkbCutoutAs(const QString &backendPath, const QString &displayName);

    void openVlkbImageLayer(const QString &backendPath, const QString &displayName,
                             QPointer<VLKBInventoryTree> tree);
    /// Open a VLKB image in a new viewer and return it; nullptr if it failed or
    /// was not an image (a cube then opens in its own viewer).
    vtkWindowImage *openVlkbImageViewer(const QString &backendPath, const QString &displayName);
    /// Open the unpacked cutouts of a batch job: the images of each source as
    /// layers of one viewer, each cube in its own window.
    void openMcutoutResults(const QVector<struct McutoutResultFile> &files);

    Ui::MainWindow *ui;
    QPointer<Settings>               settings;
    QPointer<AuthWrapper>            auth;
    QPointer<DiagnosticsWindow>      diagnosticsWindow;
    QPointer<DataHubWidget>          dataHub;
    QPointer<HiPSWindow>             m_lastHiPSWindow;
    QPointer<QTabWidget>             m_tabs;
    QPointer<RecentDatasetsManager>  recentMgr;
    QPointer<UpdateNotifier>         updateNotifier;   ///< new-release notice (Help ▸ Check for Updates…)
    // VLKB tab is closeable but the widget itself is preserved across
    // close/reopen so the inventory state is not lost. Held here so we can
    // distinguish it from genuinely-disposable tabs in the close handler.
    QPointer<QWidget>                m_vlkbPanel;
    QPointer<QWidget>                m_skavaPanel;   ///< created on first revealSkavaTab()
    QPointer<CommandPalette>         m_commandPalette;
    /// Palette groups contributed by the active viewer's menus. Cleared and
    /// rebuilt on every open, so a viewer that has been closed since leaves
    /// nothing behind in the list.
    QStringList                      m_paletteWindowGroups;

    // Backend diagnostics mirror — polls /v1/diagnostics/events every few
    // seconds and re-publishes each new entry into DiagnosticsManager, so
    // the desktop Diagnostics window shows backend log lines next to the
    // client-side ones. ``m_backendDiagSince`` is the high-water-mark.
    QTimer  m_backendDiagPollTimer;
    qint64  m_backendDiagSince{ 0 };
    bool    m_backendDiagPollInFlight{ false };
    void    pollBackendDiagnosticsOnce();

    // Build/refresh the command palette's action set. Called on demand each
    // time ⌘K is pressed so dynamic groups (recent datasets) stay current.
    void rebuildCommandPalette();
    // Q_INVOKABLE so child windows (vtkWindowCube, vtkWindowImage, …) can
    // open the palette via QMetaObject::invokeMethod without linking against
    // MainWindow's class definition.
    Q_INVOKABLE void openCommandPalette();
    // Q_INVOKABLE for the same reason: a particle window opens the smoothed
    // slice or cube the backend wrote (issue #599) through the open path every
    // product takes (an image window for an image, a cube window for a cube).
    Q_INVOKABLE void openBackendProduct(const QString &backendUrl, const QString &backendToken,
                                        const QString &backendPath);
    // The velocity field a particle window gridded (issue #34): the vector-field
    // viewer, in the box the grid spans.
    Q_INVOKABLE void openBackendVelocityProduct(const QString &backendUrl,
                                                const QString &backendToken,
                                                const QString &backendPath, double boxMpc);
    // The file a particle window copied from a snapshot on its backend (issue
    // #601): a local file, opened with THIS computer's backend even when this
    // window works on a cluster's.
    Q_INVOKABLE void openLocalCopy(const QString &localPath);

    // Brings the VLKB panel to focus. Re-adds the tab if the user previously
    // closed it. Used by both the Data Hub Quick action and the command
    // palette entry.
    void revealVLKBTab();
    // Brings the SKAVA discovery panel to focus, creating it on first use and
    // re-adding the tab when the user closed it (the panel is kept, with its
    // filters and results).
    void revealSkavaTab();
    /// Point the panoramic view at the Galactic plane once its page has loaded.
    void frameGalacticPlane();
    /// Panoramic-view load state: the URL last asked for, whether the
    /// loadFinished handler is already connected (it is connected once, not per
    /// load), and whether what is on screen is our own error page.
    QUrl m_panoramicUrl;
    /// The panoramic page is set up on the first reveal of the VLKB tab.
    bool m_panoramicStarted = false;
    void startPanoramicView();
    bool m_panoramicHandlerConnected = false;
    bool m_panoramicShowingError = false;
    std::unique_ptr<BackendClient>   m_sampBackendClient;
    QPointer<SampClient>             m_sampClient;
    QPointer<SampMessageHandler>     m_sampHandler;

    // Science menu — tracks the most recently opened backend dataset.
    QString  m_sciBackendUrl;
    QString  m_sciSessionId;
    QString  m_sciToken;
    QString  m_sciDatasetId;
    int      m_sciDepth{ 1 };
    double   m_sciThreshold{ 0.0 };
    QString  m_sciSpectralAxisType;  ///< Backend CTYPE3, e.g. "VRAD", "FREQ".
    QString  m_sciSpectralAxisUnit;  ///< Backend CUNIT3, e.g. "km/s", "GHz".

    QPointer<QMenu>   m_scienceMenu;
    // Line-Width, Baseline, Stack, Source Finding, Publication Figure and
    // Image Quality used to be Data-Hub actions here. They are tools of a
    // single view and now live in the viewer that owns the data (the cube's and
    // the image's Analysis lists), which is the only place that knows which
    // dataset the user means.
    QMenu *m_viewMenu{ nullptr };
    QPointer<QAction> m_actPixelMath;     ///< UC 3.2 pixel math / spectral index
    QPointer<QAction> m_actMosaic;        ///< UC 3.3 noise-weighted mosaic
    QPointer<QMenu>   m_sampMenu;
    QPointer<QAction> m_actSampConnect;
    QPointer<QAction> m_actSampDisconnect;
    QPointer<QAction> m_actSampSendCurrentFits;
    QPointer<QAction> m_actSampSendCurrentCatalogue;
    /// The SAMP menu's first line: connected or not, and whether VisIVO can
    /// receive. This is where the SAMP status is shown (with Diagnostics).
    QPointer<QAction> m_actSampStatus;
    /// Which local catalogue each SAMP table (table-id / url) is.
    SampTableRegistry m_sampTables;
    QPointer<QNetworkAccessManager> m_sampNam;   ///< downloads of received SAMP URLs
    /// A file sent as a SAMP call, until every tool asked has answered.
    /// Answers can come before the hub says whom it asked (callSent).
    struct SampSend
    {
        QString name;
        bool recipientsKnown{ false };
        QStringList asked;
        QSet<QString> answered;
        QString lastAnswer;   ///< shown when the last answer came before callSent
        QPointer<QMainWindow> from;   ///< the viewer it was sent from (null: here)
        QString pendingTableId;       ///< a table's, until the hub says it went out
    };
    QHash<QString, SampSend> m_sampSends;   ///< callAll tag → send
    /// The status line for @p tag: waiting for whom, or done (then forgotten).
    void showSampSendProgress(const QString &tag, const QString &lastAnswer);
    bool m_sampSendInFlight{ false };   ///< a file is being staged for SAMP
    /// Before a file is staged, the hub is asked whether any tool takes it:
    /// staging a large table takes tens of seconds, for nothing if none does.
    struct SampSubscriberCheck
    {
        QString name;    ///< the file, as the messages call it
        QString mtype;
        QString backendUrl;   ///< where the file is: a send to another backend is dropped
        std::function<void()> proceed;
        QPointer<QMainWindow> from;
    };
    QHash<QString, SampSubscriberCheck> m_sampSubscriberChecks;   ///< askSubscribers tag →
    /// Ask the hub who takes @p mtype; @p proceed runs if any tool does (or
    /// the hub could not say), otherwise the user is told nobody does.
    /// With @p recipientId, only that tool is checked, from the client list.
    void whenSampToolTakes(const QString &mtype, const QString &name, const QString &recipientId,
                           QMainWindow *from, std::function<void()> proceed);
    /// Tables being sent: their identity is recorded in m_sampTables only
    /// once the table really went out.
    SampPendingTables m_sampPendingTables;
    /// The local catalogue a SAMP row message names: a table already
    /// exchanged, or one whose send is still returning from the hub (a tool
    /// can highlight a row of it before VisIVO hears the send went out).
    QString sampLocalKeyFor(const QString &tableId, const QString &url) const;
    /// As sampLocalKeyFor(), with the subset that table holds (none: whole).
    std::optional<SampTableRegistry::Entry> sampTableFor(const QString &tableId,
                                                         const QString &url) const;
    QString           m_sampCurrentFitsPath;
    QString           m_sampCurrentFitsName;
    QString           m_sampCurrentCataloguePath;
    QString           m_sampCurrentCatalogueName;
    QString           m_sampCurrentCatalogueFormat;

    void openDiagnosticsWindow();

    // ── "Served by" backend badge ─────────────────────────────────────────
    // Permanent widget in the status bar showing which backend is currently
    // active. Updated by ``setActiveBackendBadge()`` whenever a dataset
    // open routes through a remote SRC backend (``Backend: <name>`` in
    // accent colour) or falls back to the local backend (``Backend:
    // Local`` in muted colour).
    QPointer<QLabel> m_backendBadge;
    /// ``reason`` is SKAVA's ranking reason for the node, shown as the tooltip.
    void setActiveBackendBadge(const BackendNode &node, const QString &reason = QString());


};


#endif
