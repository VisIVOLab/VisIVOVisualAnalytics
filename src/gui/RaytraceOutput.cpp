#include "RaytraceOutput.h"

#include "ParticleLightReport.h"
#include "ParticlePaneState.h"
#include "RenderExportPlan.h"

#include "BackendLocality.h"
#include "MovieEncoder.h"
#include "MoviePlan.h"
#include "MovieSizeChooser.h"
#include "OrbitPath.h"
#include "app/BackendClient.h"
#include "app/FilePreview.h"   // replyErrorText
#include "app/MissingRoute.h"
#include "app/RenderTaskHandle.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>
#include <cmath>
#include <functional>
#include <memory>

using namespace Qt::Literals::StringLiterals;

namespace {

/// Marks the "Custom…" entry of the size list.
constexpr int kCustomRole = Qt::UserRole + 1;

/// A manager owned by the application, for the requests that delete renders:
/// the widget may be going, and a render made for nobody would run on.
QNetworkAccessManager *appManager()
{
    static QNetworkAccessManager *nam = new QNetworkAccessManager(QCoreApplication::instance());
    return nam;
}

/// Removes a render's files on the backend (and stops it, if it still runs).
void deleteRender(const QString &backendUrl, const QString &token, const QString &sessionId,
                  const QString &taskId)
{
    QNetworkAccessManager *nam = appManager();
    QUrl url(backendUrl);
    url.setPath(u"/v1/particle_render/"_s + taskId);
    QNetworkRequest req(url);
    // The token BackendClient resolves: with the local backend the window may
    // hold none, and it is in ~/.visivo_token.
    BackendClient::applySessionHeaders(req, backendUrl, BackendClient(backendUrl, token).token(),
                                       sessionId);
    QNetworkReply *reply = nam->deleteResource(req);
    QObject::connect(reply, &QNetworkReply::finished, reply, &QNetworkReply::deleteLater);
}

QString errorOf(QNetworkReply *reply, const QByteArray &body)
{
    const QString detail = QJsonDocument::fromJson(body).object().value(u"detail"_s).toString();
    return detail.isEmpty() ? reply->errorString() : detail;
}

QString errorOf(QNetworkReply *reply)
{
    return errorOf(reply, reply->readAll());
}

/// The client of @p source's backend, its session included.
BackendClient renderClient(const RaytraceOutput::Source &source)
{
    BackendClient client(source.backendUrl, source.token);
    if (!source.sessionId.isEmpty())
        client.setSessionId(source.sessionId);
    return client;
}


// The save dialog confirmed `chosen`; adding the extension may name another
// file. Ask before replacing one the dialog never asked about.
bool mayWrite(QWidget *parent, const QString &chosen, const QString &target,
              const QString &title)
{
    if (target == chosen || !QFileInfo::exists(target))
        return true;
    return QMessageBox::question(parent, title,
                                 QStringLiteral("%1 already exists. Replace it?")
                                         .arg(QFileInfo(target).fileName()),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
            == QMessageBox::Yes;
}
} // namespace

RaytraceOutput::RaytraceOutput(Source source, QWidget *parent)
    : QWidget(parent),
      m_source(std::move(source)),
      m_nam(new QNetworkAccessManager(this)),
      m_task(std::make_shared<visivo::RenderTaskHandle>(renderClient(m_source))),
      m_quitRegistration(visivo::TaskQuitDrain::instance(), m_task)
{
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(500);
    connect(m_pollTimer, &QTimer::timeout, this, &RaytraceOutput::poll);
    m_regradeTimer = new QTimer(this);
    m_regradeTimer->setSingleShot(true);
    m_regradeTimer->setInterval(200);
    connect(m_regradeTimer, &QTimer::timeout, this, &RaytraceOutput::regrade);

    m_resolution = new QComboBox;
    // The sizes every movie of the application offers (MoviePlan.h), the view's
    // own shape, and a custom one.
    for (const visivo::movie::SizePreset &preset : visivo::movie::presets())
        m_resolution->addItem(preset.label, preset.size);
    m_resolution->setCurrentIndex(1);   // 1080p
    m_resolution->addItem(u"The view's shape"_s, QSize());
    m_resolution->addItem(u"Custom…"_s, QSize());
    m_resolution->setItemData(m_resolution->count() - 1, true, kCustomRole);
    m_lastResolution = m_resolution->currentIndex();
    connect(m_resolution, &QComboBox::activated, this, [this](int index) {
        if (!m_resolution->itemData(index, kCustomRole).toBool()) {
            m_lastResolution = index;
            return;
        }
        const auto chosen = visivo::MovieSizeChooser::askCustomSize(this, m_customSize);
        if (!chosen) {
            m_resolution->setCurrentIndex(m_lastResolution);   // cancelled: as it was
            return;
        }
        m_customSize = *chosen;
        m_resolution->setItemText(index, u"Custom (%1 × %2)"_s.arg(chosen->width())
                                                 .arg(chosen->height()));
        m_lastResolution = index;
    });
    m_resolution->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_resolution->setMinimumContentsLength(4);
    m_resolution->setToolTip(u"The size of a still or a movie's frames; the view's shape is "
                             u"1920 pixels wide"_s);

    m_stillButton = new QPushButton(u"Render Still"_s);
    m_stillButton->setToolTip(u"The view, rendered by the backend at the size chosen, with "
                              u"absorption; shown in place of the view until it is turned"_s);
    m_movieButton = new QPushButton(u"Movie…"_s);
    m_movieButton->setToolTip(u"An orbit about the view's up axis, encoded as MP4 with ffmpeg "
                              u"(or saved as PNG frames)"_s);
    m_saveImageButton = new QPushButton(u"Save Image…"_s);
    m_saveLightButton = new QPushButton(u"Save Light…"_s);
    m_saveLightButton->setToolTip(u"The still's light before the tone curve, a floating-point "
                                  u"FITS, to grade it elsewhere"_s);
    m_saveMapsButton = new QPushButton(u"Save Maps…"_s);
    m_saveMapsButton->setToolTip(
            u"The projected maps of the panes (surface density, mass-weighted temperature and "
            u"entropy for Object maps) rendered by the backend on this view's camera and depth, "
            u"in physical units: one FITS per map and one figure of the row with colour bars, "
            u"redshift and scale bar. It replaces the still on show (Render Still again for "
            u"Save Image or Save Light)"_s);
    m_cancelButton = new QPushButton(u"Cancel"_s);
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setTextVisible(false);
    m_progress->setMaximumHeight(8);
    connect(m_stillButton, &QPushButton::clicked, this, &RaytraceOutput::renderStill);
    connect(m_movieButton, &QPushButton::clicked, this, &RaytraceOutput::renderMovie);
    connect(m_saveImageButton, &QPushButton::clicked, this, &RaytraceOutput::saveImage);
    connect(m_saveLightButton, &QPushButton::clicked, this, &RaytraceOutput::saveLight);
    connect(m_saveMapsButton, &QPushButton::clicked, this, &RaytraceOutput::saveMaps);
    connect(m_cancelButton, &QPushButton::clicked, this, &RaytraceOutput::cancel);

    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(u"Size"_s, m_resolution);
    auto *buttons = new QGridLayout;
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->addWidget(m_stillButton, 0, 0);
    buttons->addWidget(m_movieButton, 0, 1);
    buttons->addWidget(m_saveImageButton, 1, 0);
    buttons->addWidget(m_saveLightButton, 1, 1);
    buttons->addWidget(m_saveMapsButton, 2, 0, 1, 2);
    auto *busy = new QHBoxLayout;
    busy->addWidget(m_progress, 1);
    busy->addWidget(m_cancelButton);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(form);
    layout->addLayout(buttons);
    layout->addLayout(busy);
    setStage(Stage::Idle);
}

RaytraceOutput::~RaytraceOutput()
{
    if (m_encoder)
        m_encoder->cancel();   // ffmpeg reads the frames forgetTask() removes
    forgetTask();
}

QSize RaytraceOutput::imageSize() const
{
    if (m_resolution->currentData(kCustomRole).toBool())
        return m_customSize;
    const QSize size = m_resolution->currentData().toSize();
    if (size.isValid())
        return size;
    const QSize view = m_source.viewSize ? m_source.viewSize() : QSize(16, 9);
    const int height = view.width() > 0 ? 1920 * view.height() / view.width() : 1080;
    return { 1920, std::clamp(height & ~1, 16, 8192) };
}

QNetworkReply *RaytraceOutput::send(const QString &verb, const QString &path,
                                    const QByteArray &body)
{
    QNetworkAccessManager *nam = m_nam;
    QUrl url(m_source.backendUrl);
    url.setPath(path);
    QNetworkRequest req(url);
    BackendClient::applySessionHeaders(req, m_source.backendUrl,
                                       BackendClient(m_source.backendUrl, m_source.token).token(),
                                       m_source.sessionId);
    if (!body.isEmpty())
        req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    if (verb == u"GET"_s)
        return nam->get(req);
    if (verb == u"DELETE"_s)
        return nam->deleteResource(req);
    return nam->post(req, body);
}

QImage RaytraceOutput::annotated(const QByteArray &png, const QJsonObject &camera) const
{
    QImage image;
    image.loadFromData(png, "PNG");
    if (image.isNull())
        return image;
    image = image.convertToFormat(QImage::Format_RGB32);
    {
        QPainter painter(&image);
        visivo::paintRaytraceOverlay(painter, QRectF(image.rect()), camera, m_overlay);
    }
    return image;
}

void RaytraceOutput::renderStill()
{
    const QJsonObject camera = m_source.camera ? m_source.camera() : QJsonObject();
    if (camera.isEmpty()) {
        emit message(u"No camera yet: the view is still starting."_s);
        return;
    }
    submit({ camera }, false);
}

void RaytraceOutput::saveStill()
{
    if (m_stage != Stage::Idle) {
        emit message(u"A render is under way: save the picture when it is done."_s);
        return;
    }
    if (m_showingStill && !m_still.isNull()) {
        saveImage();
        return;
    }
    renderStill();
    // Asked after the render began: a refusal (no camera yet) leaves nothing waiting.
    m_saveWhenReady = m_stage != Stage::Idle;
}

void RaytraceOutput::renderMovie()
{
    const QJsonObject camera = m_source.camera ? m_source.camera() : QJsonObject();
    if (camera.isEmpty()) {
        emit message(u"No camera yet: the view is still starting."_s);
        return;
    }
    // The orbit: asked here, only when a movie is made.
    static double turn = 360.0, seconds = 12.0;
    static int fps = 30;
    QDialog ask(this);
    ask.setWindowTitle(u"Movie"_s);
    auto *form = new QFormLayout(&ask);
    auto *turnBox = new QDoubleSpinBox;
    turnBox->setRange(-1080.0, 1080.0);
    turnBox->setValue(turn);
    turnBox->setSuffix(u"°"_s);
    turnBox->setToolTip(u"About the view's up axis"_s);
    auto *secondsBox = new QDoubleSpinBox;
    secondsBox->setRange(0.5, 600.0);
    secondsBox->setValue(seconds);
    secondsBox->setSuffix(u" s"_s);
    auto *fpsBox = new QSpinBox;
    // From 1, as the cube movie's: a rate typed below the minimum (10 over a minimum
    // of 12) was refused when the dialog closed and the last rate came back.
    fpsBox->setRange(1, 120);
    fpsBox->setValue(fps);
    fpsBox->setSuffix(u" fps"_s);
    form->addRow(u"Turn"_s, turnBox);
    form->addRow(u"Length"_s, secondsBox);
    form->addRow(u"Rate"_s, fpsBox);
    auto *note = new QLabel(visivo::MovieEncoder::outputNote());
    note->setWordWrap(true);
    form->addRow(note);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(u"Render…"_s);
    connect(box, &QDialogButtonBox::accepted, &ask, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &ask, &QDialog::reject);
    form->addRow(box);
    if (ask.exec() != QDialog::Accepted)
        return;
    turnBox->interpretText();
    secondsBox->interpretText();
    fpsBox->interpretText();   // what was typed and not confirmed still counts
    turn = turnBox->value();
    seconds = secondsBox->value();
    fps = fpsBox->value();

    QString target;
    if (!visivo::MovieEncoder::ffmpegPath().isEmpty()) {
        target = QFileDialog::getSaveFileName(this, u"Save Movie"_s,
                                              QDir(visivo::MovieEncoder::defaultFolder())
                                                      .filePath(u"render.mp4"_s),
                                              u"MP4 video (*.mp4)"_s);
        if (!target.isEmpty()) {
            const QString chosen = target;
            target = visivo::renderexport::withExtension(chosen, u"mp4"_s);
            const QPointer<RaytraceOutput> self(this);
            if (!mayWrite(this, chosen, target, u"Save Movie"_s) || !self)
                return;
        }
    } else {
        target = QFileDialog::getExistingDirectory(this, u"Folder for the Movie's Frames"_s,
                                                    visivo::MovieEncoder::defaultFolder());
    }
    if (target.isEmpty())
        return;
    m_moviePath = target;
    m_fps = fps;
    const int frames = std::max(1, static_cast<int>(std::lround(seconds * fps)));
    submit(visivo::orbitCameras(camera, frames, turn), true);
}

void RaytraceOutput::submit(const QList<QJsonObject> &cameras, bool movie)
{
    // A movie keeps the still's automatic exposure (its grade), else the
    // view's; a new still finds its own.
    if (const QString problem = visivo::movie::sizeProblem(imageSize()); !problem.isEmpty()) {
        emit message(u"Ray-traced: %1"_s.arg(problem));
        return;
    }
    const double keepExposure = movie ? m_autoExposure : 0.0;
    forgetTask();
    m_autoExposure = keepExposure;
    m_taskIsMovie = movie;
    m_taskIsMaps = false;
    m_cameras = cameras;
    m_overlay = m_source.overlay ? m_source.overlay() : visivo::RaytraceOverlay();
    QJsonObject req = m_source.request ? m_source.request() : QJsonObject();
    if (req.isEmpty()) {
        emit message(u"Nothing to render yet."_s);
        return;
    }
    const QSize px = imageSize();
    // The bar as large, against the picture, as it is against the view, for
    // every frame of the render whatever the window does meanwhile.
    const QSize shown = m_source.viewSize ? m_source.viewSize() : QSize();
    if (shown.height() > 0)
        m_overlay.scale = double(px.height()) / shown.height();
    req.insert(u"width"_s, px.width());
    req.insert(u"height"_s, px.height());
    QJsonArray cams;
    for (const QJsonObject &c : cameras)
        cams.append(c);
    req.insert(u"cameras"_s, cams);
    const double view = m_source.viewExposure ? m_source.viewExposure() : 0.0;
    if (m_source.tone)
        req.insert(u"tone"_s, m_source.tone(movie ? (keepExposure > 0.0 ? keepExposure : view)
                                                  : 0.0));
    startTask(m_source.taskPath, req,
              movie ? u"%1: rendering %2 frames of %3 × %4…"_s.arg(m_source.label)
                              .arg(cameras.size()).arg(px.width()).arg(px.height())
                    : u"%1: rendering %2 × %3…"_s.arg(m_source.label).arg(px.width())
                              .arg(px.height()));
}

void RaytraceOutput::startTask(const QString &taskPath, const QJsonObject &req,
                               const QString &stageText)
{
    setStage(Stage::Rendering, stageText);
    // Created on a worker, not on this thread's manager: a create still
    // answering when the application quits is waited for by the quit drain,
    // and its task cancelled (RenderTaskHandle.h, #149). The handle deletes a
    // render this widget forgot meanwhile (Cancel, a new one, closed).
    const quint64 generation = m_generation;
    const QString backendUrl = m_source.backendUrl;
    auto *watcher = new QFutureWatcher<BackendTaskCreateResult>(this);
    connect(watcher, &QFutureWatcher<BackendTaskCreateResult>::finished, this,
            [this, watcher, generation, backendUrl]() {
        watcher->deleteLater();
        const BackendTaskCreateResult created = watcher->result();
        if (generation != m_generation)
            return;   // cancelled or replaced: the handle removed it there
        // Quitting: the windows are hidden and the render (if any) is the
        // drain's to delete; nothing to say, nothing to poll.
        if (visivo::TaskQuitDrain::instance().quitting())
            return;
        if (!created.valid) {
            // A backend older than the render task (a cube's came after a
            // table's): said so, not its bare "Not Found".
            const QString missing = visivo::isMissingRouteReply(created.httpStatus,
                                                                created.errorBody)
                    ? visivo::missingFeatureMessage(visivo::backendDisplayName(backendUrl),
                                                    m_source.label.toLower()
                                                            + u" stills and movies"_s)
                    : QString();
            const QString why = created.httpStatus >= 400
                    ? visivo::replyErrorText(created.errorBody)
                    : QString();
            setStage(Stage::Idle, !missing.isEmpty()
                                          ? missing
                                          : u"The render could not start: "_s
                                                    + (why.isEmpty() ? created.error : why));
            return;
        }
        m_taskId = created.taskId;
        m_pollTimer->start();
    });
    watcher->setFuture(QtConcurrent::run(
            [task = m_task, taskGeneration = m_taskGeneration, path = taskPath, req]() {
                return task->create(taskGeneration, path, req);
            }));
}

void RaytraceOutput::poll()
{
    if (m_taskId.isEmpty())
        return;
    QNetworkReply *reply = send(u"GET"_s, u"/v1/tasks/"_s + m_taskId);
    m_pollTimer->stop();   // the next poll once this one answers
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation = m_generation]() {
        reply->deleteLater();
        if (m_stage != Stage::Rendering || generation != m_generation)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            setStage(Stage::Idle, u"The render was lost: "_s + errorOf(reply));
            return;
        }
        const QJsonObject task = QJsonDocument::fromJson(reply->readAll()).object();
        const QString status = task.value(u"status"_s).toString();
        m_progress->setValue(static_cast<int>(1000 * task.value(u"progress"_s).toDouble()));
        if (status == u"completed"_s) {
            finished(task.value(u"result"_s).toObject());
        } else if (status == u"failed"_s || status == u"cancelled"_s) {
            setStage(Stage::Idle, status == u"failed"_s
                                          ? u"The render failed: "_s + task.value(u"error"_s).toString()
                                          : u"Cancelled."_s);
        } else {
            m_pollTimer->start();
        }
    });
}

