#ifndef RAYTRACEVIEWPORT_H
#define RAYTRACEVIEWPORT_H

// A ray-traced view on this machine's GPU (issue #101), for the point viewer's
// "Ray-traced" shape and the cube viewer's "Ray-traced" style (issue #106):
// what the backend prepared (particles, /v1/particle_render/particles, or a
// cube's grid, /v1/volume_render/grid), fetched again only when what shapes it
// changes, drawn by ParticleGLView, turned with the mouse as the 3-D views are
// (drag: turn; Shift-drag or right button: move; wheel: zoom).

#include "CameraFraming.h"
#include "ParticleGLView.h"
#include "ParticleLightReport.h"
#include "RaytraceLoadingState.h"
#include "app/BackendTaskFollow.h"

#include <QImage>
#include <QJsonObject>
#include <QPoint>
#include <QPointer>
#include <QWidget>

#include <array>
#include <functional>
#include <utility>
#include <vector>

class QLabel;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressBar;
class QPushButton;
class QResizeEvent;
class QStackedLayout;
class QTimer;
class RequestProgressWatch;

class RaytraceViewport : public QWidget
{
    Q_OBJECT

public:
    struct Source
    {
        QString backendUrl;
        QString token;
        QString sessionId;
        /// The render request without cameras (the view's state and the
        /// settings): what the particles are prepared from.
        std::function<QJsonObject()> request;
        /// The GPU tone of the settings.
        std::function<ParticleGLView::Tone()> tone;
        /// The tone fields over an exposure base, for the backend's frames
        /// when this machine has no GPU view.
        std::function<QJsonObject(double)> toneJson;
        /// A cube's grid instead of particles.
        bool grid = false;
        /// What the GPU view is drawn from, and the backend's frame without
        /// one (empty: none, the view says so).
        QString dataPath = QStringLiteral("/v1/particle_render/particles");
        QString previewPath = QStringLiteral("/v1/particle_render/preview");
        /// What in a request shapes the data: a new key, a new fetch.
        std::function<QString(const QJsonObject &)> key;
        /// A column that tells particle types apart (empty: none): where the
        /// view offers to show the gas only when stars swamp the light.
        QString typeColumn;
        /// False: the backend draws every frame and no GPU view is made (the
        /// components view, issue #394, whose layers are composed there).
        bool gpu = true;
        /// For such a view: the request of a frame, without camera and size.
        /// @p settled: the view has stopped; false while it still moves, when a
        /// draft is wanted and every move asks for a frame. Overrides
        /// ``request`` for the frames drawn on screen.
        std::function<QJsonObject(bool settled)> previewRequest;
        /// Whether the picture has nothing to draw (no layer left): the view
        /// then shows that and drops any frame still on its way.
        std::function<bool()> previewEmpty;
        /// The box "r" frames (xmin, xmax, ... zmax, in the camera's coordinates): what
        /// the window's raster view frames. lo > hi: none.
        std::function<std::array<double, 6>()> frameBox;
    };

    explicit RaytraceViewport(Source source, QWidget *parent = nullptr);

