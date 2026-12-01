#pragma once

// Movie export (issue #54): what a movie is, as pure logic with no widgets, no
// VTK and no GL, so the size, framing and progress rules can be unit-tested.
//
// Every movie of the application goes through these rules: the cube viewer's
// channel scan and orbit (MovieExporter), and the ray-traced stills and movies
// the backend renders (RaytraceOutput). A movie is `frames` pictures of a size
// chosen apart from the window that shows the view, written one by one and
// encoded at the end; the driver that renders them is MovieExporter, the encoder
// is MovieEncoder.

#include "gui/RenderExportPlan.h"

#include <QList>
#include <QRect>
#include <QSize>
#include <QString>

#include <algorithm>
#include <cmath>

namespace visivo::movie {

/// A size offered in the choosers, named as people name it.
struct SizePreset
{
    QString label;
    QSize size;
};

/// 720p, 1080p, 4K, 8K and a square one. The cube viewer reads a picture back
/// from its own render window in tiles, which makes 8K slow there; the choice is
/// the user's.
inline const QList<SizePreset> &presets()
{
    static const QList<SizePreset> list{
        { QStringLiteral("720p (1280 × 720)"), QSize(1280, 720) },
        { QStringLiteral("1080p (1920 × 1080)"), QSize(1920, 1080) },
        { QStringLiteral("4K (3840 × 2160)"), QSize(3840, 2160) },
        { QStringLiteral("8K (7680 × 4320)"), QSize(7680, 4320) },
        { QStringLiteral("Square (2048 × 2048)"), QSize(2048, 2048) },
    };
    return list;
}

/// The size with both sides even: H.264 in yuv420p cannot code an odd one.
inline QSize evenSize(const QSize &size)
{
    return { size.width() + (size.width() & 1), size.height() + (size.height() & 1) };
}

/// Why a movie cannot have frames of `size`, or an empty text when it can.
inline QString sizeProblem(const QSize &size)
{
    return renderexport::sizeProblem(size);
}

/// How a picture of another shape than the view's is read back from the view
/// without a distortion and without resizing the window.
///
/// The camera frames a scene for the window's shape. A frame of another shape
/// shows the same scene when the camera's field is widened by `fieldScale` (the
/// view angle, or the parallel scale), the window is read back in `tiles` x
/// `tiles` tiles, and the part of `rendered` that has the frame's shape (`crop`,
/// centred) is scaled to the frame's size.
struct Fit
{
    double fieldScale = 1.0;
    int tiles = 1;
    QSize rendered;
    QRect crop;
};

/// The Fit of a frame of `out` pixels read from a view of `view` pixels; empty
/// (tiles 0) when either has no size.
inline Fit coverFit(const QSize &view, const QSize &out)
{
    Fit fit;
    fit.tiles = 0;
    if (view.width() <= 0 || view.height() <= 0 || out.width() <= 0 || out.height() <= 0)
        return fit;
    const double viewShape = double(view.width()) / view.height();
    const double outShape = double(out.width()) / out.height();
    fit.fieldScale = std::max(outShape / viewShape, viewShape / outShape);
    fit.tiles = renderexport::tileScale(view, out);
    fit.rendered = view * fit.tiles;
    int w = fit.rendered.width();
    int h = fit.rendered.height();
    if (outShape >= viewShape)
        h = std::max(1, static_cast<int>(std::lround(double(w) / outShape)));
    else
        w = std::max(1, static_cast<int>(std::lround(double(h) * outShape)));
    w = std::min(w, fit.rendered.width());
    h = std::min(h, fit.rendered.height());
    fit.crop = QRect((fit.rendered.width() - w) / 2, (fit.rendered.height() - h) / 2, w, h);
    return fit;
}

/// The camera's view angle (degrees) that frames `fit.fieldScale` times the
/// field of `angle`.
inline double widenedViewAngle(double angle, double fieldScale)
{
    constexpr double kPi = 3.14159265358979323846;
    const double half = std::clamp(angle, 1e-3, 179.0) * kPi / 360.0;
    return 2.0 * std::atan(std::tan(half) * fieldScale) * 180.0 / kPi;
}

/// How many frames `seconds` of a movie at `fps` take, at least one.
inline int frameCount(double seconds, int fps)
{
    return std::max(1, static_cast<int>(std::lround(seconds * std::max(1, fps))));
}

/// The name of frame `index` in a folder of frames; the arguments of the
/// encoder read the same pattern.
inline QString frameName(int index)
{
    return QStringLiteral("frame_%1.png").arg(index, 5, 10, QLatin1Char('0'));
}

/// The encoder's input pattern for a folder of frames.
inline QString framePattern()
{
    return QStringLiteral("frame_%05d.png");
}

/// The arguments of ffmpeg that turn `dir`'s frames into an H.264 MP4 at
/// `output`. Odd sides are padded (yuv420p needs even ones).
inline QStringList ffmpegArguments(const QString &dir, int fps, const QString &output)
{
    return { QStringLiteral("-y"), QStringLiteral("-framerate"), QString::number(std::max(1, fps)),
             QStringLiteral("-i"), dir + QLatin1Char('/') + framePattern(),
             QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-preset"),
             QStringLiteral("slow"), QStringLiteral("-crf"), QStringLiteral("16"),
             QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), QStringLiteral("-vf"),
             QStringLiteral("pad=ceil(iw/2)*2:ceil(ih/2)*2"), QStringLiteral("-movflags"),
             QStringLiteral("+faststart"), output };
}

