#ifndef PRODUCTREGISTRY_H
#define PRODUCTREGISTRY_H

// ProductRegistry — the one new model behind Design 1d (tappa 2). Every analysis
// tool that derives something from a dataset (moment map, PV diagram, noise
// estimate, line-width map, baseline cube, stack, channel maps, …) registers the
// result here, tagged with the *stable* parent dataset key (the FITS filepath,
// matching AnalysisParamStore / ThumbnailCache) plus the volatile backend ids and
// the parameter recipe. The session-data tree observes this registry to show each
// product nested under the dataset it came from instead of as an orphan window.
//
// In-memory and session-scoped (products live for the app run); nothing is
// persisted here — parameter recipes are already persisted by AnalysisParamStore.

#include "VbtByteOrder.h"
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QList>

class QWidget;

/// One service call of a product's replay: the route, and the request the
/// client sent it as the API takes it — the JSON body of a POST, or the query
/// of a binary POST — with numbers as numbers and seeds as [z, y, x], so a
/// script posts it back without parsing the display strings of the product's
/// `params`. What travelled as bytes (a mask) is named in `body`, not carried.
struct ReplayStep
{
    QString route;
    QVariantMap request;
    QString body;
};

struct AnalysisProduct
{
    QString productId;       ///< unique; assigned by the registry when empty
    /// Bumped by the registry on every registration and content change, so two
    /// snapshots of the same id can tell a replaced or rewritten product apart
    /// even when its metadata reads the same (#616).
    quint64 generation{ 0 };
    QString parentKey;       ///< stable dataset key (FITS filepath) it derives from
    QString parentLabel;     ///< display name of the parent dataset
    QString kind;            ///< "moment" | "pv" | "noise" | "linewidth" | …
    QString label;           ///< e.g. "Moment 0, integrated"
    QString renderer;        ///< non-empty ⇒ showable in a pane (§3.2); "" ⇒ Inspector-only
                             ///< (e.g. "moment2d"). Statistics/exports leave this empty.
    QString status{ QStringLiteral("ready") };  ///< "ready" | "running" | "failed"
    double  progress{ 1.0 }; ///< 0..1 (for running tasks)
    QVariantMap params;      ///< recipe (mirrors the AnalysisParamStore group)
    QString taskId;          ///< backend task id, if async
    QString sourceDatasetId; ///< volatile backend dataset id
    QString sessionId;       ///< backend session id
    /// The service calls that regenerate the product, in order: for a lasso
    /// cube the grow from the seed and parameters, then the apply of that
    /// selection. Each carries the request the client sent, typed, under the
    /// API's own field names (ReplayStep). Empty for a client-side measurement.
    QList<ReplayStep> replay;
    /// Why `params` alone do NOT regenerate the product, when they do not: a
    /// mask that was edited by hand, a fit that needs the mask it ran on. Empty
    /// when the routes above replay it from the record.
    QString replayCaveat;
    QString ownerId;         ///< the VIEWER WINDOW that produced+renders it (scope token). Two
                             ///< windows on the same dataset share parentKey but not ownerId, so
                             ///< product ids never collide and each window's tree shows only its
                             ///< own products (their render caches/widgets are per-window).
    QPointer<QWidget> window;///< result window to raise() on activation (optional)
    /// The exact recipe of the result window this product came from
    /// (ToolResultDialog::makeRecord), so the row can put it back on screen
    /// unchanged. Empty for products whose result is a pane or a file.
    QVariantMap resultView;
    /// WHERE the tool measured: the drawn region, or the probed voxel
    /// (ProductOrigin.h). Opening the row redraws it, so a number can be traced
    /// back to the geometry that produced it instead of only being described.
    /// Empty when the product has no geometry (a whole-image metric, a file).
    QVariantMap origin;
    /// A product of a VBT (issue #165): the byte order the backend read it in
    /// when the product was made, and the one its header declares. Taken by
    /// registerProduct (snapshotParentByteOrder) when left empty; a later
    /// reopen in another order does not change it.
    QString parentByteOrder;
    QString parentByteOrderDeclared;
    /// The ids of the products this one was made from (a residual map from the
    /// model it was subtracted from). Removing a product asks first when others
    /// list it here (SessionRemoval.h). Empty for a product that stands alone.
    QStringList dependsOn;
    /// The id of the window's region this measurement belongs to (statistics, a
    /// profile along it), or -1. Session Data shows such a product on the region's
    /// own row (a summary on it, a double-click opens it) rather than as a row of
    /// its own, and Provenance follows the region that is selected (#861).
    int regionId{ -1 };
};

/// Fill @p p's parentByteOrder from what the last open of its dataset on its
/// backend session answered (app/VbtByteOrder.h), unless it is already set.
inline void snapshotParentByteOrder(AnalysisProduct &p)
{
    if (!p.parentByteOrder.isEmpty())
        return;
    const auto [readIn, declared] = visivo::vbtReadOrder(p.sessionId, p.parentKey);
    p.parentByteOrder = readIn;
    p.parentByteOrderDeclared = declared;
}

class ProductRegistry : public QObject
{
    Q_OBJECT
public:
    static ProductRegistry &instance();

    /// Register a product. If @p p.productId is empty a unique one is assigned
    /// (returned). Emits productAdded.
    QString registerProduct(AnalysisProduct p);

    /// Update status/progress of a registered product (emits productUpdated).
    void setStatus(const QString &productId, const QString &status, double progress = 1.0);

    /// Remove a product (emits productRemoved). Used for a TRANSITORY live entry that a tool
    /// promotes-or-drops (e.g. the Extract-Spectrum live preview). No-op if not present.
    void removeProduct(const QString &productId);

    /// Replace a product's params (emits productUpdated). For a tool that
    /// registers its row when it STARTS — so the user sees it running — and only
    /// learns the recipe / output location when the result lands.
    void setParams(const QString &productId, const QVariantMap &params);

    /// A measurement measured again (a region's statistics on the next channel): its numbers,
    /// where it was measured and its result window change in one step, with one update, and
    /// nothing else of the row is touched.
    void setMeasurement(const QString &productId, const QVariantMap &params,
                        const QVariantMap &origin, const QVariantMap &record);

    /// Name the products @p productId was made from (emits productUpdated).
    void setDependsOn(const QString &productId, const QStringList &sources);

    /// Attach the result-window recipe (emits productUpdated).
    void setResultView(const QString &productId, const QVariantMap &record);

    /// Associate a result window with a product (for focus-on-activate).
    void attachWindow(const QString &productId, QWidget *window);

    QList<AnalysisProduct> productsFor(const QString &parentKey) const;
    QList<AnalysisProduct> all() const { return m_products; }
    AnalysisProduct product(const QString &productId) const;

    /// Mint a fresh, process-unique owner scope token for a viewer window. Each vtkWindowCube /
    /// vtkWindowImage calls this once so its products are tagged (and their ids salted) with a
    /// value distinct from every other window — even a second window on the same dataset.
    QString newOwnerScope();

signals:
    void productAdded(const AnalysisProduct &product);
    void productUpdated(const AnalysisProduct &product);
    void productRemoved(const QString &productId);

private:
    ProductRegistry() = default;
    int indexOf(const QString &productId) const;

    QList<AnalysisProduct> m_products;
    int m_counter = 0;
    quint64 m_generation = 0;   ///< AnalysisProduct::generation
    int m_ownerCounter = 0;   ///< monotonic source for newOwnerScope()
};

#endif // PRODUCTREGISTRY_H
