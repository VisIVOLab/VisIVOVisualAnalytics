#pragma once

// A movie over the outputs of a run, made in the cube window (issue #826), as pure
// rules: which outputs the movie goes through, what stays fixed from one to the
// next (the colour range), what a frame says about its output, where the picture
// of a view of another shape stands in the frame, and when an output is ready to
// be drawn. The movie itself is the MovieExporter's (one frame per output) and the
// stepping is the window's timeline (VolumeSeries.h); this is what the cube window
// adds between them. No widgets, no VTK: tests/test_series_movie_plan.cpp.

#include "FrameStamp.h"
#include "MomentDisplayRange.h"
#include "PaneVariables.h"
#include "VolumeSeries.h"

#include <QColor>
#include <QImage>
#include <QPainter>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace visivo::seriesmovie {

/// What a frame shows: one of the panes on screen (its slot, 0 to 3), or all of them as
/// laid out.
constexpr int kAllPanes = -1;

/// Whether the colour range of the first output holds for the whole movie (frames
/// that compare), or each output has the range of its own data.
enum class RangePolicy { Fixed, PerOutput };

/// The movies the Export Movie dialog offers.
enum class ExportMode { ChannelScan = 0, CameraOrbit = 1, TimeSeries = 2 };

inline QString modeLabel(ExportMode m)
{
    switch (m) {
    case ExportMode::ChannelScan: return QStringLiteral("Channel scan (2D channel maps)");
    case ExportMode::CameraOrbit: return QStringLiteral("Camera orbit (3D view)");
    case ExportMode::TimeSeries: return QStringLiteral("Time series (outputs of the run)");
    }
    return {};
}

/// The modes that apply to this volume, in the order of the list: a scan needs a spectral axis
/// with more than one channel, a time series needs the outputs of a run; an orbit always.
inline QVector<ExportMode> offeredModes(bool spectralAxis, int channels, bool hasOutputs)
{
    QVector<ExportMode> modes;
    if (spectralAxis && channels > 1)
        modes.append(ExportMode::ChannelScan);
    modes.append(ExportMode::CameraOrbit);
    if (hasOutputs)
        modes.append(ExportMode::TimeSeries);
    return modes;
}

/// The close of a movie that is still alive, one step at a time. The windows of the run come
/// and go while it stops (a step in flight makes a window later, a staged one waits to be
/// shown), so the close is not carried out where it is asked for: it is held, the run is
/// stopped, and when nothing of it is left going every window of the run is closed in one
/// place. One close by the user leaves no window of the run.
struct CloseState
{
    bool closing{ false };    ///< a close was asked for: stop, and close everything at the end
    bool finished{ false };   ///< the windows are being closed: their own closes go through

    /// The user closes a window of the run. True: the close is held (the window is not closed
    /// now). A window the reveal of its replacement closes is not the user's.
    bool hold(bool runAlive, bool yielding)
    {
        if (finished || yielding)
            return false;
        if (!closing && !runAlive)
            return false;
        closing = true;
        return true;
    }
    /// The windows of the run are closed from here on.
    void closeAll() { finished = true; }
    /// A closing run asks for no output (no step back, no step on) and shows no window.
    bool mayStep() const { return !closing; }
    bool mayShowWindow() const { return !closing; }
    /// Everything is closed once the exporter has ended and no step is still being opened.
    bool readyToCloseAll(bool exporterRunning, int stepsInFlight) const
    {
        return closing && !exporterRunning && stepsInFlight == 0;
    }
};

/// Where the mode list starts: the mode used last when it still applies, else the first.
inline int startModeIndex(const QVector<ExportMode> &offered, ExportMode last)
{
    const int at = int(offered.indexOf(last));
    return at >= 0 ? at : 0;
}

/// What the export dialog asks for.
struct Options
{
    QVector<int> outputs;                  ///< positions in the series, in the order of the frames
    int pane = kAllPanes;                  ///< the slot recorded, or kAllPanes
    QString paneKey;                       ///< what that pane showed (paneKey()): each window's pane must show it still
    QStringList allKeys;                   ///< for all panes: what each pane on screen showed, by slot ("0:3d")
    RangePolicy range = RangePolicy::Fixed;
    bool stampTime = true;                 ///< the output's time on the frame
    bool stampOutput = true;               ///< and its number
    bool barStrip = true;                  ///< the 3-D view's colour bars in a strip beside the picture (a 3-D pane)
    QSize frameSize;
    int fps = 15;
    QString output;                        ///< an .mp4, or a folder for a PNG sequence
};