void RaytraceOutput::finished(const QJsonObject &result)
{
    if (m_taskIsMaps) {
        fetchMaps(result);
        return;
    }
    // A volume's render counts its voxels, a table's its particles.
    const bool volume = result.contains(u"voxels"_s);
    // Several components (#394) report each layer's particles, not one total.
    qint64 counted = result.value(volume ? u"voxels"_s : u"particles"_s).toInteger();
    if (!volume && !result.contains(u"particles"_s))
        for (const QJsonValue &layer : result.value(u"layers"_s).toArray())
            counted += layer.toObject().value(u"particles"_s).toInteger();
    QString summary = (volume ? u"%1 voxels, %2 × %3, in %4 s"_s
                              : u"%1 particles, %2 × %3, in %4 s"_s)
                              .arg(QLocale().toString(counted))
                              .arg(result.value(u"width"_s).toInt())
                              .arg(result.value(u"height"_s).toInt())
                              .arg(result.value(u"seconds"_s).toDouble());
    // What the light left out (issue #414): said, not lost silently.
    const QString left = visivo::lightReportText(visivo::lightReportFromResult(result));
    if (!volume && !left.isEmpty())
        summary += u" (%1)"_s.arg(left);
    if (m_taskIsMovie) {
        m_frames = result.value(u"frames"_s).toInt();
        delete m_frameDir;
        m_frameDir = new QTemporaryDir;
        setStage(Stage::Downloading, u"%1: %2. Fetching the frames…"_s.arg(m_source.label, summary));
        fetchFrame(0);
        return;
    }
    m_autoExposure = result.value(u"exposure"_s).toDouble();
    QNetworkReply *reply = send(u"GET"_s, u"/v1/particle_render/%1/frames/0"_s.arg(m_taskId));
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, summary, generation = m_generation]() {
        reply->deleteLater();
        if (generation != m_generation)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            setStage(Stage::Idle, u"The still could not be fetched: "_s + errorOf(reply));
            return;
        }
        m_still = annotated(reply->readAll(), m_cameras.value(0));
        m_showingStill = true;
        emit showStill(m_still);
        setStage(Stage::Idle,
                 m_source.tone ? u"%1 still: %2. Change the tone to grade it again; turn "
                                 u"the view to go back to it."_s.arg(m_source.label, summary)
                               : u"%1 still: %2. Turn the view to go back to it."_s
                                         .arg(m_source.label, summary));
        if (std::exchange(m_saveWhenReady, false))
            saveImage();
    });
}

