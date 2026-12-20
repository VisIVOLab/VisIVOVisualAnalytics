#ifndef LteParamBlock_h
#define LteParamBlock_h

// LteParamBlock.h
// The parameters of the LTE analysis of CO isotopologues (issue #416), as a
// block of the right Inspector (issue #685): ¹³CO and C¹⁸O, optionally ¹²CO, as
// cubes or integrated maps open in the session, the velocity window, the
// main-beam efficiencies, abundances and distance, and the regions, with Run at
// the bottom. Run sends POST /v1/products/lte_co on a pooled thread; the answer
// comes out as runFinished(), which the host shows in a LteResultView.
//
// The host (a cube window or an image window) hands over its
// backend, its dataset, its regions and the spectral range it shows. The block
// stays alive while its tool is off, so a run that ends after the tool was
// switched off still has somewhere to report to.

#include "LteResultView.h"
#include "ToolParamBlock.h"

#include <QJsonObject>
#include <QPointer>
#include <QTimer>
#include <QVector>

#include <optional>

namespace visivo::regions {
class RegionList;
}

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class ToolRun;

class LteParamBlock : public ToolParamBlock
{
    Q_OBJECT
public:
    struct RegionChoice
    {
        QString name;
        QJsonObject canonical;   ///< 0-based pixels of the host's dataset
    };

    struct Context
    {
        QString backendUrl;
        QString backendToken;
        QString sessionId;
        QString hostDatasetId;
        double hostRestFreqHz{ 0.0 };
        std::optional<double> vMinKms;
        std::optional<double> vMaxKms;
        QString windowSource;   ///< what the window was taken from, said under it
        QVector<RegionChoice> regions;
    };

    explicit LteParamBlock(const Context &context, QWidget *parent = nullptr);
    ~LteParamBlock() override;

    /// The area regions of a host's list, as the block offers them (named, in
    /// the dataset's 0-based pixels): the one reading both viewers share.
    static QVector<RegionChoice> areaRegionChoices(const visivo::regions::RegionList &regions);

    /// The host's regions and spectral range as they are now, for a block shown
    /// again: a region drawn since is offered, a deleted one is gone. A window
    /// the user typed is kept. Ignored while a run is in flight.
    void refreshHostContext(const Context &context);
    bool isBusy() const { return m_busy; }

signals:
    /// A run answered.
    void runFinished(const LteRun &run);
    /// The run ended, with an answer or not: the host may free the block.
    void runEnded();

private:
    friend class TestToolParamLayout;   // fills the dataset boxes without a backend

    struct DatasetChoice
    {
        QString id;
        QString kind;
        QString path;
        QString label;
        int etaFromHeader{ -1 };   ///< 1 yes, 0 no (η_mb must be typed), -1 not known
    };

    void listDatasets();
    void fillDatasetCombos(const QVector<DatasetChoice> &datasets);
    void refreshRegionsEnabled();
    void run();
    void showFailure(const QString &error);
    void markEtaRequired(const QStringList &species);
    void setBusy(bool busy);
    DatasetChoice chosen(QComboBox *combo) const;

    Context m_ctx;
    QVector<DatasetChoice> m_datasets;
    int m_leftOutContinuum{ 0 };   ///< continuum maps the last listing left out
    int m_datasetNotices{ 0 };     ///< SessionDatasetEvents subscription (#885)
    QTimer m_relist;               ///< one listing for a burst of opens and closes

    QPointer<QComboBox> m_transition;
    QPointer<QComboBox> m_ds13;
    QPointer<QComboBox> m_ds18;
    QPointer<QComboBox> m_ds12;
    QPointer<QLabel> m_datasetNote;
    QPointer<QLineEdit> m_vMin;
    QPointer<QLineEdit> m_vMax;
    QPointer<QLabel> m_windowNote;
    QPointer<QLineEdit> m_eta13;
    QPointer<QLineEdit> m_eta18;
    QPointer<QLineEdit> m_eta12;
    QPointer<QLabel> m_etaNote;
    QPointer<QLineEdit> m_distance;
    QPointer<QLineEdit> m_rGc;
    QPointer<QLineEdit> m_xRatio;
    QPointer<QComboBox> m_gradient;
    QPointer<QComboBox> m_h2From;
    QPointer<QLineEdit> m_x12co;
    QPointer<QLineEdit> m_tEx;
    QPointer<QDoubleSpinBox> m_snr;
    QPointer<QListWidget> m_regionList;
    QPointer<QLabel> m_regionNote;

    bool m_busy{ false };
    int m_requestId{ 0 };
    ToolRun *m_run{ nullptr };   ///< the run its strip shows; a child of this block
};

#endif   // LteParamBlock_h
