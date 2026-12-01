#pragma once

// Movie export driver (issue #54): renders a movie's frames one by one without
// holding the GUI up, writes them in the background, encodes them (MovieEncoder)
// and reports progress. It is the one path a viewer records a movie with; what a
// frame shows is the viewer's own affair (a Job::frame callback), so a camera
// path, a fly-to or a sequence of simulation snapshots (issue #395) is a new
// callback, not a new exporter.
//
// How it stays out of the way: a frame is asked for in its own turn of the event
// loop (so the window answers the user between frames, and a frame is as long as
// one redraw of the view), the PNG of a frame is written and the movie is
// encoded on other threads, and at most a few frames wait to be written so a 4K
// movie does not fill the memory. The callbacks run on the GUI thread; whatever
// renders on the GPU has to.

#include "MoviePlan.h"

#include <QFutureWatcher>
#include <QImage>
#include <QList>
#include <QObject>
#include <QSize>
#include <QString>

#include <functional>
#include <memory>

class QTemporaryDir;

namespace visivo {

class MovieEncoder;

class MovieExporter : public QObject
{
    Q_OBJECT

public:
    /// The picture of one frame, given when it is ready: at once or later (a
    /// frame that waits for data from the backend). A null image skips the
    /// frame (the movie has no gap for it). Called once; later calls, and any
    /// call after the export was cancelled, are ignored.
    using FrameDone = std::function<void(const QImage &frame)>;

    struct Job
    {
        /// Number of frames asked for, the rate they play at, and their size
        /// (a frame of another size is scaled to it).
        int frames = 0;
        int fps = 30;
        QSize size;
        /// An .mp4 file (needs ffmpeg), or a folder for a PNG sequence.
        QString output;
        /// Called before the first frame: take what the frames need (a copy of
        /// the camera, a pause of the refinement). Return false, with a reason,
        /// to refuse the movie.
        std::function<bool(QString *why)> begin;
        /// Asks for frame `index` (0-based, in order). Required.
        std::function<void(int index, FrameDone done)> frame;
        /// Called once, when no frame will be asked for any more, whether the
        /// movie was completed, cancelled or failed: put back what `begin` took.
        std::function<void()> end;
    };

    explicit MovieExporter(QObject *parent = nullptr);
    /// Stops without calling the job's callbacks: the viewer that owns them may
    /// be gone. A viewer cancels explicitly (cancel()) before it is destroyed.
    ~MovieExporter() override;

    /// The file ffmpeg writes before it is renamed to `output` (an .mp4).
    static QString partPathFor(const QString &output);

    /// Starts `job`. False, with a reason, when one is already running or the
    /// job is not one (no frames, no size, a size that cannot be rendered, no
    /// ffmpeg for an .mp4, a folder that cannot be made).
    bool start(Job job, QString *why);
    /// Stops the movie: no further frame is asked for, nothing is encoded and
    /// the frames written are removed (a PNG sequence in a folder of the user's
    /// is left as written). `finished` is raised with `cancelled`.
    void cancel();
    bool running() const { return m_progress.active(); }
    const movie::Progress &progress() const { return m_progress; }

signals:
    /// `text` says what is going on ("Rendering frame 3 of 120 ...").
    void progressed(double fraction, const QString &text);
    /// The movie ended: `ok` when it was written, `cancelled` when the user
    /// stopped it; `message` is for the status bar or a dialog.
    void finished(bool ok, bool cancelled, const QString &message);

private:
    void askNext();
    void gotFrame(quint64 generation, const QImage &frame);
    void write(const QImage &frame, int number);
    void writeEnded(bool ok, int number);
    void framesOver();
    void encode();
    void conclude(bool ok, const QString &message);
    void stopWriters();
    void discardOutput();
    void callEnd();

    movie::Progress m_progress;
    Job m_job;
    quint64 m_generation{ 0 };
    bool m_endCalled{ true };
    bool m_asking{ false };       ///< a frame was asked for and has not answered
    bool m_framesDone{ false };   ///< all asked and answered; writes may be pending
    int m_nextNumber{ 0 };        ///< the file number of the next frame written
    QString m_partPath;           ///< the movie while ffmpeg writes it; renamed over the output at the end
    bool m_toTemp{ false };       ///< frames go to a temporary folder to be encoded
    QString m_framesDir;
    std::unique_ptr<QTemporaryDir> m_temp;
    QList<QFutureWatcher<bool> *> m_writers;   ///< the writes going on
    MovieEncoder *m_encoder{ nullptr };
};

} // namespace visivo