/// The outputs of the movie: positions in the series (0-based), from @p first to
/// @p last (either way round, clamped to the series) every @p stride-th, without
/// the outputs that did not open (@p available, as the timeline marks them).
inline QVector<int> outputs(int count, const QVector<bool> &available, int first, int last,
                            int stride)
{
    QVector<int> list;
    if (count < 1)
        return list;
    first = std::clamp(first, 0, count - 1);
    last = std::clamp(last, 0, count - 1);
    if (first > last)
        std::swap(first, last);
    stride = std::max(1, stride);
    for (int k = first; k <= last; k += stride)
        if (k >= available.size() || available.at(k))
            list.append(k);
    return list;
}

/// The colour range the movie's frames use. A fixed range is the one the view shows
/// when the movie starts: the volume's, typed or found, and the slice's, locked, so
/// every output is drawn over them (the carry of a step keeps what is locked). Each
/// output's own range is what the data of that output gives: nothing is locked.
/// A range that is not one (empty or inverted: nothing loaded yet) is left to the
/// output.
inline void applyRangePolicy(volseries::View &view, RangePolicy policy)
{
    const bool fixed = policy == RangePolicy::Fixed;
    view.volumeRangeFixed = fixed && view.volumeRange[1] > view.volumeRange[0];
    view.sliceRangeLocked = fixed && view.sliceRange[1] > view.sliceRange[0];
}

/// The colour range of a pane that shows a variable of the run, for the frames of a movie
/// (the variables' looks are kept by name from output to output, a range only when it was
/// chosen): a fixed range is the one the pane shows now, for every output; each output's
/// own range is no range kept. A pane range that is not one is left to the output.
inline void applyVariableRange(visivo::panevars::Looks &looks, const QString &name, double lo,
                               double hi, RangePolicy policy)
{
    if (name.isEmpty())
        return;
    if (policy == RangePolicy::PerOutput) {
        looks.dropRange(name);
        return;
    }
    if (!visivo::momentrange::rangeAcceptable(lo, hi))
        return;
    visivo::panevars::Look look = looks.lookOf(name).value_or(visivo::panevars::Look());
    look.hasRange = true;
    look.lo = lo;
    look.hi = hi;
    looks.remember(name, look);
}

/// What the frame of output @p k says: its time (in the units the window shows) and
/// its number, as the simulation movies' frames do (FrameStamp, drawn by
/// paintRaytraceOverlay). Each is left out when not asked for, and the time when the
/// output has none.
inline stamp::FrameStamp stampFor(const volseries::Series &series, int k,
                                  const units::PhysicalUnits &units, bool physical,
                                  bool withTime, bool withOutput)
{
    stamp::FrameStamp s;
    if (withOutput && k >= 0 && k < series.numbers.size())
        s.title = QStringLiteral("Output %1").arg(series.numbers.at(k));
    if (withTime && k >= 0 && k < series.times.size()) {
        s.date = volseries::timeText(units, series.times.at(k), physical);
        s.showDate = !s.date.isEmpty();
    }
    return s;
}

/// What a pane shows, as a key that is the same in every output's window: the fixed views by
/// name, a variable of the run by its name. Empty for a view the movie cannot follow (a
/// product of the session, which a step does not carry to the next window).
inline QString paneKey(const QString &fixedView, const QString &variable)
{
    if (!variable.isEmpty())
        return QStringLiteral("var:") + variable;
    return fixedView;
}

/// The stamp as one line ("Output 63   t = 6300 (code units)"): in the band above the
/// picture it needs one line of room, not two.
inline QString stampLine(const stamp::FrameStamp &s)
{
    QStringList parts;
    if (!s.title.isEmpty())
        parts << s.title;
    if (!s.date.isEmpty())
        parts << s.date;
    return parts.join(QStringLiteral("   "));
}