void RaytraceOutput::toneChanged()
{
    if (m_showingStill && m_stage == Stage::Idle)
        m_regradeTimer->start();
}

void RaytraceOutput::stillDismissed()
{
    m_showingStill = false;
}

void RaytraceOutput::regrade()
{
    if (m_taskId.isEmpty() || m_taskIsMovie || m_autoExposure <= 0.0 || !m_source.tone)
        return;
    if (m_regradeReply)
        m_regradeReply->abort();
    // The grade and the overlay as they are now.
    const double scale = m_overlay.scale;   // the still's size has not changed
    m_overlay = m_source.overlay ? m_source.overlay() : m_overlay;
    m_overlay.scale = scale;
    QNetworkReply *reply = send(u"POST"_s, u"/v1/particle_render/%1/tone"_s.arg(m_taskId),
                                QJsonDocument(m_source.tone(m_autoExposure))
                                        .toJson(QJsonDocument::Compact));
    m_regradeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation = m_generation]() {
        reply->deleteLater();
        if (generation != m_generation)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            if (reply->error() != QNetworkReply::OperationCanceledError)
                emit message(u"Could not grade the still: "_s + errorOf(reply));
            return;
        }
        m_still = annotated(reply->readAll(), m_cameras.value(0));
        if (m_showingStill)
            emit showStill(m_still);
    });
}

