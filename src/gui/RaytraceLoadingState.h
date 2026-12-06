#ifndef RAYTRACELOADINGSTATE_H
#define RAYTRACELOADINGSTATE_H

// What the ray-traced view says while it prepares its data (RaytraceViewport,
// issue #447). Widget-free, so the rules can be unit-tested.
//
// Before anything is on screen the view is black, which looks like a failed
// render: a cover over the whole view says what is happening. Once a frame is
// on screen it stays a valid view while new data is fetched (a radius or a
// filter changed: some 30 s for 3.66 M particles over a tunnel), so the view
// keeps its frame and the mouse, and a small badge in a corner says the same.
// An error ends the spinner either way; it is never left running.

#include <algorithm>

namespace visivo {

class RaytraceLoadingState
{
public:
    enum class Show { Nothing, Cover, Badge };

    /// A fetch (or the backend's frame in place of the GPU view) started.
    void begin()
    {
        m_busy = true;
        m_error = false;
    }
    /// A frame is on screen: the GPU view's first after new data, the
    /// backend's frame, or a still. ``fetching``: another fetch is still in
    /// flight (the frame is of earlier data, painted after that fetch began,
    /// or a still shown meanwhile), so the wait it shows goes on.
    void frameShown(bool fetching = false)
    {
        m_hasFrame = true;
        if (fetching)
            return;
        m_busy = false;
        m_error = false;
    }
    /// What is on screen is no frame any more (the GPU view could not start
    /// and the backend's frame has not come yet).
    void frameLost() { m_hasFrame = false; }
    /// The fetch was superseded by settings the frame on screen already
    /// shows: nothing to wait for.
    void finish()
    {
        m_busy = false;
        m_error = false;
    }
    /// The fetch failed: said, without a spinner.
    void fail()
    {
        m_busy = false;
        m_error = true;
    }

    bool busy() const { return m_busy; }
    bool error() const { return m_error; }
    bool hasFrame() const { return m_hasFrame; }

    Show show() const
    {
        if (!m_busy && !m_error)
            return Show::Nothing;
        return m_hasFrame ? Show::Badge : Show::Cover;
    }

private:
    bool m_hasFrame{ false };
    bool m_busy{ false };
    bool m_error{ false };
};

/// Whether the picture has to be drawn again for a view resized from `oldW`x`oldH` to
/// `w`x`h` (#734): the picture is made for the view's size, so one that changes size, also
/// by a sibling's width (the strip beside it changing form), is not left stretched or
/// letterboxed at the old aspect. The first size (an old one of none) is the view's own
/// first draw, not a change.
inline bool pictureNeedsRedraw(int oldW, int oldH, int w, int h)
{
    return oldW > 0 && oldH > 0 && w > 0 && h > 0 && (oldW != w || oldH != h);
}

/// A still or a movie frame in the view's shape (the Size entry "The view's shape"): `width`
/// pixels wide, as tall as the view's aspect says, even (an encoder needs it) and within what
/// the backend renders. A view with no area yet reads as 16:9.
inline void viewShapeSize(int viewW, int viewH, int width, int *outW, int *outH)
{
    const int height = viewW > 0 && viewH > 0 ? width * viewH / viewW : width * 9 / 16;
    *outW = width;
    *outH = std::clamp(height & ~1, 16, 8192);
}

/// The share of the view's box a picture of `stillW`x`stillH` fills when it is shown whole in
/// a box of `viewW`x`viewH` (aspect kept, so the rest is black): 1 for the view's own shape.
/// A still in another shape (the 16:9 of the default size in a narrow pane) fills less, and the
/// pane's picture looks smaller than it was (#738); 0 when either size is unknown.
inline double stillFillOfView(int stillW, int stillH, int viewW, int viewH)
{
    if (stillW <= 0 || stillH <= 0 || viewW <= 0 || viewH <= 0)
        return 0.0;
    const double still = double(stillW) / stillH, view = double(viewW) / viewH;
    return still < view ? still / view : view / still;
}

/// Whether the still on screen is smaller than its box enough to say why (a few percent is
/// rounding, not a letterbox).
inline bool stillLetterboxed(int stillW, int stillH, int viewW, int viewH)
{
    const double fill = stillFillOfView(stillW, stillH, viewW, viewH);
    return fill > 0.0 && fill < 0.95;
}

} // namespace visivo

#endif // RAYTRACELOADINGSTATE_H
