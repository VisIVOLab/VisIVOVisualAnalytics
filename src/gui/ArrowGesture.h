#ifndef ArrowGesture_h
#define ArrowGesture_h

// ArrowGesture.h
// The two ways to place an arrow annotation (#891): press at the tip, drag and
// release at the label, or click the tip and then click the label. The press that
// sets the tip cannot tell which it is; the button release says: a release away
// from the press ends a drag and puts the label there, a release on the spot was a
// click and the label waits for the next one.
//
// Pure C++, header-only, unit-tested without a window (tests/test_arrow_gesture.cpp).

#include <cstdlib>

namespace visivo::annot {

/// How far, in screen pixels, a release must be from the press to count as a drag
/// (a hand on a trackpad moves a pixel or two while it clicks).
constexpr int kDragPixels = 6;

/// Whether a button that went down at (@p x0, @p y0) and up at (@p x1, @p y1) was dragged.
/// Also the smallest region a drag draws, in both viewers.
inline bool isDrag(int x0, int y0, int x1, int y1)
{
    return std::abs(x1 - x0) >= kDragPixels || std::abs(y1 - y0) >= kDragPixels;
}

class ArrowGesture
{
public:
    /// The press that set the tip, at screen position (@p x, @p y).
    void tipPressed(int x, int y)
    {
        m_armed = true;
        m_x = x;
        m_y = y;
    }

    /// True while the button of the tip press has not been released.
    bool buttonHeld() const { return m_armed; }

    /// The button went up at (@p x, @p y). True when it ends a drag that began at the
    /// tip, so the arrow is finished here; false for a click (the label is still to be
    /// clicked) and for any release that did not follow a tip press. Either way the
    /// tip press is spent.
    bool releaseEndsDrag(int x, int y)
    {
        if (!m_armed)
            return false;
        m_armed = false;
        return isDrag(m_x, m_y, x, y);
    }

    void reset() { m_armed = false; }

private:
    bool m_armed{ false };
    int m_x{ 0 };
    int m_y{ 0 };
};

}   // namespace visivo::annot

#endif   // ArrowGesture_h
