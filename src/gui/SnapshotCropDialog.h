#ifndef SNAPSHOTCROPDIALOG_H
#define SNAPSHOTCROPDIALOG_H

// SnapshotCropDialog.h
// Copy Region to This Computer (issue #601): the particles of a box or sphere
// region of a Gadget snapshot, or of the SubFind object in focus, cut out on
// the backend next to the simulation, brought here as a Gadget HDF5 file with
// the units of the original, and opened. The dialog asks for the plan first
// (what the copy would hold, and its size against a limit), then runs the crop
// as a cancellable backend task (/v1/tasks/snapshot_crop) and downloads the
// file it wrote. The selection and the file are the backend's
// (app/snapshot_crop.py); the words and the request are app/SnapshotCrop.h.

#include "app/BackendClient.h"
#include "app/SnapshotCrop.h"

#include <QDialog>
#include <QFutureWatcher>
#include <QPointer>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class ToolRun;
class QPushButton;
class QRadioButton;

class SnapshotCropDialog : public QDialog
{
    Q_OBJECT

public:
    /// What the particle window gives the dialog.
    struct Source
    {
        QString backendUrl;
        QString backendToken;
        QString sessionId;
        QString datasetId;
        /// How the snapshot is named in the window ("snap_010.0 · gas").
        QString snapshotName;
        /// The filters the window's rows were last queried with: the box and
        /// sphere regions among them are the region to copy.
        std::vector<BackendTabularFilter> filters;
        /// The SubFind object selected in a window of the session, asked each
        /// time it is needed.
        std::function<std::optional<visivo::crop::Object>()> objectInFocus;
    };

    explicit SnapshotCropDialog(Source source, QWidget *parent = nullptr);
    ~SnapshotCropDialog() override;

    /// The window applied other filters: the plan follows the region as it is now.
    void setFilters(const std::vector<BackendTabularFilter> &filters);

signals:
    /// The copy is on this computer at @p localPath; @p open: the user wants
    /// it opened (with this computer's backend, whatever this window runs on).
    void copyReady(const QString &localPath, bool open);

private:
    /// What a worker brings back: the plan or the written file's fate.
    struct Outcome
    {
        visivo::crop::Result result;
        QString localPath;       ///< the copy, when the download finished
        QString downloadError;   ///< why the file was not brought here
        bool cancelled{ false };
    };

    visivo::crop::Source source() const;
    int spatialFilterCount() const;
    std::vector<BackendTabularFilter> regionFilters() const;
    /// The request the form describes; @p planOnly: count only.
    visivo::crop::Request request(bool planOnly) const;
    void refreshSources();
    void sourceChanged();
    void runPlan();
    void onPlanFinished();
    void fillLists(const visivo::crop::Plan &plan);
    void copy();
    void onCopyFinished();
    void markPlanStale();
    bool nothingTicked() const;
    void setBusy(bool busy);
    void setStatus(const QString &text);

    Source m_source;
    QString m_folder;   ///< where the copy goes: asked when the copy starts
    /// The ticks of the lists are the first plan's: a plan with ticks removed
    /// does not rebuild them.
    bool m_listsFilled{ false };
    bool m_running{ false };
    /// The plan as last shown, without the out-of-date note.
    QString m_planText;
    bool m_copying{ false };
    std::shared_ptr<visivo::BackendTaskControl> m_control;
    QFutureWatcher<Outcome> m_watcher;
    ToolRun *m_run{ nullptr };   ///< the plan or the copy in flight, shown in the dialog
    quint64 m_runId{ 0 };

    QPointer<QLabel> m_intro;
    QPointer<QRadioButton> m_region;
    QPointer<QRadioButton> m_object;
    QPointer<QLabel> m_sourceNote;
    QPointer<QListWidget> m_types;
    QPointer<QListWidget> m_blocks;
    QPointer<QDoubleSpinBox> m_limit;
    QPointer<QLabel> m_planLabel;
    QPointer<QLabel> m_statusLabel;
    QPointer<QCheckBox> m_openAfter;
    QPointer<QPushButton> m_update;
    QPointer<QPushButton> m_copyButton;
};

#endif   // SNAPSHOTCROPDIALOG_H
