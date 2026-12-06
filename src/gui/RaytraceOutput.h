#ifndef RAYTRACEOUTPUT_H
#define RAYTRACEOUTPUT_H

// The pictures of a ray-traced view (issues #101, #106, #395): a still or a movie
// of it (an orbit, a camera path, a fly to an object, a run's outputs with the
// object followed, SimulationMovieDialog), rendered by the backend (/v1/tasks/particle_render, or
// /v1/tasks/volume_render for a cube) at up to 8K, graded
// again without rendering it again, saved as PNG, as the light before the tone
// curve (FITS), or encoded as an MP4. The box and colour bar shown over the
// view are drawn onto them. Lives in the point viewer's Ray-traced card.

#include "CameraPath.h"
#include "RaytraceOverlay.h"
#include "SimulationMovieDialog.h"
#include "app/TaskQuitDrain.h"

#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QSize>
#include <QWidget>

#include <functional>
#include <memory>

class QComboBox;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressBar;
class QPushButton;
class QTemporaryDir;
class QTimer;

namespace visivo {
class MovieEncoder;
class MovieExporter;
class RenderTaskHandle;
class SnapshotMovie;
}

class RaytraceOutput : public QWidget
{
    Q_OBJECT

public:
    struct Source
    {
        QString backendUrl;
        QString token;
        QString sessionId;
        /// The render request without cameras, size and tone: the view's
        /// state and the settings.
        std::function<QJsonObject()> request;
        /// The tone fields over an exposure base (0: the backend's automatic one).
        std::function<QJsonObject(double)> tone;
        /// The view's camera now.
        std::function<QJsonObject()> camera;
        /// The view's automatic exposure (a movie without a still takes it).
        std::function<double()> viewExposure;
        /// The box and colour bar over the view.
        std::function<visivo::RaytraceOverlay()> overlay;
        /// The view's shape, for the "this view" size.
        std::function<QSize()> viewSize;
        /// The quantities the object's maps are made of (#393), in order, and what they
        /// are of; empty when the view is not a projected map. Both optional.
        std::function<QStringList()> mapColumns;
        std::function<QString()> mapLabel;
        /// How the object was framed (box and centre), for the figure and the FITS headers.
        std::function<QString()> mapFraming;
        /// The task a render is: particles, or a cube (issue #106). Its
        /// frames, tone and light are served at /v1/particle_render/{id}/….
        QString taskPath = QStringLiteral("/v1/tasks/particle_render");
        /// The simulation the view shows (issue #395): the date and scale of the
        /// output on screen, the run's other outputs, the object picked. Absent
        /// for a cube: its movies are the orbit alone.
        std::function<visivo::SimulationContext()> simulation;
        /// Open on the size "The view's shape": a still then fills the view's box when it is
        /// shown (a pane of a grid keeps its picture area, #738); the 1080p default is 16:9,
        /// letterboxed in a narrow pane.
        bool stillInViewShape = false;
        /// What the render is called in the messages ("Components": the
        /// several-components picture, #394). Without ``tone`` a still is not
        /// graded again.
        QString label = QStringLiteral("Ray-traced");
    };

    explicit RaytraceOutput(Source source, QWidget *parent = nullptr);
    ~RaytraceOutput() override;

    /// The tone changed: a still on show is graded again.
    void toneChanged();
    /// The view was turned: the still on show is put away.
    void stillDismissed();
    bool showingStill() const { return m_showingStill; }
    /// Save the picture as a PNG: the still on show, or one rendered first (the
    /// file dialog opens when it arrives).
    void saveStill();

signals:
    /// A still (graded, with its overlay) to show in place of the view.
    void showStill(const QImage &image);
    /// A line for the status bar.
    void message(const QString &text);

private:
    enum class Stage { Idle, Rendering, Downloading, Encoding };

