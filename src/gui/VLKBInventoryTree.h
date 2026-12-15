#pragma once

#include <memory>

#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QUuid>
#include <QWidget>

#include "VlkbLayerOrder.h"

class vtkWindowImage;

// ---------------------------------------------------------------------------
// Cutout — one row returned by the VLKB SIAv2 inventory query.
// ---------------------------------------------------------------------------
struct Cutout
{
    QString type;         ///< "image" | "cube"
    QString survey;       ///< obs_collection, e.g. "Hi-GAL Tiles"
    QString species;      ///< first part of obs_title, e.g. "Continuum"
    QString transition;   ///< second part of obs_title, e.g. "500 um"
    QString pubDID;       ///< bib_reference (used as tooltip)
    QString ivoID;        ///< obs_publisher_did — key for SODA cutout request
    double  spectrum_min  { 0. };
    double  spectrum_max  { 0. };
    int     overlap       { 4 };   ///< 3 = full overlap (green highlight)
    QString region_gal;   ///< s_region_galactic (space-separated polygon)
    QString pos_cutout;   ///< POS string passed to SODA, set by caller
};

// ---------------------------------------------------------------------------
// VLKBInventoryTree
//
// Displays the VOTable returned by the SIAv2 inventory search as a tree
// grouped by wavelength regime and data product type.
//
// When the user double-clicks a leaf item the widget emits
//   cutoutRequested(ivoID, pos)
// and the caller (MainWindow) is responsible for triggering the cutout
// download and opening the resulting FITS file.
// ---------------------------------------------------------------------------
class QStandardItem;
class QStandardItemModel;
class QModelIndex;
class QTreeView;
class QLineEdit;
class QLabel;
class QPushButton;
class QCheckBox;

class VLKBInventoryTree : public QWidget
{
    Q_OBJECT
public:
    /// @param votable   Raw VOTable bytes from siav2/query.
    /// @param posCutout POS string to pass verbatim to soda/sync (CIRCLE … or RANGE …).
    explicit VLKBInventoryTree(const QByteArray &votable,
                                const QString    &posCutout,
                                QWidget          *parent = nullptr);
    ~VLKBInventoryTree() override = default;

    /// Returns the vtkWindowImage that was opened from this inventory session,
    /// or nullptr if it has never been set or has since been closed.
    vtkWindowImage *linkedImageWindow() const;

    /// Called by MainWindow after it creates a new vtkWindowImage for this session.
    void setLinkedImageWindow(vtkWindowImage *win);

    // ── One window per inventory, not one per file ───────────────────────────
    //
    // The datasets in an inventory all cover the same patch of sky, so 2-D ones
    // belong as LAYERS of a single viewer. They did not get that when several
    // were downloaded at once: each cutout finishes independently, and the
    // first one to arrive opens the window through a chain of BLOCKING backend
    // calls. Those spin a nested event loop, which delivers the other
    // completions while the window does not exist yet, so each of them opens
    // one of its own. Downloading six pointings gave six windows; downloading
    // them one after another gave one, because by then the window was there.
    //
    // The cure is to claim the window BEFORE the first blocking call and park
    // the rest until it exists.

    /// True once a viewer has been claimed for this inventory but is not open
    /// yet. Set before any blocking work, so re-entrant completions see it.
    bool imageWindowPending() const { return m_imageWindowPending; }
    /// Claim the viewer. Returns false if somebody already has.
    bool claimImageWindow();
    /// Park a layer until the claimed window exists.
    void queuePendingLayer(const QString &backendPath, const QString &displayName);
    /// Hand over everything parked, and stop parking.
    QList<QPair<QString, QString>> takePendingLayers();
    /// The oldest parked layer, which opens the viewer; the claim stays.
    QPair<QString, QString> takeFirstPendingLayer();
    bool hasPendingLayers() const { return !m_pendingLayers.isEmpty(); }

    // The cutouts of one inventory finish in whatever order the archive
    // answers; the layers are parked in the order the rows were SELECTED.
    // A slot is reserved when the request goes out, and settled when it ends:
    // what that releases joins the parked layers, in selection order.
    // The order state is shared with the requests: closing the inventory must not drop a
    // cutout that finished early and waits for an earlier one still on its way.
    std::shared_ptr<visivo::VlkbLayerOrder> layerOrder() const { return m_layerOrder; }

public slots:
    /// Called by whoever performs the fetch, so the dialog can stop saying it
    /// is waiting. @p ok false keeps the failed dataset's name visible.
    void noteCutoutFinished(const QString &displayName, bool ok);

signals:
    /// Emitted when the user double-clicks a leaf item.
    /// @param ivoID       obs_publisher_did of the selected cutout.
    /// @param posCutout   POS string to pass to soda/sync.
    /// @param displayName Human-readable label (survey + band/transition).
    /// @param type        "image" or "cube".
    void cutoutRequested(const QString &ivoID, const QString &posCutout,
                         const QString &displayName, const QString &type);