void RaytraceOutput::fetchFrame(int index)
{
    if (m_stage != Stage::Downloading)
        return;
    if (index >= m_frames) {
        encode();
        return;
    }
    m_progress->setValue(1000 * index / std::max(1, m_frames));
    QNetworkReply *reply = send(u"GET"_s, u"/v1/particle_render/%1/frames/%2"_s.arg(m_taskId)
                                                  .arg(index));
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, index, generation = m_generation]() {
        reply->deleteLater();
        if (m_stage != Stage::Downloading || generation != m_generation)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            setStage(Stage::Idle, u"Frame %1 could not be fetched: "_s.arg(index) + errorOf(reply));
            return;
        }
        // The frame's own box and colour bar, as its camera sees them.
        // The bar stands in a strip beside the frame, not over it (#682).
        const QImage frame = visivo::withBarStrip(
                annotated(reply->readAll(), m_cameras.value(index)), m_overlay, QColor(0, 0, 4));
        const QString path = m_frameDir->filePath(u"frame_%1.png"_s.arg(index, 5, 10, QLatin1Char('0')));
        if (!frame.save(path, "PNG")) {
            setStage(Stage::Idle, u"Could not write frame %1 to %2."_s.arg(index)
                                          .arg(m_frameDir->path()));
            return;
        }
        fetchFrame(index + 1);
    });
}