/// Where a movie is in its life. Rendering the frames, then encoding them, then
/// one of the three ends; an end is final.
class Progress
{
public:
    enum class Phase { Idle, Rendering, Encoding, Done, Cancelled, Failed };

    /// Starts a movie of `frames` frames. Refused (false) while one is going on.
    bool begin(int frames)
    {
        if (active() || frames < 1)
            return false;
        m_phase = Phase::Rendering;
        m_frames = frames;
        m_next = 0;
        m_written = 0;
        m_skipped = 0;
        return true;
    }

    /// The index of the frame to render next; `frames()` once all were asked.
    int next() const { return m_next; }
    bool allAsked() const { return m_phase == Phase::Rendering && m_next >= m_frames; }

    /// Frame `next()` was rendered (written) or skipped; moves to the next.
    /// Ignored unless rendering.
    void frameRendered()
    {
        if (m_phase != Phase::Rendering || m_next >= m_frames)
            return;
        ++m_next;
        ++m_written;
    }
    void frameSkipped()
    {
        if (m_phase != Phase::Rendering || m_next >= m_frames)
            return;
        ++m_next;
        ++m_skipped;
    }

    /// All frames are in: encoding starts. Refused for a movie with no frame
    /// at all (the caller fails it).
    bool startEncoding()
    {
        if (!allAsked() || m_written == 0)
            return false;
        m_phase = Phase::Encoding;
        return true;
    }
    void finish()
    {
        if (m_phase == Phase::Encoding)
            m_phase = Phase::Done;
    }
    void fail()
    {
        if (active())
            m_phase = Phase::Failed;
    }
    /// The user stops it; has no effect once it ended.
    void cancel()
    {
        if (active())
            m_phase = Phase::Cancelled;
    }

    Phase phase() const { return m_phase; }
    bool active() const { return m_phase == Phase::Rendering || m_phase == Phase::Encoding; }
    bool ended() const
    {
        return m_phase == Phase::Done || m_phase == Phase::Cancelled || m_phase == Phase::Failed;
    }
    int frames() const { return m_frames; }
    /// Frames put in the movie (skipped ones are not counted).
    int written() const { return m_written; }
    int skipped() const { return m_skipped; }
    /// 0..1, with the encoding as the last twentieth.
    double fraction() const
    {
        if (m_frames <= 0)
            return 0.0;
        const double rendered = 0.95 * m_next / m_frames;
        switch (m_phase) {
        case Phase::Encoding: return 0.95;
        case Phase::Done: return 1.0;
        default: return rendered;
        }
    }

private:
    Phase m_phase = Phase::Idle;
    int m_frames = 0;
    int m_next = 0;
    int m_written = 0;
    int m_skipped = 0;
};

} // namespace visivo::movie
