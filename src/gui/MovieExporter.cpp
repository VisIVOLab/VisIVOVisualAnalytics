#include "MovieExporter.h"

#include "MovieEncoder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QTemporaryDir>
#include <QTimer>
#include <QtConcurrent>

using namespace Qt::StringLiterals;

namespace visivo {

namespace {
/// Frames waiting to be written before the next one is asked for: a 4K frame is
/// 33 MB, and a PNG takes longer to write than most views to draw.
constexpr int kMaxPending = 3;
}

QString MovieExporter::partPathFor(const QString &output)
{
    // Still ends in .mp4: ffmpeg picks the container from it.
    const QFileInfo info(output);
    return info.dir().filePath(info.completeBaseName() + u".part.mp4"_s);
}

MovieExporter::MovieExporter(QObject *parent) : QObject(parent) {}

MovieExporter::~MovieExporter()
{
    // The job's callbacks belong to the viewer, which may be half destroyed.
    m_job = Job();
    m_endCalled = true;
    ++m_generation;
    if (m_encoder)
        m_encoder->cancel();   // ffmpeg reads the frames of m_temp, which goes first
    stopWriters();
}

bool MovieExporter::start(Job job, QString *why)
{
    const auto refuse = [why](const QString &reason) {
        if (why)
            *why = reason;
        return false;
    };
    if (m_progress.active())
        return refuse(u"A movie is being exported already."_s);
    if (job.frames < 1 || !job.frame)
        return refuse(u"There is nothing to record."_s);
    job.size = movie::evenSize(job.size);
    if (const QString problem = movie::sizeProblem(job.size); !problem.isEmpty())
        return refuse(problem);
    if (job.output.isEmpty())
        return refuse(u"No file or folder was chosen."_s);

    const bool file = MovieEncoder::isMovieFile(job.output);
    if (file && MovieEncoder::ffmpegPath().isEmpty())
        return refuse(u"ffmpeg is not installed: choose a folder for a PNG sequence."_s);
    std::unique_ptr<QTemporaryDir> temp;
    QString dir = job.output;
    if (file) {
        // Next to the movie, not in the system's temporary folder: a 4K movie's
        // frames are gigabytes.
        temp = std::make_unique<QTemporaryDir>(QDir::cleanPath(job.output + u".frames-XXXXXX"_s));
        if (!temp->isValid())
            temp = std::make_unique<QTemporaryDir>();
        if (!temp->isValid())
            return refuse(u"Could not create a folder for the frames."_s);
        dir = temp->path();
    } else if (!QDir().mkpath(dir)) {
        return refuse(u"Could not create the folder %1."_s.arg(QDir::toNativeSeparators(dir)));
    }

    m_job = std::move(job);
    if (m_job.begin) {
        QString reason;
        if (!m_job.begin(&reason)) {
            m_job = Job();
            return refuse(reason.isEmpty() ? u"The movie could not be started."_s : reason);
        }
    }
    m_endCalled = false;
    m_progress.begin(m_job.frames);
    ++m_generation;
    m_asking = false;
    m_framesDone = false;
    m_nextNumber = 0;
    m_toTemp = file;
    m_partPath.clear();
    m_framesDir = dir;
    m_temp = std::move(temp);
    emit progressed(0.0, u"Rendering frame 1 of %1 (%2 × %3)…"_s.arg(m_job.frames)
                                 .arg(m_job.size.width()).arg(m_job.size.height()));
    QTimer::singleShot(0, this, &MovieExporter::askNext);
    return true;
}

void MovieExporter::askNext()
{
    if (m_progress.phase() != movie::Progress::Phase::Rendering || m_asking)
        return;
    if (m_writers.size() >= kMaxPending) {
        QTimer::singleShot(15, this, &MovieExporter::askNext);
        return;
    }
    if (m_progress.allAsked()) {
        framesOver();
        return;
    }
    m_asking = true;
    const int index = m_progress.next();
    emit progressed(m_progress.fraction(),
                    u"Rendering frame %1 of %2 (%3 × %4)…"_s.arg(index + 1)
                            .arg(m_job.frames).arg(m_job.size.width()).arg(m_job.size.height()));
    const quint64 generation = m_generation;
    const QPointer<MovieExporter> self(this);
    m_job.frame(index, [self, generation](const QImage &frame) {
        if (self)
            self->gotFrame(generation, frame);
    });
}

void MovieExporter::gotFrame(quint64 generation, const QImage &frame)
{
    if (generation != m_generation || !m_asking)
        return;   // a cancelled movie's, or a second answer
    m_asking = false;
    if (frame.isNull()) {
        m_progress.frameSkipped();
    } else {
        write(frame, m_nextNumber++);
        m_progress.frameRendered();
    }
    // The next frame in its own turn: the window answers the user in between.
    QTimer::singleShot(0, this, &MovieExporter::askNext);
}

void MovieExporter::write(const QImage &frame, int number)
{
    const QImage image = frame.size() == m_job.size
            ? frame
            : frame.scaled(m_job.size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QString path = QDir(m_framesDir).filePath(movie::frameName(number));
    // The frames of a movie to encode are temporary: written fast. The frames
    // of a sequence are the result: written as the PNG default does.
    const int quality = m_toTemp ? 85 : -1;
    auto *watcher = new QFutureWatcher<bool>(this);
    m_writers.append(watcher);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, number]() {
        const bool ok = watcher->result();
        m_writers.removeOne(watcher);
        watcher->deleteLater();
        writeEnded(ok, number);
    });
    watcher->setFuture(QtConcurrent::run([image, path, quality]() {
        return image.save(path, "PNG", quality);
    }));
}

