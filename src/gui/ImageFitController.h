#ifndef IMAGEFITCONTROLLER_H
#define IMAGEFITCONTROLLER_H
// ImageFitController.h
// The one logic path of the 2-D Gaussian component fit (issue #493), used by
// the image viewer and the cube viewer (on its 2-D slice and its moment maps).
//
// It owns the tool's Inspector block (ImageFitSettings), builds the request
// from it and from the window's selected region, hands the run to the window
// (the cube's moment maps need their file written first), and on the answer:
//
//   * draws each component as an ellipse region in the window's own region
//     list (ImageFitRegions.h), so every pane that draws regions draws it;
//   * fills the settings with the fitted values, so Fit again is a refit;
//   * shows the table (ImageFitResultsWindow);
//   * asks the window to open the model and residual maps as products and to
//     register the run, with its replay record.
//
// Everything specific to a window is a Host callback. The controller keeps the
// numbers of a run so its Session Data row can reopen the table; it never
// keeps the maps, which belong to their products, so removing those frees them.

#include "ImageFitWidgets.h"
#include "RegionModel.h"
#include "app/ImageFitRequest.h"
#include "app/ProductRegistry.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QVariantMap>

#include <functional>
#include <memory>

class ImageFitController : public QObject
{
    Q_OBJECT
public:
    /// The map the next fit reads, as the window resolves it.
    struct Target
    {
        bool useChannel{ false };
        int channel{ 0 };
        int originX{ 0 }, originY{ 0 };   ///< the map's pixel (0, 0) in the region list's pixels
        QString sourceLabel;              ///< "this image", "Moment 0, channels 12-80"
        QString mapName;                  ///< what the products are named after
        QVariantMap params;               ///< what Provenance says about the map
        /// Opaque to the controller: the window's own name for the map when it is
        /// not the dataset itself (a moment product).
        QString productKey;
    };

    /// What the run adds to the recipe beyond the fit's own step.
    struct Extras
    {
        QVariantMap params;
        QList<ReplayStep> leadingSteps;
    };
    using Done = std::function<void(const visivo::imagefit::Result &, const Extras &,
                                    const QString &error)>;

    struct Host
    {
        /// Resolves the map to fit; false with the reason when there is none.
        std::function<bool(Target *, QString *why)> target;
        /// Sends the request to the backend (on a worker) and calls Done on the
        /// GUI thread. The window supplies the dataset.
        std::function<void(const Target &, const visivo::imagefit::Request &, Done)> run;
        /// The request as the route takes it, when the window types brightnesses in a
        /// unit other than the file's (#856): what a replay records. Null: as it is.
        std::function<visivo::imagefit::Request(const visivo::imagefit::Request &)> fileRequest;
        visivo::regions::RegionList *regions{ nullptr };
        std::function<void()> regionsChanged;
        /// Product id scoped to the window.
        std::function<QString(const QString &stem)> scopedId;
        /// Opens one of the two maps as a product. @p residual: the signed map.
        std::function<void(const QString &label, const QByteArray &data, int x0, int y0, int w,
                           int h, bool residual, const QString &unit, const QVariantMap &params)>
                showMap;
        /// Registers the run as a Session Data product with its record.
        std::function<void(const QString &productId, const QString &label,
                           const QVariantMap &params, const QVariantMap &record,
                           const QList<ReplayStep> &replay)>
                registerRun;
        std::function<QWidget *()> parentWidget;
        /// Takes the results table of a run into the viewer's Results row (as the noise
        /// controller's result host does): the host adds it as a tab keyed by @p productId. Null:
        /// the table is a window of its own (a headless caller).
        std::function<void(const QString &productId, QWidget *table, const QString &title)> hostTable;
        std::function<void(const QString &message, int ms)> status;
        /// A fit has ended: the last call of a successful run (table, maps and row are up,
        /// after any window it opened has taken the focus), or of a failed one, after its
        /// error dialog has closed. Not called for a fit the user cancelled.
        std::function<void()> finished;
    };

    explicit ImageFitController(QObject *parent = nullptr);

    void setHost(Host host);
    ImageFitSettings *settings() const { return m_settings; }

    /// Re-reads what the tool would fit and the region it would use (on a tool
    /// switch-on, a pane change, a region selected).
    void refreshSource();

    /// Puts a run back on screen (table and ellipses); false when the id is
    /// not one of this window's runs.
    bool openProduct(const QString &productId);
    /// The window removed this run's product: its numbers and unkept ellipses go.
    void forgetRun(const QString &productId);
    bool ownsProduct(const QString &productId) const { return m_runs.contains(productId); }

    /// Pure: the request the settings and this region/target make.
    static visivo::imagefit::Request buildRequest(const ImageFitSettings &settings,
                                                  const Target &target,
                                                  const QJsonObject &region);

private:
    struct StoredRun
    {
        int id{ 0 };
        visivo::imagefit::Result result;   // without the maps
        QString title;
        QList<QPair<QString, QString>> provenance;
    };

    void fit();
    /// @p recorded is @p request as the route took it, built when the fit was sent.
    void onDone(const visivo::imagefit::Request &request,
                const visivo::imagefit::Request &recorded, const Target &target,
                const visivo::imagefit::Result &result, const Extras &extras, const QString &error);
    void showTable(const QString &productId);
    void keepRegions();
    void addPointRegions();

    Host m_host;
    QPointer<ImageFitSettings> m_settings;
    QHash<QString, std::shared_ptr<StoredRun>> m_runs;
    QHash<QString, QPointer<ImageFitResultsWindow>> m_tables;
    QString m_lastProductId;
    int m_runCount{ 0 };
    bool m_busy{ false };
};

#endif   // IMAGEFITCONTROLLER_H