    /// Same cutout, but deliberately in a viewer of its OWN rather than as a
    /// layer of the shared one. The default is a layer because the inventory's
    /// datasets are co-spatial; this is the escape hatch for comparing two of
    /// them side by side.
    void openInNewWindowRequested(const QString &ivoID, const QString &posCutout,
                                  const QString &displayName, const QString &type);

    /// Fetch the cutout and write it to disk WITHOUT opening it. For the case
    /// where the user wants the file, not the picture.
    void saveFileRequested(const QString &ivoID, const QString &posCutout,
                           const QString &displayName, const QString &type);

    /// The user asked for the selection as ONE asynchronous archive job rather
    /// than N synchronous cutouts. Parallel lists, one entry per dataset.
    void batchRequested(const QStringList &ivoIDs, const QString &posCutout,
                        const QStringList &displayNames, const QStringList &types);

private slots:
    void onDoubleClicked(const QModelIndex &idx);
    /// Right-click on a dataset row: open as a layer (the default action),
    /// open in its own window, or just save the file.
    void showRowContextMenu(const QPoint &pos);
    void onSelectionChanged();
    void downloadSelected();
    void requestBatch();
    void applyFilter(const QString &text);
    /// Re-run the current filter. Bound to the coverage checkbox.
    void reapplyFilter();

private:
    /// Hide the datasets that only partly overlap the queried region.
    void hidePartialCoverage();
    /// Note that a cutout request has just gone out, and refresh the status.
    void noteCutoutStarted(const QString &displayName);
    void updateStatus();

private slots:

private:
    struct WavelengthGroup { QString name; double lambdaMin; double lambdaMax; };

    void buildUi(const QString &posCutout);
    void setupWavelengthGroups();
    void setupTopLevels();
    void parseVOTable(const QByteArray &votable);
    void applyStyleHints(const QModelIndex &parent);
    void annotateCounts();                       ///< append "(N)" to branch nodes, grey empties
    int  countAndTag(QStandardItem *node);        ///< recursive leaf count + tagging
    bool filterNode(QStandardItem *node, const QString &needle);  ///< recursive hide/show
    /// Draw (or clear) the sky outline of @p idx on the linked image viewer.
    void showFootprintFor(const QModelIndex &idx);
    void requestCutout(const QModelIndex &idx);
    /// The (ivoID, pos, label, type) of a row, or an empty ivoID for a branch.
    /// Shared by every action so they cannot disagree about what a row means.
    struct RowRequest { QString ivoID, pos, displayName, type; };
    RowRequest rowRequest(const QModelIndex &idx) const;
    /// Let category rows use the full width instead of being elided in column 0.
    void spanGroupRows();   ///< shared by double-click + button
    int  groupIndexOf(double lambda) const;

    QTreeView          *m_tree        { nullptr };
    QStandardItemModel *m_model       { nullptr };
    QLineEdit          *m_filter      { nullptr };
    QLabel             *m_totalLabel  { nullptr };
    QCheckBox          *m_coverageOnly{ nullptr };
    QPushButton        *m_openButton  { nullptr };
    QPushButton        *m_batchButton { nullptr };
    QLabel             *m_status      { nullptr };  ///< "Requesting …" while fetches are out
    int                 m_pending     { 0 };        ///< cutout requests still in flight
    bool                m_busyCursorSet { false };
    bool                m_imageWindowPending{ false };
    QList<QPair<QString, QString>> m_pendingLayers;   ///< (backend path, label)
    std::shared_ptr<visivo::VlkbLayerOrder> m_layerOrder{
        std::make_shared<visivo::VlkbLayerOrder>() };   ///< selection order of the layers
    QString             m_lastRequested;
    QString             m_lastFailed;
    QList<WavelengthGroup>       m_groups;
    QHash<QUuid, Cutout>         m_cutouts;
    QString                      m_posCutout;
    QPointer<QMainWindow>        m_linkedImageWindow; ///< actual type: vtkWindowImage
};