void MovieExporter::writeEnded(bool ok, int number)
{
    if (!m_progress.active())
        return;
    if (!ok) {
        conclude(false, u"Could not write frame %1 to %2."_s.arg(number)
                                .arg(QDir::toNativeSeparators(m_framesDir)));
        return;
    }
    if (m_framesDone && m_writers.isEmpty())
        encode();
}

void MovieExporter::framesOver()
{
    m_framesDone = true;
    callEnd();
    if (m_writers.isEmpty())
        encode();
}

void MovieExporter::encode()
{
    if (!m_progress.startEncoding()) {
        conclude(false, u"No frame could be recorded."_s);
        return;
    }
    const int frames = m_progress.written();
    if (!m_toTemp) {
        // A PNG sequence is written where it goes already.
        QString saved = u"%1 frames saved in %2."_s.arg(frames).arg(QDir::toNativeSeparators(m_framesDir));
        if (m_progress.skipped() > 0)
            saved += u" %1 frames could not be rendered and were left out."_s.arg(m_progress.skipped());
        conclude(true, saved);
        return;
    }
    emit progressed(m_progress.fraction(), u"Encoding %1 frames…"_s.arg(frames));
    if (!m_encoder) {
        m_encoder = new MovieEncoder(this);
        connect(m_encoder, &MovieEncoder::finished, this, [this](bool ok, const QString &message) {
            if (!ok) {
                conclude(false, message);
                return;
            }
            // Only now does the movie take the chosen name: a failed or stopped
            // encode never touched a file the user already had there.
            QFile::remove(m_job.output);
            if (!QFile::rename(m_partPath, m_job.output)) {
                conclude(false, u"Could not write %1."_s.arg(QDir::toNativeSeparators(m_job.output)));
                return;
            }
            m_partPath.clear();
            QString text = u"Movie saved: %1 (%2 frames at %3 fps)."_s
                                   .arg(QDir::toNativeSeparators(m_job.output))
                                   .arg(m_progress.written()).arg(m_job.fps);
            if (m_progress.skipped() > 0)
                text += u" %1 frames could not be rendered and were left out."_s.arg(m_progress.skipped());
            conclude(true, text);
        });
    }
    m_partPath = partPathFor(m_job.output);
    if (!m_encoder->start(m_framesDir, frames, m_job.fps, m_partPath)) {
        m_partPath.clear();
        conclude(false, u"The encoder could not be started."_s);
    }
}

void MovieExporter::conclude(bool ok, const QString &message)
{
    if (ok) {
        m_progress.finish();
        if (m_progress.phase() != movie::Progress::Phase::Done)
            return;   // cancelled meanwhile
    } else {
        if (!m_progress.active())
            return;   // ended already
        m_progress.fail();
    }
    ++m_generation;
    m_asking = false;
    callEnd();
    if (!ok)
        discardOutput();
    else
        stopWriters();
    m_temp.reset();   // the frames of an encoded movie, or of a failed one
    if (ok)
        emit progressed(1.0, message);
    emit finished(ok, false, message);
}

void MovieExporter::cancel()
{
    if (!m_progress.active())
        return;
    m_progress.cancel();
    ++m_generation;
    m_asking = false;
    callEnd();
    discardOutput();
    emit finished(false, true, u"Movie export cancelled."_s);
}

void MovieExporter::discardOutput()
{
    // Not m_encoder->running(): the encoder is idle already when it reports a failure.
    if (m_encoder)
        m_encoder->cancel();
    stopWriters();
    // ffmpeg stopped halfway leaves a movie that does not play: that is the part
    // file, never the output the user chose.
    if (!m_partPath.isEmpty())
        QFile::remove(m_partPath);
    m_partPath.clear();
    m_temp.reset();
}

void MovieExporter::stopWriters()
{
    // A write under way finishes (a frame's PNG) before the folder it goes to
    // can be removed.
    const QList<QFutureWatcher<bool> *> writers = m_writers;
    m_writers.clear();
    for (QFutureWatcher<bool> *watcher : writers) {
        watcher->disconnect(this);
        watcher->future().waitForFinished();
        watcher->deleteLater();
    }
}

void MovieExporter::callEnd()
{
    if (m_endCalled)
        return;
    m_endCalled = true;
    if (m_job.end)
        m_job.end();
}

} // namespace visivo