void RaytraceOutput::encode()
{
    // The encoder every movie ends in (MovieEncoder.h): an MP4 with ffmpeg, or
    // the frames copied into the folder chosen.
    const bool mp4 = visivo::MovieEncoder::isMovieFile(m_moviePath)
            && !visivo::MovieEncoder::ffmpegPath().isEmpty();
    setStage(Stage::Encoding, mp4 ? u"%1: encoding %2 frames…"_s.arg(m_source.label).arg(m_frames)
                                  : u"%1: saving %2 frames…"_s.arg(m_source.label).arg(m_frames));
    if (!m_encoder) {
        m_encoder = new visivo::MovieEncoder(this);
        connect(m_encoder, &visivo::MovieEncoder::finished, this,
                [this](bool ok, const QString &message) {
            setStage(Stage::Idle, message);
            if (ok)
                forgetTask();   // its frames are in the movie; a failed encode keeps them
        });
    }
    if (!m_encoder->start(m_frameDir->path(), m_frames, m_fps, m_moviePath))
        setStage(Stage::Idle, u"The movie could not be encoded."_s);
}


void RaytraceOutput::saveImage()
{
    if (m_still.isNull())
        return;
    const QString path = QFileDialog::getSaveFileName(this, u"Save Image"_s,
                                                      QDir::home().filePath(u"render.png"_s),
                                                      u"PNG image (*.png)"_s);
    if (path.isEmpty())
        return;
    const QString target = visivo::renderexport::withExtension(path, u"png"_s);
    const QPointer<RaytraceOutput> self(this);
    if (!mayWrite(this, path, target, u"Save Image"_s) || !self)
        return;
    // The bar stands in a strip beside the picture, not over it (#682).
    if (!visivo::withBarStrip(m_still, m_overlay, QColor(0, 0, 4)).save(target, "PNG"))
        QMessageBox::warning(this, u"Save Image"_s, u"Could not write %1."_s.arg(target));
}

