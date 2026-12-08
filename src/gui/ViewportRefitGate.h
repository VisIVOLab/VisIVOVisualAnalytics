#pragma once

// ViewportRefitGate.h
// When a 2-D pane that letterboxes its image into a gutter must fit it again.
//
// The Qt resize of a pane's widget reaches the window before its render window
// has adopted the new size (the GL surface is resized at the next paint), so a
// fit run from the resize event reads the old size and finds "nothing changed".
// The frame that follows then draws the axes for the new size around an image
// still placed for the old one. The render window's own frame is the one place
// that always carries the size it really drew, so the pane compares that with
// the size of its last fit and asks for one more fit when they differ.
//
// Widget-free, so the rule can be unit-tested.

#include <array>

namespace visivo {

class ViewportRefitGate
{
public:
    /// True once for each new viewport size that the last fit did not use.
    /// @p drawn is the size the render window drew, @p fitted the size the last
    /// successful fit used ({-1,-1} when none). A fit that could not be done
    /// (no data yet, pane too small) leaves @p fitted behind, so the size just
    /// asked for is remembered and not asked again on every frame.
    bool shouldRefit(const std::array<int, 2> &drawn, const std::array<int, 2> &fitted)
    {
        if (drawn[0] <= 0 || drawn[1] <= 0)
            return false;   // hidden or not laid out yet
        if (drawn == fitted) {
            m_asked = { -1, -1 };
            return false;
        }
        if (drawn == m_asked)
            return false;
        m_asked = drawn;
        return true;
    }

    /// Whether a slice that has just arrived must be framed again: its frame (the full width
    /// and height of the plane and the axis it cuts) is not the one framed last. A channel of
    /// the same cube has the same frame, so the zoom and pan the user has stay; a resize, the
    /// layout button and an explicit fit reach their own fit, which does not ask this.
    /// @p framed is {-1,-1,-1} before the first fit, @p now an invalid frame (no size) never fits.
    static bool newFrameNeedsFit(const std::array<int, 3> &framed, const std::array<int, 3> &now)
    {
        return now[0] > 0 && now[1] > 0 && now != framed;
    }

    /// Forget what was asked (a new image replaces the old one).
    void reset() { m_asked = { -1, -1 }; }

private:
    std::array<int, 2> m_asked{ -1, -1 };
};

} // namespace visivo