/// The height of the band the stamp stands in, above the picture, in a frame of
/// @p frameHeight pixels: 0 without a stamp. The text is sized by the frame's height
/// as the simulation movies' (FrameStamp, paintRaytraceOverlay: height / 36, at least 8
/// pixels), and the band holds one line of it with its margin, so the stamp is never over
/// the picture, its axes or its bars. Even, as a frame is.
inline int bandHeight(int frameHeight, bool stamped)
{
    if (!stamped || frameHeight < 1)
        return 0;
    const double unit = std::max(8.0, frameHeight / 36.0);
    // Never more than a quarter of the frame: a very small frame has a band that clips its
    // text rather than a picture with no height.
    const int band = std::min(static_cast<int>(std::ceil(2.5 * unit)), frameHeight / 4);
    return band - (band & 1);
}

/// Where a picture of @p source pixels is drawn in a frame of @p frame: as large as
/// it goes without a distortion, centred (a view of another shape than the frame's
/// gets bands, not a stretched picture). Empty for a picture or a frame with no size.
inline QRect fitRect(const QSize &source, const QSize &frame)
{
    if (source.width() < 1 || source.height() < 1 || frame.width() < 1 || frame.height() < 1)
        return {};
    const QSize fitted = source.scaled(frame, Qt::KeepAspectRatio);
    return QRect(QPoint((frame.width() - fitted.width()) / 2,
                        (frame.height() - fitted.height()) / 2),
                 fitted);
}

/// @p picture in a frame of @p frame over @p background, as fitRect places it; a
/// picture already of the frame's size is the frame.
inline QImage letterbox(const QImage &picture, const QSize &frame, const QColor &background)
{
    if (picture.isNull() || frame.width() < 1 || frame.height() < 1)
        return QImage();
    if (picture.size() == frame)
        return picture;
    QImage out(frame, QImage::Format_RGB32);
    out.fill(background);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(fitRect(picture.size(), frame), picture);
    painter.end();
    return out;
}

/// What the window says of an output it has stepped to, for deciding whether a frame
/// may be drawn.
struct Readiness
{
    bool shown = false;          ///< the window has taken its place (no longer hidden behind the old one)
    bool idle = false;           ///< nothing is loading or waiting to be applied (the timeline's busy reason is empty)
    bool viewKept = true;        ///< the view of the output before was taken over (the same grid)
    bool streamed = false;       ///< the picture is the server's stream
    bool continuous = false;     ///< the server sends frames all the time (else only when the scene changes)
    quint64 framesSince = 0;     ///< streamed frames that have arrived since the window was made
    qint64 sinceViewCommandMs = -1;   ///< how long ago the last view command went (-1: none)
    qint64 sinceFrameMs = -1;         ///< how long ago the last frame came (-1: none)
};

/// How long the view and its stream must have been quiet before the stream's picture
/// is the output's and not the one before, and how many frames a continuous stream
/// must have sent.
constexpr qint64 kStreamQuietMs = 700;
constexpr quint64 kStreamFrames = 3;

/// Whether the output is loaded and drawn: shown, nothing loading, and, for a view
/// drawn on the server, its stream has settled. The server sends a frame only when
/// the scene changes (and never asks to be asked for one again), so a settled view
/// is no more frames: it is a first frame that has come, no view command for a while,
/// and no frame for a while. A stream that sends frames all the time has no such
/// silence; it has sent a few since the last command instead.
inline bool readyForFrame(const Readiness &r)
{
    if (!r.shown || !r.idle)
        return false;
    if (!r.streamed)
        return true;
    if (r.framesSince < 1)
        return false;
    if (r.sinceViewCommandMs >= 0 && r.sinceViewCommandMs < kStreamQuietMs)
        return false;
    if (r.continuous)
        return r.framesSince >= kStreamFrames;
    return r.sinceFrameMs < 0 || r.sinceFrameMs >= kStreamQuietMs;
}

/// How long a frame waits for its output before it is skipped: an output that
/// loads for longer than this is a failure, not a slow step.
constexpr qint64 kGiveUpMs = 180000;

} // namespace visivo::seriesmovie
