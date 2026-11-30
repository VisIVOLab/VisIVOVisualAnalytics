#include "SnapshotMovie.h"

#include "CatalogueFormat.h"
#include "app/BackendClient.h"
#include "app/BackendTaskFollow.h"
#include "app/ParticleProfiles.h"
#include "app/RenderTaskHandle.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QThread>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>

using namespace Qt::Literals::StringLiterals;

namespace visivo {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

BackendClient clientOf(const SnapshotMovie::Spec &spec)
{
    BackendClient client(spec.backendUrl, spec.token);
    if (!spec.sessionId.isEmpty())
        client.setSessionId(spec.sessionId);
    return client;
}

/// A column of a catalogue row by name, whatever the case the backend gives it.
double numberOf(const QVariantMap &row, const QStringList &names)
{
    for (const QString &name : names) {
        for (auto it = row.cbegin(); it != row.cend(); ++it) {
            if (it.key().compare(name, Qt::CaseInsensitive) != 0 || it.value().isNull())
                continue;
            bool ok = false;
            const double value = it.value().toDouble(&ok);
            if (ok && std::isfinite(value))
                return value;
        }
    }
    return kNaN;
}

/// The ID of a catalogue row by name: whole, as the backend sent it (never read
/// through a double, which merges the IDs of a large run).
quint64 idOf(const QVariantMap &row, const QString &name)
{
    for (auto it = row.cbegin(); it != row.cend(); ++it)
        if (it.key().compare(name, Qt::CaseInsensitive) == 0)
            return track::idFromVariant(it.value());
    return 0;
}

/// An object as the SubFind catalogue lists it: its place, its most bound
/// particle, its mass, and the radius it is framed by (the same columns, in the
/// same order, as the double-click framing of the 3-D catalogue).
track::Object objectOf(const QVariantMap &row, qint64 index)
{
    track::Object object;
    object.position = { numberOf(row, { u"x"_s }), numberOf(row, { u"y"_s }),
                        numberOf(row, { u"z"_s }) };
    object.id = idOf(row, u"most_bound_id"_s);
    object.mass = numberOf(row, { u"subhalo_mass"_s, u"group_mass"_s, u"mass"_s });
    object.radius = numberOf(row, framing::radiusFieldOrder());
    object.row = index;
    return object;
}

QList<track::Object> objectsOf(const BackendTabularQueryResponse &response)
{
    QList<track::Object> out;
    if (!response.valid)
        return out;
    for (qsizetype i = 0; i < response.rows.size(); ++i)
        out.append(objectOf(response.rows.at(i), response.rowIndex.value(i, -1)));
    return out;
}

BackendTabularFilter sphereAround(const track::Vec &centre, double radius)
{
    BackendTabularFilter filter;
    filter.shape = u"sphere"_s;
    filter.op = u"inside"_s;
    filter.name = u"Movie object"_s;
    filter.fields = { u"x"_s, u"y"_s, u"z"_s };
    filter.centre = centre;
    filter.radius = radius;
    return filter;
}

/// Closes an output of the backend on a worker, and does not wait for it.
void closeLater(const SnapshotMovie::Spec &spec, const QString &datasetId)
{
    if (datasetId.isEmpty())
        return;
    (void)QtConcurrent::run([spec, datasetId]() {
        QString ignored;
        clientOf(spec).closeDataset(datasetId, ignored);
    });
}

/// Closes an output opened here when the scope ends.
struct Closer
{
    const BackendClient &client;
    QString datasetId;
    ~Closer()
    {
        if (datasetId.isEmpty())
            return;
        QString error;
        client.closeDataset(datasetId, error);
    }
};

/// The object in one output's group catalogue: the subhalo with its most bound
/// particle's ID, else the nearest of a similar mass (ObjectTrack.h).
std::optional<track::Step> catalogueStep(BackendClient &client, const QString &path,
                                         const track::Track &tr)
{
    const BackendCatalogueInfo info = client.openCatalogue(path, catalogueFormatForPath(path));
    if (!info.valid)
        return std::nullopt;
    const Closer closer{ client, info.datasetId };
    QList<track::Object> sameId, nearby;
    if (tr.last().id != 0) {
        BackendTabularQueryRequest request;
        request.datasetId = info.datasetId;
        request.limit = 8;
        BackendTabularFilter byId;
        byId.field = u"most_bound_id"_s;
        byId.op = u"="_s;
        byId.value = QString::number(tr.last().id);   // whole: the backend compares integers exactly
        request.filters.push_back(byId);
        sameId = objectsOf(client.queryTabularCatalogue(request));
    }
    BackendTabularQueryRequest request;
    request.datasetId = info.datasetId;
    request.limit = 400;
    request.filters.push_back(sphereAround(tr.expected(), tr.reach()));
    nearby = objectsOf(client.queryTabularCatalogue(request));
    return track::matchInCatalogue(tr, sameId, nearby);
}

}   // namespace

