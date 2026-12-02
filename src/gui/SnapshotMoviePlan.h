#pragma once

// A movie over the outputs of a simulation (issue #395): which outputs it
// uses, how many frames each gets, and which output and how far along the
// movie a frame is. Pure scheduling on the series the particle window's
// snapshot timeline already holds (SnapshotTimelineSteps.h), so the rules can
// be tested; SnapshotMovie opens the outputs and renders the frames.

#include "MoviePlan.h"
#include "SnapshotTimelineSteps.h"

#include <QVector>

#include <algorithm>

namespace visivo::simmovie {

/// The outputs of a series that a movie from @p first to @p last (indices, both
/// included; -1 for an end of the series) can use, in order: those that can be
/// opened with the particle type shown. An output that is still being written,
/// or does not open, is left out, so a run in progress is filmed up to its newest
/// whole output.
inline QVector<int> usableOutputs(const QVector<bool> &openable, int count, int first, int last)
{
    QVector<int> out;
    if (count < 1)
        return out;
    const int from = std::clamp(first < 0 ? 0 : first, 0, count - 1);
    const int to = std::clamp(last < 0 ? count - 1 : last, 0, count - 1);
    for (int k = std::min(from, to); k <= std::max(from, to); ++k)
        if (SnapshotTimelineSteps::outputAvailable(openable, k))
            out.append(k);
    return out;
}

/// How many frames an output gets when it is on screen @p secondsPerOutput at
/// @p fps, at least one.
inline int framesPerOutput(double secondsPerOutput, int fps)
{
    return movie::frameCount(secondsPerOutput, fps);
}

/// The frames of a movie: each output of @c outputs for @c perOutput frames, in
/// order. The camera moves over the whole movie, so a frame also knows how far
/// along it is.
struct Schedule
{
    QVector<int> outputs;   ///< indices into the series
    int perOutput = 1;

    int frames() const { return static_cast<int>(outputs.size()) * std::max(1, perOutput); }

    /// The index in the series of the output frame @p frame shows; -1 outside.
    int outputOf(int frame) const
    {
        if (frame < 0 || frame >= frames())
            return -1;
        return outputs.at(frame / std::max(1, perOutput));
    }
    /// 0-based position of the frame within its output's frames.
    int subFrame(int frame) const { return frame % std::max(1, perOutput); }
    /// A new output opens at this frame.
    bool opensOutput(int frame) const { return frame >= 0 && frame < frames() && subFrame(frame) == 0; }
    /// How far along the movie the frame is: 0 for the first, 1 for the last.
    double fraction(int frame) const
    {
        const int n = frames();
        return n > 1 ? std::clamp(double(frame) / (n - 1), 0.0, 1.0) : 0.0;
    }
};

inline Schedule schedule(const QVector<int> &outputs, int perOutput)
{
    return Schedule{ outputs, std::max(1, perOutput) };
}

} // namespace visivo::simmovie
