#ifndef RUNLOGPLOTDIALOG_H
#define RUNLOGPLOTDIALOG_H

// RunLogPlotDialog.h
// The plain-text run logs of a Gadget simulation (star formation, black holes), plotted
// column against column and followed while the run goes (issue #595). One window holds
// several logs (several runs, or several logs of one run) and draws chosen columns of
// them on one plot: line or points, linear or logarithmic axes, redshift or cosmic time
// as the abscissa for a cosmological run.
//
// The logs stay on the backend's machine (a Remote backend on the cluster reads them
// next to the run): reading, naming the columns and the units are the backend's
// (app/run_log.py); this asks for the lines after the offset it has read up to, so a
// followed log costs a few bytes a tick, and draws with the shared XyPlotWidget.
//
// Opened from Tools > Run Log Plots and by File > Open on a log file the backend
// recognises (sfr.txt, blackholes.txt).

#include "app/RunLog.h"

#include <QDialog>
#include <QPointer>
#include <QVector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSpinBox;
class QTimer;
class XyPlotWidget;

class RunLogPlotDialog : public QDialog
{
    Q_OBJECT

public:
    struct Source
    {
        QString backendUrl;
        QString backendToken;
        QString sessionId;
    };

    explicit RunLogPlotDialog(const Source &source, QWidget *parent = nullptr);
    ~RunLogPlotDialog() override;

    /// The window of this backend, opened or brought forward, with @p path (when not empty)
    /// added to its logs.
    static RunLogPlotDialog *showFor(QWidget *parent, const Source &source,
                                     const QString &path = QString());

    /// Add the log at @p path (on the backend's machine) and plot it.
    void addLog(const QString &path);

private:
    void buildUi();
    void chooseLogs();
    void chooseParameterFile();
    void removeSelected();
    void nameColumns();
    void refreshChoices();
    void applyPlan(int index);
    void scheduleRedraw(bool rescale);
    void redraw();
    void updateList();
    void reloadAll();
    void followChanged();
    void followTick();
    void fetch(quint64 id);
    void onAnswer(quint64 id, qint64 askedOffset, const visivo::runlog::Answer &answer);
    visivo::runlog::Request requestFor(const visivo::runlog::Log &log) const;
    QVector<const visivo::runlog::Log *> drawnLogs() const;
    visivo::runlog::Log *find(quint64 id);
    QStringList checkedColumns() const;
    QString defaultName(const QString &suffix) const;
    void savePng();
    void savePdf();
    void saveCsv();

    Source m_source;
    QVector<visivo::runlog::Log> m_logs;
    quint64 m_nextId{ 0 };
    quint64 m_generation{ 0 };   ///< bumped when everything is read again: older answers are void
    QString m_signature;         ///< the columns the choices were built for
    QVector<visivo::runlog::Plan> m_plans;   ///< the plots on offer, behind "Custom" in the combo
    bool m_rescaleNext{ true };
    bool m_changing{ false };   ///< the choices are being rebuilt: their signals are not the user's

    QListWidget *m_list{ nullptr };
    QPushButton *m_remove{ nullptr };
    QPushButton *m_name{ nullptr };
    QLineEdit *m_parameters{ nullptr };
    QComboBox *m_timeKind{ nullptr };
    QComboBox *m_units{ nullptr };
    QGroupBox *m_cosmology{ nullptr };
    QDoubleSpinBox *m_omega0{ nullptr };
    QDoubleSpinBox *m_omegaLambda{ nullptr };
    QDoubleSpinBox *m_hubble{ nullptr };
    QCheckBox *m_follow{ nullptr };
    QSpinBox *m_interval{ nullptr };
    QComboBox *m_plan{ nullptr };
    QComboBox *m_x{ nullptr };
    QListWidget *m_ys{ nullptr };
    QCheckBox *m_logX{ nullptr };
    QCheckBox *m_logY{ nullptr };
    QCheckBox *m_autoscale{ nullptr };
    QComboBox *m_style{ nullptr };
    XyPlotWidget *m_plot{ nullptr };
    QLabel *m_status{ nullptr };
    QPushButton *m_savePng{ nullptr };
    QPushButton *m_savePdf{ nullptr };
    QPushButton *m_saveCsv{ nullptr };
    QTimer *m_followTimer{ nullptr };
    QTimer *m_redrawTimer{ nullptr };
    QTimer *m_reloadTimer{ nullptr };
};

#endif   // RUNLOGPLOTDIALOG_H