    void setCamera(const QJsonObject &camera);
    /// Orient the current camera to a standard desktop Camera-menu view.
    void setCameraPreset(double azimuth, double elevation);
    QJsonObject camera() const { return m_camera; }
    /// The camera to turn the view on with, from the one of the view it replaces: framed as
    /// resetCamera() does unless the user zoomed or panned there (issue #1081).
    QJsonObject entryCamera(const QJsonObject &carried) const;
    /// Frames frameBox() again, from the direction on show (the "r" key, issue #1073).
    /// A move like a drag: linked views follow it.
    void resetCamera();
    /// The view was turned off: its camera is of the past, and the next time
    /// it is turned on it starts from the view on screen then.
    void clearCamera() { m_camera = QJsonObject(); }
    /// The request or the settings changed: fetches the particles when what
    /// shapes them changed, else draws them again.
    void refresh();
    /// Only the tone changed.
    void retone();
    double autoExposure() const;
    void setOverlayShown(bool box, bool colourbar);
    /// The window's raster 3-D views have an orientation marker: this view shows it too.
    void setAxesMarker(bool on);
    /// Logical pixels at the bottom of the window's other 3-D views that a strip covers (the
    /// channel slider): this view has no strip, but frames its picture as they do, so that a
    /// switch between them does not move it (issue #1054). Stills and movies stay centred.
    void setBottomInset(int logicalPx);
    /// The box and colour bar over the view: the GPU view's, or without one
    /// a grid's from the backend's frames.
    visivo::RaytraceOverlay overlay() const;
    /// A picture (a still) in place of the view, until it is turned.
    void showStill(const QImage &image);
    /// A grid's colour table and its quantity's range, as the backend made
    /// them (the GPU tone's colours and colour bar).
    const std::vector<QVector3D> &gridLut() const { return m_gridLut; }
    std::pair<double, double> gridRange() const { return m_gridRange; }
    bool gridLog() const { return m_gridLog; }

signals:
    /// A line for the status bar.
    void message(const QString &text);
    /// The still shown was put away (the view was turned).
    void stillDismissed();
    /// What the colour bar shows may have changed (a frame, the bar toggled):
    /// the window feeds the bar in its strip from overlay() (#682).
    void overlayChanged();
    /// A grid arrived: its colour table and range (gridLut, gridRange).
    void gridReady();
    /// The backend has no route for the view (it is older than this client):
    /// `text` says so. Nothing will be drawn; the window turns the view off.
    void unavailable(const QString &text);
    /// The user turned, panned or zoomed this view. Programmatic setCamera()
    /// deliberately does not emit it, which prevents linked views echoing.
    void cameraChanged(const QJsonObject &camera);
    /// "Show gas only": the window adds the filter ``field = value``.
    void typeFilterRequested(const QString &field, const QString &value);
    /// A frame of a view that has a previewRequest arrived: the brightness
    /// windows the backend used (X-Visivo-Layer-Windows, JSON) and the time it
    /// took (X-Visivo-Render-Ms, -1 when not told).
    void previewFrame(const QByteArray &windows, qint64 renderMs);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void fetch(const QString &key, const QJsonObject &request);
    /// A fetch started: ``what`` a short title, ``detail`` a sentence under it
    /// (empty: the view appears when its first frame is ready).
    void beginLoading(const QString &what, const QString &detail = QString());
    /// The fetch was superseded by the data already on screen.
    void finishLoading();
    /// A frame is on screen (the GPU view's, the backend's, or a still).
    void frameShown();
    void loadingError(const QString &detail);
    /// The user gave up on the fetch: the backend stops its preparation too.
    void cancelFetch();
    /// The backend's stage and the time, in the wait's text (issue #723).
    void showFetchProgress(const visivo::RequestProgress &state, qint64 elapsedMs);
    /// The cover or the corner badge, as m_loading says.
    void showLoadingState();
    /// What the last particles left out of the light, in a corner note.
    void showLightReport(const visivo::ParticleLightReport &report);
    void placeLightNote();
    void redraw(bool settle);
    /// The shape this view frames for: its own, or before it is first shown the one of the
    /// stack it is about to fill.
    visivo::framing::ViewShape viewShape() const;
    /// @p camera framing frameBox() in this view's shape (unchanged without a box).
    QJsonObject fitted(const QJsonObject &camera) const;
    /// A camera the user asked for (a preset, a reset): drawn, and linked views told.
    void userMove(const QJsonObject &camera);
    void showImage(const QImage &image, bool newFrame = true);
    void showGl();
    /// No GPU view: a frame of the backend's (/v1/particle_render/preview).
    void fallbackFrame(bool settled = true);
    /// The backend's last frame, with the overlay drawn over it.
    void showFallback();
    bool takeGrid(QNetworkReply *reply);
    /// A reply of a backend without the route: says so (unavailable) and
    /// returns true.
    bool routeMissing(QNetworkReply *reply, const QByteArray &body);
    /// Why a reply failed: the backend's detail, else Qt's error.
    static QString replyError(QNetworkReply *reply, const QByteArray &body);
    /// A grid's box and colours from a backend frame's headers, read with the
    /// settings the frame was asked with.
    void takeFallbackGrid(QNetworkReply *reply, bool projected,
                          const ParticleGLView::Tone &tone);

