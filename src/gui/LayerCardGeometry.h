#ifndef LayerCardGeometry_h
#define LayerCardGeometry_h

// LayerCardGeometry.h
// Where the pieces of a layer card sit inside its row.
//
// Separated from the delegate that draws them, and written in terms of QRect
// alone, so the arithmetic can be checked without a window: the two things that
// go wrong here are a click target that does not cover what it looks like it
// covers, and a gradient strip that turns inside-out when the dock is dragged
// narrow — neither of which is visible in a screenshot of the default width.

#include <QRect>

#include <algorithm>
#include <utility>

namespace visivo {

/// Fixed metrics of one card, in device-independent pixels.
struct LayerCardMetrics
{
    int height{ 52 };
    int paddingX{ 10 };
    int paddingY{ 7 };
    int boxSide{ 14 };
    int stripHeight{ 9 };
    int gap{ 8 };
    /// The strip never shrinks below this, however narrow the dock gets: a
    /// gradient two pixels wide says nothing, and a negative width is a
    /// QPainter warning per repaint.
    int minimumStripWidth{ 24 };
};

/// The visibility box at the left of the row.
inline QRect layerCheckboxRect(const QRect &row, const LayerCardMetrics &m = {})
{
    return QRect(row.left() + m.paddingX, row.top() + m.paddingY + 1, m.boxSide, m.boxSide);
}

/// What a click has to land in to toggle visibility — the whole left gutter,
/// not just the 14 px box, which is a small target for a pointer.
inline QRect layerVisibilityHitRect(const QRect &row, const LayerCardMetrics &m = {})
{
    QRect hit = layerCheckboxRect(row, m);
    hit.adjust(-m.paddingX, -m.paddingY, m.gap / 2, m.paddingY);
    return hit;
}

/// The remove button (x) at the right end of the first row, on a card that has one.
inline QRect layerRemoveRect(const QRect &card, const LayerCardMetrics &m = {})
{
    return QRect(card.right() - m.paddingX - m.boxSide + 1, card.top() + m.paddingY + 1,
                 m.boxSide, m.boxSide);
}

/// The room the remove button takes at the right edge, for what sits left of it
/// (the tag, the Blend tick, the name).
inline int layerRemoveReserve(const LayerCardMetrics &m = {})
{
    return m.boxSide + m.gap;
}

/// What a click has to land in to remove the layer: the button with some slack,
/// as the visibility box has, but not into the name beside it.
inline QRect layerRemoveHitRect(const QRect &card, const LayerCardMetrics &m = {})
{
    QRect hit = layerRemoveRect(card, m);
    hit.adjust(-m.gap / 2, -m.paddingY, m.paddingX, m.paddingY);
    return hit;
}

/// The Blend tick on the first row, left of the "base" tag: the box, then its
/// word, as one click target (the word is a tick's label, so clicking it
/// ticks). @p reservedRight is the width the tag already takes at the right
/// edge, @p labelWidth that of the word. The box is the left @c boxSide pixels.
inline QRect layerBlendRect(const QRect &card, int reservedRight, int labelWidth,
                            const LayerCardMetrics &m = {})
{
    const int width = m.boxSide + m.gap / 2 + labelWidth;
    const int right = card.right() - m.paddingX - reservedRight;
    return QRect(right - width + 1, card.top() + m.paddingY + 1, width, m.boxSide);
}

/// The two side chips of a Swipe on the first row, in the place the Blend tick has
/// (they replace it while the swipe is on). Each is a little wider than the box so a
/// letter fits; @p reservedRight is the width the tag and the remove button take.
inline std::pair<QRect, QRect> layerSideChipRects(const QRect &card, int reservedRight,
                                                  const LayerCardMetrics &m = {})
{
    const int chipWidth = m.boxSide + 4;
    const int gap = 3;
    const int right = card.right() - m.paddingX - reservedRight;
    const int top = card.top() + m.paddingY + 1;
    const QRect second(right - chipWidth + 1, top, chipWidth, m.boxSide);
    const QRect first(second.left() - gap - chipWidth, top, chipWidth, m.boxSide);
    return { first, second };
}

inline QRect layerBlendBoxRect(const QRect &blend, const LayerCardMetrics &m = {})
{
    return QRect(blend.left(), blend.top(), m.boxSide, m.boxSide);
}

/// The gradient strip, given the room left by the detail text to its right.
inline QRect layerStripRect(const QRect &card, int detailWidth, const LayerCardMetrics &m = {})
{
    const QRect box = layerCheckboxRect(card, m);
    const int left = box.right() + m.gap;
    const int right = card.right() - m.paddingX;
    const int width = std::max(m.minimumStripWidth, right - left - detailWidth);
    return QRect(left, box.bottom() + m.gap, width, m.stripHeight);
}

}   // namespace visivo

#endif   // LayerCardGeometry_h