/// What runs on a worker thread. A struct so that SnapshotMovie can befriend it
/// without naming each function.
struct SnapshotMovieWorker
{
    /// The density peak of the particles of one output near where the object is
    /// expected: the shrinking-sphere centre (Power et al. 2003) of the particles
    /// within twice the reach, started at the expected place.
    static std::optional<track::Vec> peakStep(BackendClient &client, const QString &path,
                                              const track::Track &tr, BackendTaskControl *control)
    {
        const BackendCatalogueInfo info = client.openCatalogue(path, catalogueFormatForPath(path));
        if (!info.valid)
            return std::nullopt;
        const Closer closer{ client, info.datasetId };
        profiles::ProfileRequest request;
        request.datasetId = info.datasetId;
        request.centre.mode = profiles::CentreMode::ShrinkingSphere;
        request.centre.start = tr.expected();
        request.centre.initialRadius = tr.reach();
        request.rMax = tr.reach();
        request.bins = 4;
        const profiles::ProfileResult result = client.catalogueProfileFollowingTask(
                request, { sphereAround(tr.expected(), 2.0 * tr.reach()) }, control);
        if (!result.valid || !track::finite(result.centre))
            return std::nullopt;
        return track::Vec{ result.centre[0], result.centre[1], result.centre[2] };
    }

    /// Where the object is in every output of the movie, walking out from the
    /// output it was picked in: up the run, then down it, each from the pick.
    static SnapshotMovie::TrackResult track(SnapshotMovie *self, const SnapshotMovie::Spec &spec)
    {
        SnapshotMovie::TrackResult out;
        const SimulationContext &context = spec.context;
        BackendClient client = clientOf(spec);
        QMap<int, QString> catalogueByNumber;
        if (!context.catalogueDatasetId.isEmpty()) {
            const BackendPointSeriesResult series = client.requestPointSeries(
                    context.catalogueDatasetId);
            for (qsizetype i = 0; series.valid && i < series.paths.size(); ++i)
                catalogueByNumber.insert(series.numbers.value(i), series.paths.at(i));
        }
        // The search reach of an object with no radius: a fiftieth of the box (one
        // position unit when the run has no box).
        const double reachFloor = context.box > 0.0 ? context.box / 50.0 : 1.0;
        QVector<int> upward, downward;
        for (const int k : spec.schedule.outputs) {
            if (k > context.objectIndex)
                upward.append(k);
            else if (k < context.objectIndex)
                downward.prepend(k);
            else
                out.steps.insert(k, track::Step{ track::Method::Start, *context.object });
        }
        // Both walks start at the pick: upward is in order already, and downward,
        // built by prepending, runs from the pick down.
        for (const QVector<int> &walk : { upward, downward }) {
            track::Track tr(*context.object, context.box, reachFloor, context.boxOrigin);
            for (const int k : walk) {
                if (self->m_abort->load()) {
                    out.aborted = true;
                    return out;
                }
                self->say(u"Following %1: output %2…"_s.arg(context.objectLabel)
                                  .arg(context.numbers.value(k)));
                std::optional<track::Step> step;
                const QString catalogue = catalogueByNumber.value(context.numbers.value(k));
                if (!catalogue.isEmpty())
                    step = catalogueStep(client, catalogue, tr);
                if (!step) {
                    BackendTaskControl control;
                    {
                        const std::lock_guard<std::mutex> lock(self->m_controlMutex);
                        self->m_control = &control;
                    }
                    std::optional<track::Vec> peak;
                    if (!self->m_abort->load())
                        peak = peakStep(client, context.paths.at(k), tr, &control);
                    {
                        const std::lock_guard<std::mutex> lock(self->m_controlMutex);
                        self->m_control = nullptr;
                    }
                    step = track::fromPeak(tr, peak);
                }
                tr.accept(*step);
                step->object = tr.last();   // with what the track kept of the old one
                out.steps.insert(k, *step);
            }
        }
        return out;
    }

