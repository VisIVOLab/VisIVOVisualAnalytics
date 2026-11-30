#ifndef OBJECTPROPERTIESDIALOG_H
#define OBJECTPROPERTIESDIALOG_H

#include "app/BackendClient.h"
#include "app/DatasetUsers.h"
#include "app/ObjectProperties.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QFuture>
#include <QHash>
#include <QJsonObject>
#include <QPointer>

#include <QPoint>
#include <QShowEvent>

#include <functional>
#include <memory>
#include <optional>

namespace visivo {
struct BackendTaskControl;
}

class QAbstractItemModel;
class QCheckBox;
class QComboBox;
class QCustomPlot;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class MassFunctionsPanel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSortFilterProxyModel;
class QSpinBox;
class QTableView;
class QTabWidget;
class QTimer;

/// The properties of every object of a SubFind/FoF catalogue (issue #596): stellar,
/// gas and black-hole mass, SFR and counts, from the catalogue and its snapshot on
/// the backend, as a sortable table and a scatter plot of any two columns (the
/// stellar mass - black-hole mass relation preset, with the observed relations
/// over it). A row of the table and a point of the plot select the object in the
/// catalogue window, and the window's selection selects them. One run at a time, as
/// a backend task with progress and Cancel; only the table travels from a Remote
/// backend.
class ObjectPropertiesDialog : public QDialog
{
    Q_OBJECT
public:
    /// What the dialog is about: the open catalogue table and the snapshot it was made from.
    struct Source
    {
        QString backendUrl, backendToken, sessionId;
        QString catalogueDatasetId, catalogueName, cataloguePath;
        QString objectKind;   ///< "group" or "subhalo"
        /// A reference of the snapshot ("<file>::gadget-type=0"), from which the stars,
        /// the gas and the black holes are opened when no window of the session holds them.
        QString snapshotReference;
        QJsonObject snapshot;   ///< the backend's description of the snapshot
    };
    /// The dataset of particle @p type a window of this session holds open (empty: none).
    using SiblingSource = std::function<QString(int type)>;

    ObjectPropertiesDialog(const Source &source, SiblingSource openSibling, QWidget *parent = nullptr);
    ~ObjectPropertiesDialog() override;

    /// The object selected in the catalogue window (its row in the catalogue; -1: none): the
    /// table and the plot mark it, without asking the window to select it again.
    void setSelectedObject(qint64 catalogueRow);

protected:
    void showEvent(QShowEvent *event) override;

signals:
    /// The user picked an object in the table or on the plot: the catalogue window selects it
    /// and, with @p frame (a double-click on a row, a click on a point), frames it as a
    /// double-click in its own table does. A single click on a row only selects, so moving
    /// through the table with the keys does not move the view with every row.
    void objectActivated(qint64 catalogueRow, bool frame);

private:
    struct Job
    {
        visivo::objprops::Request request;
        /// The datasets of particle types the dialog already has, and the references of those it
        /// has not (opened by the run).
        QHash<int, QString> have, open;
        /// Not empty: the same request goes out with exports, and the file of this format is
        /// copied here; the table on show is not replaced.
        QString exportFormat, exportPath;
        quint64 generation{ 0 };
        /// Not the object table: the box's volume and the black holes' accretion rates, read
        /// from the particle table of type @p referenceType (and the black holes') for the
        /// Functions tab.
        bool functions{ false };
        int referenceType{ 5 };
    };
    struct Outcome
    {
        visivo::objprops::Result result;
        QHash<int, QString> opened;   ///< datasets the run opened on the backend, for the dialog to keep
        QStringList notes;            ///< a type that could not be opened, said beside the table
        bool exportOnly{ false };
        quint64 generation{ 0 };
        QString exportPath, exportError;
        bool functions{ false };
        visivo::massfn::Population population;
    };

