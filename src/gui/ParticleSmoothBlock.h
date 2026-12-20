#ifndef PARTICLESMOOTHBLOCK_H
#define PARTICLESMOOTHBLOCK_H

// ParticleSmoothBlock.h
// The SPH-smoothed slice or cube of a gas table (issue #599): which quantity,
// where (a plane, the camera's, or a box), with which kernel and weighting, and
// the grid it makes shown before the run. The interpolation runs on the
// backend (/v1/tasks/particle_smooth_slice and _cube) as a task with progress
// and Cancel; the FITS it writes opens in the image window (a slice) or the
// cube window (a cube), through the same open path as any product, so it works
// on a Remote backend, where only the image or the grid travels.
//
// The parameters are a block of the Inspector's Parameters tab while the tool is
// on (issue #818), the layout of every other tool there; the result is not a
// window of its own but the product the main window opens. It was a dialog that
// followed AmrUniformDialog (plan, then run); the plan, the run and the camera
// reads are as they were.

#include "app/BackendClient.h"
#include "ToolParamBlock.h"
#include "app/ParticleSmooth.h"

#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class ToolRun;
class QPushButton;
class QSpinBox;
class QWidget;

class ParticleSmoothBlock : public ToolParamBlock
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
        /// Every numeric column, derived ones (temperature, entropy) included.
        QStringList fields;
        /// The three position columns the scene draws.
        QStringList positionFields;
        /// The unit the table states for its positions ("" when none).
        QString lengthUnit;
        /// The quantity to start with, when the table has it.
        QString preferredField;
        /// The columns, unit and dataset as the window has them now (they change when the scene's axes
        /// are remapped or a quantity is added): asked again before each grid check, so the
        /// block never grids on columns the window has left. Null: they stay as given.
        struct Columns
        {
            QStringList fields;
            QStringList positionFields;
            QString lengthUnit;
            /// The dataset and session the rows are on (a re-opened dataset has new ones).
            QString datasetId;
            QString sessionId;
        };
        std::function<std::optional<Columns>()> columns;
        /// The window that owns the progress sheet and the failure box (the block is a small
        /// widget in the Inspector, or a tool window of its own without one).
        QPointer<QWidget> dialogParent;
        /// The filters the window's rows were last queried with.
        std::vector<BackendTabularFilter> filters;
        /// The box around the rows drawn, the particle selected, and the camera
        /// of the view on screen (answered later, once the view has been asked).
        std::function<std::optional<visivo::smooth::Bounds>()> sceneBounds;
        std::function<std::optional<visivo::smooth::Vec3>()> pickedPoint;
        /// Where the SubFind group or subhalo selected in a catalogue window of
        /// the session is (the same lookup Selection Diagnostics uses).
        std::function<std::optional<visivo::smooth::Vec3>()> subfindTarget;
        std::function<void(std::function<void(const QJsonObject &, const QString &)>)> camera;
        /// Open on the velocity field product (Tools, Velocity Field…).
        bool startWithVelocity{ false };
    };

    explicit ParticleSmoothBlock(Source source, QWidget *parent = nullptr);
    ~ParticleSmoothBlock() override;

    /// The window applied other filters: the plan and the next run follow them.
    void setFilters(const std::vector<BackendTabularFilter> &filters);
    /// The tool is off or the window is closing: a run still out is given up, the block stops
    /// talking to anyone and deletes itself once control is back in the event loop (the
    /// switch may come from inside one of its own signals).
    void shutDown();