    /// One frame: open the output if it is not the one held, create the render,
    /// follow it, read its picture, and take the render away.
    static SnapshotMovie::FrameResult render(const SnapshotMovie::Spec &spec,
                                             std::shared_ptr<RenderTaskHandle> handle,
                                             quint64 generation,
                                             std::shared_ptr<std::atomic_bool> abort,
                                             SnapshotMovie::Opened held, int output,
                                             QJsonObject request, QJsonObject camera)
    {
        SnapshotMovie::FrameResult result;
        result.opened = held;
        BackendClient client = clientOf(spec);
        if (held.output != output) {
            // The previous output is closed first: a run of a hundred outputs does
            // not keep a hundred tables open.
            if (!held.datasetId.isEmpty()) {
                QString ignored;
                client.closeDataset(held.datasetId, ignored);
            }
            result.opened = SnapshotMovie::Opened();
            const QString path = spec.context.paths.value(output);
            const BackendCatalogueInfo info = client.openCatalogue(path,
                                                                    catalogueFormatForPath(path));
            if (!info.valid) {
                result.error = u"output %1 could not be opened: %2"_s
                                       .arg(spec.context.numbers.value(output)).arg(info.error);
                return result;
            }
            result.opened.output = output;
            result.opened.datasetId = info.datasetId;
            result.opened.redshift = stamp::snapshotRedshift(info.snapshot);
            result.opened.time = info.snapshot.value(u"time"_s).toDouble(kNaN);
            const QJsonObject x = info.component.value(u"physical"_s).toObject()
                                          .value(u"x"_s).toObject();
            if (x.value(u"unit"_s).toString() == u"kpc"_s)
                result.opened.kpcPerUnit = x.value(u"factor"_s).toDouble(0.0);
        }
        request.insert(u"dataset_id"_s, result.opened.datasetId);
        request.insert(u"cameras"_s, QJsonArray{ camera });
        const BackendTaskCreateResult created = handle->create(generation, spec.taskPath, request);
        if (!created.valid) {
            result.error = created.httpStatus >= 400 && !created.errorBody.isEmpty()
                    ? QString::fromUtf8(created.errorBody) : created.error;
            return result;
        }
        const auto finish = [&]() {
            QString taken;
            handle->forget(&taken);
            if (!taken.isEmpty()) {
                QString ignored;
                handle->remove(taken, ignored);
            }
        };
        QJsonObject done;
        int silent = 0;
        for (;;) {
            if (abort->load()) {
                result.aborted = true;
                finish();
                return result;
            }
            const BackendTaskStatusResult status = client.requestTaskStatus(created.taskId,
                                                                             abort.get());
            if (status.status == u"completed"_s) {
                done = status.resultObject;
                break;
            }
            // A reply that says nothing at all, many times in a row, is a lost task.
            silent = status.status.isEmpty() && status.error.isEmpty() ? silent + 1 : 0;
            if (status.status == u"failed"_s || status.status == u"cancelled"_s || silent > 50
                || (!status.valid && !status.error.isEmpty())) {
                result.aborted = abort->load();
                result.error = !status.error.isEmpty() ? status.error
                        : status.status.isEmpty() ? u"the render was lost"_s : status.status;
                finish();
                return result;
            }
            QThread::msleep(100);
        }
        QString error;
        const QByteArray png = client.fetchRenderFrame(created.taskId, 0, error, abort.get());
        finish();
        if (png.isEmpty()) {
            result.aborted = abort->load();
            result.error = error.isEmpty() ? u"the frame was empty"_s : error;
            return result;
        }
        result.image = QImage::fromData(png, "PNG");
        result.exposure = done.value(u"exposure"_s).toDouble(0.0);
        if (result.image.isNull())
            result.error = u"the frame could not be read"_s;
        return result;
    }
};