    QSize imageSize() const;
    void renderStill();
    void renderMovie();
    /// A movie with one render task per output of the run, through the exporter.
    void startRun(const visivo::MovieChoice &choice, const visivo::framing::Camera &camera,
                  const visivo::SimulationContext &context, const QString &target);
    void addKeyframe();
    void updateKeyframeButton();
    void submit(const QList<QJsonObject> &cameras, bool movie);
    /// Create the task at @p path from @p req and follow it (poll, then finished()).
    void startTask(const QString &path, const QJsonObject &req, const QString &stageText);
    void poll();
    void finished(const QJsonObject &result);
    void regrade();
    void fetchFrame(int index);
    void encode();
    void saveImage();
    void saveLight();
    /// "Save Maps": the group's maps as FITS and one figure, from one backend task (#393).
    void saveMaps();
    void fetchMaps(const QJsonObject &result);
    void cancel();
    void forgetTask();
    void setStage(Stage stage, const QString &message = QString());
    /// A render or save that failed: back to idle, the status line, and the
    /// reason in a box in front (@p headline what failed, @p detail the backend's words).
    void fail(const QString &headline, const QString &detail);
    /// ``png`` with the box and colour bar of ``camera``'s view drawn on it.
    QImage annotated(const QByteArray &png, const QJsonObject &camera) const;
    QNetworkReply *send(const QString &verb, const QString &path, const QByteArray &body = {});

    Source m_source;
    QNetworkAccessManager *m_nam{ nullptr };
    QTimer *m_pollTimer{ nullptr };
    QTimer *m_regradeTimer{ nullptr };
    Stage m_stage{ Stage::Idle };

    /// The task held, shared with the worker creating it and the quit drain,
    /// which cancels it (#149); registered with the drain for this widget's life.
    std::shared_ptr<visivo::RenderTaskHandle> m_task;
    visivo::TaskQuitDrain::Registration m_quitRegistration;
    QString m_taskId;               ///< m_task's, once its create has answered
    quint64 m_generation{ 0 };      ///< the task's: a reply of an earlier one is dropped
    quint64 m_taskGeneration{ 0 };  ///< m_task's, for the create under way
    bool m_taskIsMovie{ false };
    bool m_taskIsMaps{ false };     ///< the task is the object's maps (saved, not shown)
    QString m_mapsBase;             ///< where they are saved: the figure's path without its suffix
    double m_autoExposure{ 0.0 };   ///< the still's automatic exposure, 0 before one
    QList<QJsonObject> m_cameras;   ///< of the frames rendered
    visivo::RaytraceOverlay m_overlay;   ///< as shown when the render was asked for
    QImage m_still;                 ///< the still as graded and annotated now
    bool m_showingStill{ false };
    bool m_saveWhenReady{ false };  ///< saveStill() waits for the still being rendered
    int m_frames{ 0 };
    int m_fps{ 30 };
    QString m_moviePath;
    QTemporaryDir *m_frameDir{ nullptr };
    QPointer<QNetworkReply> m_regradeReply;
    visivo::MovieEncoder *m_encoder{ nullptr };
    visivo::MovieExporter *m_exporter{ nullptr };   ///< the run's movie
    std::unique_ptr<visivo::SnapshotMovie> m_run;
    visivo::campath::CameraPath m_path;     ///< the keyframes added from the view
    visivo::MovieChoice m_lastChoice;       ///< what the movie dialog showed last
    visivo::stamp::FrameStamp m_stamp;      ///< of the render being asked for
    QSize m_customSize{ 1920, 1080 };   ///< the "Custom…" entry's
    int m_lastResolution{ 0 };          ///< the entry chosen before the one being asked

    QComboBox *m_resolution{ nullptr };
    QPushButton *m_stillButton{ nullptr };
    QPushButton *m_movieButton{ nullptr };
    QPushButton *m_keyframeButton{ nullptr };
    QPushButton *m_saveImageButton{ nullptr };
    QPushButton *m_saveLightButton{ nullptr };
    QPushButton *m_saveMapsButton{ nullptr };
    QPushButton *m_cancelButton{ nullptr };
    QProgressBar *m_progress{ nullptr };
};

#endif // RAYTRACEOUTPUT_H