signals:
    /// The tool window (a block without an Inspector) was closed with its X.
    void windowClosed();
    /// The product was written on the backend: open it (an image for a slice,
    /// a cube for a cube).
    /// @p backendUrl and @p backendToken name the backend that ran the task (the
    /// particle window's, whatever Settings says by now): the file is there.
    void productReady(const QString &backendUrl, const QString &backendToken,
                      const QString &backendPath);
    /// The velocity field was written (issue #34): open it in the vector-field
    /// viewer, in @p boxMpc (0: grid units), on the backend that ran the task.
    void velocityFieldReady(const QString &backendUrl, const QString &backendToken,
                            const QString &backendPath, double boxMpc);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    visivo::smooth::Kind kind() const;
    /// Take the window's columns and unit as they are now (Source::columns).
    void syncColumns();
    QWidget *dialogParent() const;
    /// The request the form describes; nothing while it is incomplete.
    std::optional<visivo::smooth::Request> request() const;
    void updateRows();
    void schedulePlan();
    void refreshPlan();
    void onPlanFinished();
    /// The click: settles typed text, then runs, or waits for the grid.
    void run();
    /// The grid the click waited for has come back: start, without touching the form.
    void continueRun();
    void startRun(const visivo::smooth::Request &req);
    void onRunFinished();
    /// @p centreOnly: only move the centre to the focal point; otherwise take the
    /// whole plane (direction, up and window size) for a slice on the camera's plane.
    void readCamera(bool centreOnly);
    void fillCentre(int choice);
    void fillBox(int choice);
    void setStatus(const QString &text);
    /// The tool's name, as the Parameters tab and the failure box call it.
    QString toolTitle() const;
    void setBusy(bool busy);
    void showSelectionNote();

    Source m_source;
    /// The camera plane last read: a slice through it uses its normal and up.
    std::optional<visivo::smooth::CameraPlane> m_camera;
    /// Full camera reads in flight: valid until the plane mode changes. And the
    /// reads that write the centre and window: valid until those are edited.
    visivo::smooth::ReplyTicket m_cameraTicket;
    visivo::smooth::ReplyTicket m_inputTicket;
    bool m_planDirty{ false };
    /// The grid shown for the form as it is fits and the backend accepted it.
    bool m_planOk{ false };
    /// Make was clicked while the grid was a moment behind the form: the run
    /// waits for the grid of this form (and for camera reads asked before).
    visivo::smooth::RunGate m_gate;
    /// True while a camera reply that keeps the waiting run writes the form.
    bool m_keepRunPending{ false };
    bool m_running{ false };
    bool m_shutDown{ false };
    /// The product shown last, and each product's own weighting: a slice or
    /// cube (with its Divide by the kernel sum) and a velocity field (-1: not
    /// chosen yet). Switching product puts back the one it had.
    visivo::smooth::Kind m_lastKind{ visivo::smooth::Kind::Slice };
    int m_scalarWeighting{ int(visivo::smooth::Weighting::Volume) };
    bool m_scalarNormalise{ true };
    int m_velocityWeighting{ -1 };
    /// What the run under way makes: the form may change while it goes on.
    visivo::smooth::Kind m_runKind{ visivo::smooth::Kind::Slice };
    std::shared_ptr<visivo::BackendTaskControl> m_control;

    QFutureWatcher<visivo::smooth::Plan> m_planWatcher;
    QFutureWatcher<visivo::smooth::Result> m_runWatcher;
    ToolRun *m_run{ nullptr };   ///< the run its strip shows; a child of this block
    quint64 m_runId{ 0 };
    QTimer m_planTimer;

    QPointer<QComboBox> m_field;
    QPointer<QComboBox> m_product;
    QPointer<QComboBox> m_plane;
    QPointer<QPushButton> m_readCamera;
    QPointer<QComboBox> m_centreFrom;
    QPointer<QDoubleSpinBox> m_centre[3];
    QPointer<QDoubleSpinBox> m_width;
    QPointer<QDoubleSpinBox> m_height;
    QPointer<QSpinBox> m_pixels;
    QPointer<QComboBox> m_boxFrom;
    QPointer<QDoubleSpinBox> m_lo[3];
    QPointer<QDoubleSpinBox> m_hi[3];
    QPointer<QSpinBox> m_resolution;
    QPointer<QComboBox> m_reference;
    QPointer<QComboBox> m_kernel;
    QPointer<QDoubleSpinBox> m_kernelScale;
    QPointer<QComboBox> m_weighting;
    QPointer<QCheckBox> m_normalise;
    QPointer<QComboBox> m_period;
    QPointer<QDoubleSpinBox> m_periodLength;
    QPointer<QSpinBox> m_millions;
    QPointer<QLabel> m_note;
    QPointer<QLabel> m_planLabel;
    QPointer<QLabel> m_unitNote;
    QPointer<QPushButton> m_runButton;

    // The rows of the form each product shows alone.
    QList<QWidget *> m_sliceRows;
    QList<QWidget *> m_cubeRows;
    QList<QWidget *> m_velocityRows;
};

#endif   // PARTICLESMOOTHBLOCK_H