SnapshotMovie::SnapshotMovie(Spec spec, QObject *parent)
    : QObject(parent),
      m_spec(std::move(spec)),
      m_abort(std::make_shared<std::atomic_bool>(false)),
      m_task(std::make_shared<RenderTaskHandle>(clientOf(m_spec))),
      m_quitRegistration(TaskQuitDrain::instance(), m_task)
{
    m_cameras = campath::camerasOf(m_spec.startCamera, m_spec.motion, m_spec.schedule.frames());
    m_spec.follow = m_spec.follow && m_spec.context.object.has_value();
}

SnapshotMovie::~SnapshotMovie()
{
    abort();
    // The workers reach back into this object: they end before it goes.
    if (m_trackWatcher)
        m_trackWatcher->waitForFinished();
    if (m_frameWatcher) {
        m_frameWatcher->waitForFinished();
        closeLater(m_spec, m_frameWatcher->result().opened.datasetId);
    } else {
        closeLater(m_spec, m_opened.datasetId);
    }
    QString taken;
    m_task->forget(&taken);
    if (!taken.isEmpty()) {
        QString ignored;
        m_task->remove(taken, ignored);
    }
}

MovieExporter::Job SnapshotMovie::job(const QString &output, int fps)
{
    MovieExporter::Job job;
    job.frames = m_spec.schedule.frames();
    job.fps = fps;
    job.size = m_spec.size;
    job.output = output;
    job.begin = [this](QString *why) {
        QString reason;
        if (m_spec.schedule.frames() < 1)
            reason = u"The run has no output that can be opened in this range."_s;
        else if (m_spec.context.paths.size() < 1)
            reason = u"The snapshot series is not known yet."_s;
        if (!reason.isEmpty()) {
            if (why)
                *why = reason;
            return false;
        }
        ++m_generation;
        m_abort->store(false);
        m_steps.clear();
        m_trackDone = !m_spec.follow;
        m_opened = Opened();
        m_exposure = 0.0;
        m_summary.clear();
        return true;
    };
    job.frame = [this](int index, MovieExporter::FrameDone done) { frame(index, std::move(done)); };
    job.end = [this]() { finish(); };
    return job;
}

void SnapshotMovie::retire()
{
    m_retiring = true;
    abort();
    settled();
}

void SnapshotMovie::settled()
{
    // Deleted once no worker reaches back into it; the aborted ones end at once.
    if (m_retiring && !m_trackWatcher && !m_frameWatcher)
        deleteLater();
}

void SnapshotMovie::abort()
{
    m_abort->store(true);
    {
        const std::lock_guard<std::mutex> lock(m_controlMutex);
        if (m_control)
            m_control->requestAbort();
    }
    // The render on its way is deleted by the worker that follows it.
}

void SnapshotMovie::say(const QString &text)
{
    // From a worker: the status line is the GUI thread's.
    QMetaObject::invokeMethod(this, [this, text]() { emit note(text); }, Qt::QueuedConnection);
}

void SnapshotMovie::frame(int index, MovieExporter::FrameDone done)
{
    if (!m_trackDone) {
        startTracking([this, index, done]() { renderFrame(index, done); });
        return;
    }
    renderFrame(index, std::move(done));
}