void RaytraceOutput::saveLight()
{
    if (m_taskId.isEmpty() || m_taskIsMovie)
        return;
    const QString chosen = QFileDialog::getSaveFileName(
            this, u"Save Light"_s, QDir::home().filePath(u"render_light.fits"_s),
            u"FITS (*.fits)"_s);
    if (chosen.isEmpty())
        return;
    const QString path = visivo::renderexport::withExtension(chosen, u"fits"_s);
    const QPointer<RaytraceOutput> self(this);
    if (!mayWrite(this, chosen, path, u"Save Light"_s) || !self)
        return;
    QNetworkReply *reply = send(u"GET"_s, u"/v1/particle_render/%1/light.fits"_s.arg(m_taskId));
    connect(reply, &QNetworkReply::finished, this, [this, reply, path]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            QMessageBox::warning(this, u"Save Light"_s, errorOf(reply));
            return;
        }
        const QByteArray data = reply->readAll();
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
            QMessageBox::warning(this, u"Save Light"_s, u"Could not write %1."_s.arg(path));
    });
}

void RaytraceOutput::saveMaps()
{
    const QStringList columns = m_source.mapColumns ? m_source.mapColumns() : QStringList();
    if (columns.isEmpty()) {
        emit message(u"Save Maps: this view draws no projected map. Use Object maps (Tools), "
                     u"or set the ray-traced style to Projected map."_s);
        return;
    }
    const QJsonObject camera = m_source.camera ? m_source.camera() : QJsonObject();
    if (camera.isEmpty()) {
        emit message(u"Save Maps: the view has no camera yet."_s);
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
            this, u"Save Maps"_s, QDir::home().filePath(u"object_maps.png"_s),
            u"Figure (*.png)"_s);
    if (path.isEmpty())
        return;
    // The figure's name, without its suffix, starts each map's: object_maps_<file>.fits.
    m_mapsBase = visivo::particlepanes::mapsFileBase(path);
    // Square maps of the region the view's height shows, as many pixels as the size chosen
    // has in its shorter side (the backend draws up to 4096).
    const QSize chosen = imageSize();
    const int side = std::clamp(std::min(chosen.width(), chosen.height()), 16, 4096);
    const QSize px(side, side);
    const QJsonObject req = visivo::particlepanes::objectMapsRequest(
            m_source.request ? m_source.request() : QJsonObject(), columns, camera,
            m_source.mapLabel ? m_source.mapLabel() : QString(),
            0.0, px, m_source.mapFraming ? m_source.mapFraming() : QString());
    forgetTask();
    m_taskIsMovie = false;
    m_taskIsMaps = true;
    startTask(u"/v1/tasks/particle_maps"_s, req,
              u"Maps: rendering %1 maps of %2 × %3…"_s.arg(columns.size()).arg(px.width())
                      .arg(px.height()));
}

