#ifndef AlmaArchiveWindow_h
#define AlmaArchiveWindow_h

// AlmaArchiveWindow.h
// Search the ALMA Science Archive and open one of its images or cubes without
// downloading it first (issue #497).
//
// The archive is searched (ObsCore TAP), its DataLink read and the product
// fetched by the BACKEND: on a remote backend the file goes from ALMA to that
// machine and the viewer opens it there, nothing passes through this computer.
// Where the archive offers a SODA cutout the window asks for one and only the
// cutout is fetched. The size of a product is on its row, and a large one is
// asked about before anything starts.
//
// The window only finds and fetches; what is fetched is a backend path, which
// MainWindow opens through the ordinary open, so every viewer and tool sees it.

#include "app/AlmaArchive.h"
#include "app/BackendClient.h"

#include <QFutureWatcher>
#include <QPointer>
#include <QWidget>

#include <memory>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class ToolRun;
class QPushButton;
class QTableWidget;

class AlmaArchiveWindow : public QWidget
{
    Q_OBJECT

public:
    AlmaArchiveWindow(const QString &backendUrl, const QString &backendToken,
                      QWidget *parent = nullptr);
    ~AlmaArchiveWindow() override;

    /// The backend this window searches and fetches on: a fetched path is
    /// only meaningful there.
    QString backendUrl() const { return m_backendUrl; }
    QString backendToken() const { return m_backendToken; }

    /// A failure with nothing to choose, said on this window's own strip (red, full text on
    /// hover), as the product fetch says its own.
    void showFailure(const QString &text);

signals:
    /// A product is on the backend at @p backendPath, ready to open.
    void productReady(const QString &backendPath, const QString &displayName);

private slots:
    void search();
    void onSearchFinished();
    void onObservationChanged();
    void onProductChanged();
    void openSelected();
    void onFetchFinished();

private:
    struct PreviewOutcome
    {
        int serial{ 0 };
        QByteArray png;
        QString error;
    };
    struct FetchOutcome
    {
        visivo::alma::FetchResult result;
        bool cancelled{ false };
    };

    void buildUi();
    void onProductsFinished();
    void setBusyForSearch(bool busy);
    void fillObservations();
    void fillProducts();
    void showPreview(const visivo::alma::Product &product);
    void setPreviewText(const QString &text);
    void updateOpenState();
    const visivo::alma::Product *currentProduct() const;
    const visivo::alma::Observation *currentObservation() const;
    visivo::alma::SearchRequest searchRequest(bool *ok) const;

    QString m_backendUrl;
    QString m_backendToken;

    visivo::alma::SearchResult m_search;
    visivo::alma::ProductList m_products;
    int m_previewSerial{ 0 };
    bool m_fetching{ false };
    std::shared_ptr<visivo::BackendTaskControl> m_control;
    /// Progress with Cancel, in place of the Search and Fetch buttons while they run.
    ToolRun *m_searchRun{ nullptr };
    ToolRun *m_fetchRun{ nullptr };
    quint64 m_searchRunId{ 0 };
    quint64 m_fetchRunId{ 0 };

    QFutureWatcher<visivo::alma::SearchResult> m_searchWatcher;
    QFutureWatcher<FetchOutcome> m_fetchWatcher;

    QPointer<QLineEdit> m_target;
    QPointer<QDoubleSpinBox> m_radius;
    QPointer<QComboBox> m_band;
    QPointer<QDoubleSpinBox> m_freqMin;
    QPointer<QDoubleSpinBox> m_freqMax;
    QPointer<QCheckBox> m_images;
    QPointer<QCheckBox> m_cubes;
    QPointer<QCheckBox> m_ariL;
    QPointer<QCheckBox> m_publicOnly;
    QPointer<QPushButton> m_searchButton;
    QPointer<QTableWidget> m_observations;
    QPointer<QTableWidget> m_productTable;
    QPointer<QLabel> m_status;
    QPointer<QLabel> m_preview;
    QPointer<QLabel> m_productNote;
    QPointer<QGroupBox> m_cutoutBox;
    QPointer<QDoubleSpinBox> m_cutRa;
    QPointer<QDoubleSpinBox> m_cutDec;
    QPointer<QDoubleSpinBox> m_cutRadius;
    QPointer<QDoubleSpinBox> m_cutFreqMin;
    QPointer<QDoubleSpinBox> m_cutFreqMax;
    QPointer<QPushButton> m_openButton;
};

#endif   // AlmaArchiveWindow_h
