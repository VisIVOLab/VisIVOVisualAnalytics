#pragma once

// The encoder of every movie (issue #54): a folder of frames (frame_00000.png,
// ...) becomes an H.264 MP4 with ffmpeg, in the background, or stays a PNG
// sequence in a folder when there is no ffmpeg or the output is not an .mp4.
// The cube viewer's export (MovieExporter) and the ray-traced stills and movies
// (RaytraceOutput) both end here, so they find ffmpeg the same way, encode the
// same way and say the same things.

#include <QObject>
#include <QPointer>
#include <QString>

class QProcess;

namespace visivo {

class MovieEncoder : public QObject
{
    Q_OBJECT

public:
    explicit MovieEncoder(QObject *parent = nullptr);
    ~MovieEncoder() override;

    /// The ffmpeg to run, or empty. An application started from the Finder has
    /// a short PATH: Homebrew's and MacPorts' folders are looked in too.
    static QString ffmpegPath();
    /// True when `output` is a file the encoder makes (it ends in .mp4).
    static bool isMovieFile(const QString &output);
    /// The folder a save dialog opens in for a movie or its frames: the
    /// Movies folder, else Documents. The cube and the ray-traced movies share it.
    static QString defaultFolder();
    /// One line for a dialog: what a movie becomes on this machine.
    static QString outputNote();

    /// Encodes `frames` frames of `dir` at `fps` into `output`: an .mp4 file
    /// when ffmpeg is there, else the frames are copied into the folder
    /// `output` names. The answer is `finished`. Refused while one is going on.
    bool start(const QString &dir, int frames, int fps, const QString &output);
    /// Stops the encoding; nothing is said and the output is left as it is.
    void cancel();
    bool running() const { return m_running; }

signals:
    /// `message` is what to tell the user, a failure's reason when `ok` is false.
    void finished(bool ok, const QString &message);

private:
    QPointer<QProcess> m_process;
    bool m_running{ false };
};

} // namespace visivo