void RaytraceOutput::fetchMaps(const QJsonObject &result)
{
    // The figure and each map's FITS, one after the other, beside the path chosen.
    QStringList names{ result.value(u"figure"_s).toString() };
    for (const QJsonValue &map : result.value(u"maps"_s).toArray())
        names << map.toObject().value(u"file"_s).toString();
    names.removeAll(QString());
    setStage(Stage::Downloading, u"Maps: fetching %1 files…"_s.arg(names.size()));
    auto saved = std::make_shared<QStringList>();
    auto next = std::make_shared<std::function<void(int)>>();
    // The step holds itself weakly (a reply keeps it alive meanwhile): a strong hold would
    // be a cycle that outlives the save.
    *next = [this, names, saved, weak = std::weak_ptr<std::function<void(int)>>(next),
             generation = m_generation](int index) {
        const auto self = weak.lock();
        if (!self)
            return;
        if (generation != m_generation)
            return;   // cancelled, or another task asked for
        if (index >= names.size()) {
            const QString where = QFileInfo(m_mapsBase).absolutePath();
            forgetTask();   // the backend's copy is no longer needed
            setStage(Stage::Idle, u"Saved %1 files in %2"_s.arg(saved->size()).arg(
                                          QDir::toNativeSeparators(where)));
            return;
        }
        const QString name = names.at(index);
        // The figure keeps the name chosen; a map's file follows it.
        const QString target = name.endsWith(u".png"_s)
                ? m_mapsBase + u".png"_s
                : m_mapsBase + u"_"_s + name;
        QNetworkReply *reply = send(
                u"GET"_s, u"/v1/particle_render/%1/maps/%2"_s.arg(m_taskId, name));
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, target, saved, self, index, generation]() {
            reply->deleteLater();
            if (generation != m_generation)
                return;
            if (reply->error() != QNetworkReply::NoError) {
                setStage(Stage::Idle, u"Maps: %1 could not be fetched: %2"_s.arg(target,
                                                                                  errorOf(reply)));
                return;
            }
            QFile file(target);
            const QByteArray data = reply->readAll();
            if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
                setStage(Stage::Idle, u"Maps: could not write %1."_s.arg(target));
                return;
            }
            saved->append(target);
            (*self)(index + 1);
        });
    };
    (*next)(0);
}