    Source m_source;
    ParticleGLView *m_gl{ nullptr };
    QNetworkAccessManager *m_nam{ nullptr };
    QTimer *m_settle{ nullptr };
    QJsonObject m_camera;
    QString m_key;          ///< the particles on the GPU
    QString m_loadingKey;   ///< the particles being fetched
    /// A current particle backend sent the colour scalar. Until it does, keep
    /// palette/range in the fetch key so an older backend's baked RGB updates.
    bool m_scalarColourRows{ false };
    /// The map's densities are relative: the table has no physical units
    /// (X-Visivo-Projected-Unit), which the colour bar's note says (#603).
    bool m_relativeUnits{ false };
    /// The kernel the particles are drawn with and where it comes from (X-Visivo-Sph-Kernel),
    /// which the colour bar's note says: "assumed" or "from the run" (#728).
    QString m_sphKernel;
    QPointer<QNetworkReply> m_reply;
    QPoint m_dragFrom;
    bool m_failed{ false };
    /// A camera or tone change arrived while the view was not on screen (a hidden pane):
    /// it is drawn once, when the view is shown.
    bool m_redrawPending{ false };
    QStackedLayout *m_pages{ nullptr };
    QLabel *m_image{ nullptr };     ///< a still, or the backend's frame without a GPU view
    QWidget *m_loadingOverlay{ nullptr };
    QLabel *m_loadingLabel{ nullptr };     ///< short preparation/error title
    QLabel *m_loadingDetail{ nullptr };    ///< wrapping explanation below it
    QProgressBar *m_loadingProgress{ nullptr };
    QWidget *m_loadingBadge{ nullptr };    ///< over a frame already drawn
    QLabel *m_badgeLabel{ nullptr };
    QProgressBar *m_badgeProgress{ nullptr };
    QPushButton *m_loadingCancel{ nullptr };   ///< stops the preparation (cover)
    QPushButton *m_badgeCancel{ nullptr };     ///< the same, on the corner badge
    /// What is being prepared, the first line of the wait's text.
    QString m_loadingWhat;
    /// Follows the preparation through the task record the fetch's id names.
    RequestProgressWatch *m_watch{ nullptr };
    visivo::RaytraceLoadingState m_loading;
    QWidget *m_lightNote{ nullptr };       ///< rows dropped or clipped, top left
    QLabel *m_lightLabel{ nullptr };
    QPushButton *m_gasOnly{ nullptr };
    bool m_showingStill{ false };
    int m_bottomInset{ 0 };                ///< setBottomInset
    QImage m_shown;
    QPointer<QNetworkReply> m_fallbackReply;
    bool m_fallbackPending{ false };
    bool m_fallbackPendingSettled{ true };   ///< the frame waiting is of a view at rest
    quint64 m_fallbackGeneration{ 0 };   ///< bumped when the picture is emptied: older frames are dropped
    bool m_fallbackWhole{ false };           ///< the frame in flight draws every particle
    std::vector<QVector3D> m_gridLut;
    std::pair<double, double> m_gridRange{ 0.0, 1.0 };
    bool m_gridLog{ false };
    // Without a GPU view: the backend's last frame, its camera and overlay,
    // and what the overlay shows.
    QImage m_fallbackImage;
    QJsonObject m_fallbackCamera;
    double m_fallbackAxis{ 0.5 };          ///< framing::axisFromBottom of that frame
    visivo::RaytraceOverlay m_fallbackOverlay;
    bool m_showBox{ true };
    bool m_showBar{ true };
};

#endif // RAYTRACEVIEWPORT_H
