#include "MovieEncoder.h"

#include "MoviePlan.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace visivo {

MovieEncoder::MovieEncoder(QObject *parent) : QObject(parent) {}

MovieEncoder::~MovieEncoder()
{
    cancel();
}

QString MovieEncoder::ffmpegPath()
{
    QString path = QStandardPaths::findExecutable(u"ffmpeg"_s);
    if (path.isEmpty())
        path = QStandardPaths::findExecutable(
                u"ffmpeg"_s, { u"/opt/homebrew/bin"_s, u"/usr/local/bin"_s, u"/opt/local/bin"_s });
    return path;
}

bool MovieEncoder::isMovieFile(const QString &output)
{
    return output.endsWith(u".mp4"_s, Qt::CaseInsensitive);
}

QString MovieEncoder::defaultFolder()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (dir.isEmpty() || !QFileInfo(dir).isDir())
        dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return dir;
}

QString MovieEncoder::outputNote()
{
    return ffmpegPath().isEmpty()
            ? u"ffmpeg not found: the frames are saved as a PNG sequence in a folder."_s
            : u"Encoded as MP4 (H.264) with ffmpeg."_s;
}

bool MovieEncoder::start(const QString &dir, int frames, int fps, const QString &output)
{
    if (m_running || frames < 1)
        return false;
    const QString ffmpeg = ffmpegPath();
    if (!isMovieFile(output) || ffmpeg.isEmpty()) {
        // No encoder: the frames, in the folder chosen.
        QDir().mkpath(output);
        int copied = 0;
        for (int i = 0; i < frames; ++i) {
            const QString name = movie::frameName(i);
            if (QDir(dir).filePath(name) == QDir(output).filePath(name)) {
                ++copied;   // written there already
                continue;
            }
            QFile::remove(QDir(output).filePath(name));
            copied += QFile::copy(QDir(dir).filePath(name), QDir(output).filePath(name));
        }
        const QString note = u"%1 frames saved in %2."_s.arg(copied).arg(QDir::toNativeSeparators(output));
        // Said on the next turn, so a caller connected after start() hears it too.
        QMetaObject::invokeMethod(this, [this, note, copied, frames]() {
            emit finished(copied == frames, copied == frames ? note : note + u" (some could not be copied)"_s);
        }, Qt::QueuedConnection);
        return true;
    }

    m_running = true;
    auto *proc = new QProcess(this);
    m_process = proc;
    connect(proc, &QProcess::finished, this,
            [this, proc, frames, fps, output](int code, QProcess::ExitStatus status) {
        m_running = false;
        const QString err = QString::fromLocal8Bit(proc->readAllStandardError());
        proc->deleteLater();
        if (status != QProcess::NormalExit || code != 0) {
            emit finished(false, u"ffmpeg failed: "_s + err.right(600));
            return;
        }
        emit finished(true, u"Movie saved: %1 (%2 frames at %3 fps)."_s
                                    .arg(QDir::toNativeSeparators(output)).arg(frames).arg(fps));
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;   // the others end with finished()
        m_running = false;
        proc->deleteLater();
        emit finished(false, u"ffmpeg could not be started."_s);
    });
    proc->start(ffmpeg, movie::ffmpegArguments(dir, fps, output));   // arguments, no shell
    return true;
}

void MovieEncoder::cancel()
{
    if (!m_process)
        return;
    QProcess *proc = m_process;
    proc->disconnect(this);
    // Asked to stop, then killed, and waited for: the process is reaped before its output
    // folder goes away and before the QProcess is destroyed (a QProcess destroyed while its
    // process runs warns and leaves it behind). A process that has not started yet is waited
    // for first, as kill() has nothing to signal before.
    if (proc->state() == QProcess::Starting)
        proc->waitForStarted(2000);
    const bool wasRunning = proc->state() != QProcess::NotRunning;
    if (wasRunning) {
        proc->terminate();
        if (!proc->waitForFinished(500)) {
            proc->kill();
            proc->waitForFinished(3000);
        }
    }
    m_process.clear();
    // A process that was running is deleted here, not later: a delayed delete could meet it
    // still running. One that has ended is the caller's, maybe inside its finished signal.
    if (wasRunning && proc->state() == QProcess::NotRunning)
        delete proc;
    else
        proc->deleteLater();
    m_running = false;
}

} // namespace visivo
