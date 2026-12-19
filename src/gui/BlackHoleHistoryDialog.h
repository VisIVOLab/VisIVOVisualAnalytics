#ifndef BLACKHOLEHISTORYDIALOG_H
#define BLACKHOLEHISTORYDIALOG_H

// BlackHoleHistoryDialog.h
// The history of the black holes of a Gadget run, from the `blackhole_details`
// logs the run writes (issue #708): the list of black holes the logs hold, and
// for the ones chosen their mass, accretion rate and Eddington ratio against
// redshift, cosmic time or scale factor, with the mergers (inferred from the
// logs, and said so) marked.
//
// Opened from a log file or folder (File > Open) and from a black-hole table of
// a snapshot (Tools > Black Holes), which asks for the black hole by its ID. The
// logs stay on the backend's machine: reading, indexing and the units are the
// backend's (app/bh_details.py); this shows what came back, with the same
// QCustomPlot the other analysis plots use.

#include "app/BackendClient.h"
#include "app/BackendTaskFollow.h"
#include "app/BlackHoleHistory.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QFuture>
#include <QPointer>
#include <QVector>

#include <array>
#include <memory>

class QCustomPlot;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTableWidget;
class QTimer;

class BlackHoleHistoryDialog : public QDialog
{
    Q_OBJECT

public:
    struct Source
    {
        QString backendUrl;
        QString backendToken;
        QString sessionId;
        /// The `blackhole_details` folder (or one file) on the backend's machine; empty: the
        /// one remembered for the snapshot, or found beside it.
        QString logs;
        /// The single log file the user picked when @c logs is its folder (File > Open on
        /// `blackhole_details_0.txt`): the window says that the whole folder is read.
        QString openedFrom;
        /// A snapshot of the same run, which gives h and the cosmology (empty: none known).
        QString snapshot;
    };

    /// @p initialIds are drawn as soon as the logs are read (the black hole picked in a 3-D
    /// view, the central one of a SubFind object).
    BlackHoleHistoryDialog(const Source &source, const QVector<qint64> &initialIds,
                           QWidget *parent = nullptr);
    ~BlackHoleHistoryDialog() override;

    /// Escape or Enter in a tab of the Results row must not close the tab (its X does).
    void done(int result) override;

    /// Draw @p id as well: a pick made in a 3-D view of the same run reaches this window.
    void showBlackHole(qint64 id);
    const Source &source() const { return m_source; }

    /// The logs folder remembered for the run a snapshot belongs to (QSettings).
    static QString rememberedLogs(const QString &snapshot);
    static void rememberLogs(const QString &snapshot, const QString &logs);

private:
    void buildUi();
    void readLogs();
    void cancelRead();
    void chooseLogs();
    void showListing(const visivo::bhhistory::Listing &listing);
    void queueSeries();
    void fetchSeries();
    void showSeries(const visivo::bhhistory::SeriesResult &result);
    void showHistoryProgress(bool loading, int count);
    void draw();
    void selectIds(const QVector<qint64> &ids);
    QVector<qint64> selectedIds() const;
    visivo::bhhistory::Request request() const;
    void setBusy(bool busy);
    void showProgress();
    void savePng();
    void saveCsv();
    QString defaultName(const QString &suffix) const;

    Source m_source;
    QVector<qint64> m_wanted;   ///< to draw once the list is there / to keep selected

    QLineEdit *m_logs{ nullptr };
    QPushButton *m_browse{ nullptr };
    QPushButton *m_read{ nullptr };
    QPushButton *m_cancel{ nullptr };
    QProgressBar *m_progress{ nullptr };
    QLabel *m_status{ nullptr };
    QLabel *m_scope{ nullptr };   ///< which logs are read when opened from one of their files
    QLineEdit *m_goTo{ nullptr };
    QTableWidget *m_table{ nullptr };
    QComboBox *m_xAxis{ nullptr };
    std::array<QCustomPlot *, 3> m_plots{};
    QLabel *m_mergers{ nullptr };
    QPushButton *m_savePng{ nullptr };
    QPushButton *m_saveCsv{ nullptr };
    QTimer *m_tick{ nullptr };
    QTimer *m_debounce{ nullptr };

    visivo::bhhistory::Listing m_listing;
    visivo::bhhistory::SeriesResult m_series;
    bool m_hasListing{ false };
    bool m_running{ false };
    quint64 m_runId{ 0 };
    quint64 m_seriesId{ 0 };
    bool m_historyLoading{ false };   // the status line says a history is on its way
    QElapsedTimer m_elapsed;
    std::shared_ptr<visivo::BackendTaskControl> m_control;
    QFuture<visivo::bhhistory::Listing> m_future;
    bool m_syncingRange{ false };
    bool m_askedForLogs{ false };
};

#endif   // BLACKHOLEHISTORYDIALOG_H
