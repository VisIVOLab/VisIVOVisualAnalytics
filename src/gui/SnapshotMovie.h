#pragma once

// A movie over the outputs of a simulation (issue #395): one backend-rendered
// ray-traced frame (or a few) per snapshot of a run, the camera following an
// object that is tracked from output to output, each frame stamped with the
// redshift of its snapshot and a scale bar in physical kpc.
//
// It is a MovieExporter job, so the viewer is never held up: a frame is asked
// for in its own turn of the event loop, and the answer comes later. What a
// frame takes happens on worker threads: the output is opened on the backend, the
// render task is created, followed and read, and the output is closed when the
// movie goes to the next one. The pure rules are elsewhere (SnapshotMoviePlan.h
// the schedule, ObjectTrack.h the tracking, CameraPath.h the motion,
// FrameStamp.h the stamp); this class applies them to the backend.
//
// Before the first frame the tracked object is found in every output of the
// movie (the group catalogues when the run has them, the particles' density
// peak otherwise), walking out from the output it was picked in, so the camera of
// every frame is known.

#include "CameraPath.h"
#include "MovieExporter.h"
#include "ObjectTrack.h"
#include "FrameStamp.h"
#include "SnapshotMoviePlan.h"
#include "app/TaskQuitDrain.h"

#include <QFutureWatcher>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace visivo {

struct BackendTaskControl;
class RenderTaskHandle;

/// What the window tells a movie about the simulation its view shows. Read on
/// the GUI thread when the movie is asked for; the movie keeps a copy.
struct SimulationContext
{
    bool valid = false;
    // The output on screen.
    double redshift = std::numeric_limits<double>::quiet_NaN();
    double time = std::numeric_limits<double>::quiet_NaN();
    /// Physical kpc of one position unit in that output; 0: not declared.
    double kpcPerUnit = 0.0;
    /// The periodic box's side in position units; 0: none.
    double box = 0.0;
    /// Where the snapshots' coordinates start along each axis: 0, or -box/2 for a
    /// box kept centred on the origin (positions wrap into [origin, origin + box)).
    double boxOrigin = 0.0;
    // The run: its outputs, as the window's snapshot timeline holds them.
    QStringList paths;
    QVector<int> numbers;
    QVector<bool> openable;   ///< empty: every output can be opened
    int index = -1;           ///< the output on screen
    // The object to follow: the SubFind object picked in the session, or none.
    std::optional<track::Object> object;
    QString objectLabel;
    /// The output the object was picked in (an index into the series).
    int objectIndex = -1;
    /// The dataset of the catalogue the object was picked in: its other
    /// outputs are found from it (the same series, by the output's number).
    QString catalogueDatasetId;
};

class SnapshotMovie : public QObject
{
    Q_OBJECT

public:
    struct Spec
    {
        QString backendUrl;
        QString token;
        QString sessionId;
        /// /v1/tasks/particle_render
        QString taskPath = QStringLiteral("/v1/tasks/particle_render");
        /// The render request without the dataset, cameras, size and tone.
        QJsonObject request;
        /// The tone fields over an exposure base (0: the backend's automatic one).
        /// Called on the GUI thread.
        std::function<QJsonObject(double)> tone;
        SimulationContext context;
        simmovie::Schedule schedule;
        QSize size{ 1920, 1080 };
        /// The camera the movie starts from (the view's), and how it moves.
        framing::Camera startCamera;
        campath::Motion motion;
        /// The camera keeps its place relative to the object, which is tracked.
        bool follow = false;
        /// Draws what a frame is read by onto it: the view's box and colour bar
        /// and the stamp (RaytraceOverlay). @c camera is the frame's, @c date the
        /// text dating its output (stamp::dateText) and @c kpcPerUnit the physical
        /// kpc of a position unit in that output, for the scale bar. Called on the
        /// GUI thread; absent: frames as the backend rendered them.
        std::function<void(QImage &frame, const QJsonObject &camera, const QString &date,
                           double kpcPerUnit)>
                annotate;
    };

    explicit SnapshotMovie(Spec spec, QObject *parent = nullptr);
    ~SnapshotMovie() override;

    /// The movie as a MovieExporter job writing to @p output at @p fps. The job
    /// calls back into this object: keep it alive until the exporter has finished.
    MovieExporter::Job job(const QString &output, int fps);

    /// Stops what is going on at the backend (the exporter's cancel calls it
    /// through the job's end).
    void abort();

    /// The movie has ended and nobody holds it: it stops what is going on and
    /// deletes itself as soon as its workers have returned (not at once, so the
    /// GUI never waits for a request in flight). Do not use it after this.
    void retire();

    /// What was followed and how, once the movie has ended ("Followed ...");
    /// empty when nothing was.
    QString summary() const;

signals:
    /// A line for the status bar.
    void note(const QString &text);

private:
    struct Opened
    {
        int output = -1;
        QString datasetId;
        double redshift = std::numeric_limits<double>::quiet_NaN();
        double time = std::numeric_limits<double>::quiet_NaN();
        double kpcPerUnit = 0.0;
    };
    struct FrameResult
    {
        QImage image;
        QString error;
        Opened opened;
        double exposure = 0.0;
        bool aborted = false;
    };
    struct TrackResult
    {
        QMap<int, track::Step> steps;
        bool aborted = false;
    };

    void frame(int index, MovieExporter::FrameDone done);
    void startTracking(std::function<void()> then);
    void renderFrame(int index, MovieExporter::FrameDone done);
    void finish();
    framing::Camera cameraOf(int index) const;
    QJsonObject frameRequest(double exposure) const;
    void say(const QString &text);
    void settled();

    Spec m_spec;
    QList<framing::Camera> m_cameras;      ///< the motion's, before the object is followed
    QMap<int, track::Step> m_steps;        ///< per output: where the object is
    bool m_trackDone = false;
    quint64 m_generation = 0;              ///< a reply of an earlier run is dropped
    Opened m_opened;                       ///< the output held open on the backend
    double m_exposure = 0.0;               ///< the first frame's grade, kept
    std::shared_ptr<std::atomic_bool> m_abort;
    std::shared_ptr<RenderTaskHandle> m_task;
    TaskQuitDrain::Registration m_quitRegistration;
    std::mutex m_controlMutex;
    BackendTaskControl *m_control = nullptr;   ///< the search being followed, under the mutex
    QFutureWatcher<FrameResult> *m_frameWatcher = nullptr;
    QFutureWatcher<TrackResult> *m_trackWatcher = nullptr;
    QString m_summary;
    bool m_retiring = false;

    friend struct SnapshotMovieWorker;
};

} // namespace visivo