    QWidget *buildDefinitions();
    QWidget *buildPlotTab();
    QWidget *buildTableTab();
    QWidget *buildDefinitionsTab();
    void updateControls();
    visivo::objprops::Request requestFromControls() const;
    std::optional<Job> buildJob(const QString &exportFormat = QString(),
                                const QString &exportPath = QString());
    /// Where the particle table of @p type is: this dialog's own, a window's, or to be opened.
    void resolveType(Job &job, int type);
    Job buildFunctionsJob();
    QWidget *buildFunctionsTab();
    void readFunctionInputs();
    /// The Save buttons follow the tab; the first look at the Functions tab reads what they need.
    void onTabChanged();
    bool onFunctionsTab() const;
    /// The object table's stellar masses and what the run left out, to the Functions tab.
    void feedFunctions();
    QCustomPlot *figurePlot(bool functions) const;
    void saveFunctions(const QString &format);
    void start(const Job &job);
    void finishRun();
    void cancel();
    void present(const Outcome &outcome);
    void showProgress();
    void adopt(const QHash<int, QString> &opened);
    void closeOpened();
    void closeIfLastUser(const std::optional<visivo::DatasetLease::Ref> &letGo);
    void setBusy(bool busy);

    void fillTable();
    /// @p keepRange: the same pair of columns is drawn again (a selection or a relation
    /// changed), so the zoom the user is at stays.
    void drawPlot(bool keepRange);
    void presetMbhMstar();
    void updateRelationChoices();
    void onTableRowChanged();
    void onPlotClicked(const QPoint &pos);
    void selectTableRowOfObject(qint64 catalogueRow);
    void applyFilter();
    visivo::objprops::RowFilter currentFilter() const;
    QString figureCaption() const;
    QString definitionsText() const;
    QString defaultName(const QString &suffix) const;
    void savePng();
    void savePdf();
    void saveTable(const QString &format);

    Source m_source;
    SiblingSource m_siblingSource;
    visivo::objprops::Facts m_facts;

    // Run state
    quint64 m_runId = 0;
    bool m_running = false;
    bool m_runningFunctions = false;   ///< the run under way reads the box, not the object table
    bool m_functionsRequested = false; ///< the Functions tab read the box once on its own
    std::shared_ptr<visivo::BackendTaskControl> m_control;
    QFuture<Outcome> m_future;
    QElapsedTimer m_elapsed;
    QPointer<QTimer> m_tick;
    /// The datasets of other particle types: the ones a run opened (to close with the dialog)
    /// and the ones borrowed from windows (held, so a window closing does not delete them).
    QHash<int, QString> m_opened;
    QHash<int, visivo::DatasetLease> m_borrowed;

    // The answer on show
    visivo::objprops::Result m_result;
    visivo::objprops::Request m_asked;          ///< what the answer on show was asked with
    visivo::objprops::Request m_pendingAsked;   ///< what the run under way is asked with
    bool m_hasResult = false;
    quint64 m_generation = 0;
    qint64 m_selectedObject = -1;
    int m_selectedRow = -1;   ///< the table row of m_selectedObject, -1: not in the table
    bool m_syncing = false;
    bool m_placed = false;   ///< opened inside its screen once (showEvent)
    /// The points on the plot, for the click.
    visivo::objprops::Points m_points;
    QString m_drawnX, m_drawnY;
    QStringList m_runNotes;

    // Controls
    QPointer<QComboBox> m_membership, m_apertureUnit, m_centre, m_bhRule;
    QPointer<QDoubleSpinBox> m_aperture, m_halfMassSearch, m_centreSearch;
    QPointer<QCheckBox> m_centralsOnly;
    QPointer<QLineEdit> m_minMass;
    QPointer<QSpinBox> m_minStars, m_mostMassive;
    QPointer<QLabel> m_centreWhy, m_membershipWhy;
    QPointer<QPushButton> m_run, m_cancel;
    QPointer<QProgressBar> m_progress;
    QPointer<QLabel> m_summary;
    QPointer<QPushButton> m_savePng, m_savePdf, m_saveCsv, m_saveFits;

    QPointer<QTabWidget> m_tabs;
    QPointer<MassFunctionsPanel> m_functions;
    QPointer<QComboBox> m_xColumn, m_yColumn;
    QPointer<QCheckBox> m_logX, m_logY;
    QPointer<QCheckBox> m_relationBox[2];
    QPointer<QLabel> m_relationNote, m_plotNote;
    QPointer<QCustomPlot> m_plot;
    QPointer<QTableView> m_table;
    QPointer<QSortFilterProxyModel> m_proxy;
    QPointer<QAbstractItemModel> m_model;
    QPointer<QComboBox> m_filterColumn;
    QPointer<QLineEdit> m_filterMin, m_filterMax;
    QPointer<QLabel> m_filterCount;
    QPointer<QPlainTextEdit> m_definitions;
    QPoint m_pressAt;
};

#endif