void SnapshotMovie::startTracking(std::function<void()> then)
{
    const quint64 generation = m_generation;
    auto *watcher = new QFutureWatcher<TrackResult>(this);
    m_trackWatcher = watcher;
    connect(watcher, &QFutureWatcher<TrackResult>::finished, this,
            [this, watcher, generation, then = std::move(then)]() {
        watcher->deleteLater();
        if (m_trackWatcher == watcher)
            m_trackWatcher = nullptr;
        const auto settle = qScopeGuard([this]() { settled(); });
        if (generation != m_generation)
            return;   // the movie ended meanwhile: nothing asks for this answer
        TrackResult result = watcher->result();
        if (result.aborted)
            return;
        m_steps = result.steps;
        m_trackDone = true;
        // How the object was found, for the summary and the status line.
        QMap<track::Method, int> counts;
        for (const track::Step &step : std::as_const(m_steps))
            ++counts[step.method];
        QStringList parts;
        for (auto it = counts.cbegin(); it != counts.cend(); ++it)
            if (it.key() != track::Method::Start)
                parts << u"%1 × %2"_s.arg(it.value()).arg(track::methodName(it.key()));
        m_summary = u"Followed %1 over %2 outputs by: %3."_s
                            .arg(m_spec.context.objectLabel).arg(m_spec.schedule.outputs.size())
                            .arg(parts.join(u"; "_s));
        say(m_summary);
        then();
    });
    watcher->setFuture(QtConcurrent::run([this, spec = m_spec]() {
        return SnapshotMovieWorker::track(this, spec);
    }));
}

framing::Camera SnapshotMovie::cameraOf(int index) const
{
    framing::Camera camera = m_cameras.value(index, m_spec.startCamera);
    if (!m_spec.follow)
        return camera;
    const auto step = m_steps.constFind(m_spec.schedule.outputOf(index));
    if (step == m_steps.cend())
        return camera;
    // The camera keeps its direction and distance, on the object.
    return framing::frameTarget(camera, step->object.position, 0.0, 1.0);
}

QJsonObject SnapshotMovie::frameRequest(double exposure) const
{
    QJsonObject request = m_spec.request;
    request.insert(u"width"_s, m_spec.size.width());
    request.insert(u"height"_s, m_spec.size.height());
    if (m_spec.tone)
        request.insert(u"tone"_s, m_spec.tone(exposure));
    return request;
}

void SnapshotMovie::renderFrame(int index, MovieExporter::FrameDone done)
{
    const int output = m_spec.schedule.outputOf(index);
    const QJsonObject camera = framing::cameraToJson(cameraOf(index));
    const quint64 generation = m_generation;
    const quint64 taskGeneration = m_task->forget(nullptr);
    auto *watcher = new QFutureWatcher<FrameResult>(this);
    m_frameWatcher = watcher;
    connect(watcher, &QFutureWatcher<FrameResult>::finished, this,
            [this, watcher, generation, index, camera, done = std::move(done)]() {
        watcher->deleteLater();
        if (m_frameWatcher == watcher)
            m_frameWatcher = nullptr;
        const auto settle = qScopeGuard([this]() { settled(); });
        FrameResult result = watcher->result();
        if (generation != m_generation) {
            // The movie ended while the frame was on its way: what it opened is closed.
            closeLater(m_spec, result.opened.datasetId);
            return;
        }
        m_opened = result.opened;
        if (!result.error.isEmpty() || result.image.isNull()) {
            if (!result.aborted)
                say(u"Frame %1 left out: %2"_s.arg(index + 1).arg(result.error));
            done(QImage());   // a gap is not made: the movie goes on without it
            return;
        }
        if (m_exposure <= 0.0)
            m_exposure = result.exposure;
        // The frame as the view shows it: its box and colour bar, and its stamp
        // (the date and the scale of its own output).
        QImage image = result.image.convertToFormat(QImage::Format_RGB32);
        if (m_spec.annotate)
            m_spec.annotate(image, camera,
                            stamp::dateText(result.opened.redshift, result.opened.time),
                            result.opened.kpcPerUnit);
        done(image);
    });
    watcher->setFuture(QtConcurrent::run(
            [spec = m_spec, task = m_task, taskGeneration, abort = m_abort, held = m_opened,
             output, request = frameRequest(m_exposure), camera]() {
                return SnapshotMovieWorker::render(spec, task, taskGeneration, abort, held, output,
                                                   request, camera);
            }));
}

void SnapshotMovie::finish()
{
    // The movie ended: a completed one, a cancelled one, or one that failed.
    ++m_generation;
    abort();
    // The output held open is closed; a frame still on its way closes what it
    // opened itself (renderFrame's handler sees the generation has moved on).
    if (!m_frameWatcher)
        closeLater(m_spec, m_opened.datasetId);
    m_opened = Opened();
}

QString SnapshotMovie::summary() const
{
    return m_summary;
}

} // namespace visivo