void RaytraceOutput::cancel()
{
    m_pollTimer->stop();
    if (m_encoder)   // encoding: its frames are about to go
        m_encoder->cancel();
    // Deleting the render stops it on the backend (before or after it began).
    const bool movie = m_taskIsMovie || m_taskIsMaps;
    m_saveWhenReady = false;
    setStage(Stage::Idle, u"%1 render cancelled."_s.arg(m_source.label));
    if (movie || m_still.isNull())
        forgetTask();
}

void RaytraceOutput::forgetTask()
{
    ++m_generation;   // the replies on their way are of the task forgotten
    // The handle's id, not m_taskId: the quit drain may have taken (and
    // deleted) it already, and a create still answering is deleted by its
    // worker.
    QString taken;
    m_taskGeneration = m_task->forget(&taken);
    if (!taken.isEmpty())
        deleteRender(m_source.backendUrl, m_source.token, m_source.sessionId, taken);
    m_taskId.clear();
    m_still = QImage();
    m_showingStill = false;
    m_autoExposure = 0.0;
    delete m_frameDir;
    m_frameDir = nullptr;
}

void RaytraceOutput::setStage(Stage stage, const QString &text)
{
    m_stage = stage;
    const bool idle = stage == Stage::Idle;
    m_stillButton->setEnabled(idle);
    m_movieButton->setEnabled(idle);
    m_resolution->setEnabled(idle);
    m_saveImageButton->setEnabled(idle && !m_still.isNull());
    m_saveLightButton->setEnabled(idle && !m_taskId.isEmpty() && !m_taskIsMovie
                                  && !m_taskIsMaps);
    m_saveMapsButton->setEnabled(idle);
    // A render that ended without a still (cancelled, failed) saves nothing.
    if (idle && m_still.isNull())
        m_saveWhenReady = false;
    m_progress->setVisible(!idle);
    m_cancelButton->setVisible(!idle);
    if (stage == Stage::Rendering)
        m_progress->setValue(0);
    if (!text.isNull())
        emit message(text);
}
