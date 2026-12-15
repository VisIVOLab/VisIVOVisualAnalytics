#pragma once
// ImagePanels.h
// The arithmetic of the image viewer's panel layout (issue #48): one window cut
// into 1x2, 2x1 or 2x2 panels that look at the same sky through one camera, each
// panel showing one layer. This decides where each panel sits in the window,
// which panel a point is in, and which layer each panel shows when layers are
// added, removed, dragged or picked, so the window only has to apply it.
// Layers are numbered by ROW, as everywhere in the image window; a panel with no
// layer holds -1. No VTK and no widget, so it is unit-tested.

#include "PaneLayoutModel.h"       // visibleSlots, inLeftColumn: the cube's and particles' grid rules
#include "app/LayerSelection.h"   // rowAfterMove

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace visivo::panels {

/// Rows x columns of panels. OneByOne is the plain window with no panels.
enum class Layout {
    OneByOne,
    OneByTwo,   ///< one row of two panels, side by side
    TwoByOne,   ///< two rows of one panel, stacked
    TwoByTwo
};

inline int rows(Layout layout)
{
    return layout == Layout::TwoByOne || layout == Layout::TwoByTwo ? 2 : 1;
}

inline int columns(Layout layout)
{
    return layout == Layout::OneByTwo || layout == Layout::TwoByTwo ? 2 : 1;
}

inline int panelCount(Layout layout) { return rows(layout) * columns(layout); }

/// A rectangle in fractions of the window, y pointing up (the convention of a VTK
/// viewport).
struct Rect
{
    double x0{ 0.0 }, y0{ 0.0 }, x1{ 1.0 }, y1{ 1.0 };
    bool operator==(const Rect &o) const
    {
        return x0 == o.x0 && y0 == o.y0 && x1 == o.x1 && y1 == o.y1;
    }
};

/// The layout a toolbar choice of @p panes (1, 2 or 4) stands for; two panes are
/// side by side, or one above the other when @p stacked. The same choice as the cube
/// and particle windows make (PaneLayoutModel.h), so the toolbar reads the same.
inline Layout layoutFor(int panes, bool stacked)
{
    switch (visivo::panes::normalisedCount(panes)) {
    case 2:
        return stacked ? Layout::TwoByOne : Layout::OneByTwo;
    case 4:
        return Layout::TwoByTwo;
    default:
        return Layout::OneByOne;
    }
}

inline bool isStacked(Layout layout) { return layout == Layout::TwoByOne; }

/// The grid slot panel @p index sits in, numbered as the cube's and the particle
/// window's grid are (PaneLayoutModel): 0 and 2 in the left column, 1 and 3 in the
/// right one; two panes in slots {0, 1}, or {0, 2} when stacked. Panels are the
/// slots the layout shows, in slot order.
inline int slotOfPanel(Layout layout, int index)
{
    const auto visible = visivo::panes::visibleSlots(panelCount(layout), isStacked(layout));
    int seen = 0;
    for (int slot = 0; slot < visivo::panes::kSlots; ++slot) {
        if (!visible[static_cast<std::size_t>(slot)])
            continue;
        if (seen++ == index)
            return slot;
    }
    return 0;
}

/// The panel that sits in grid slot @p slot, -1 when the layout does not show it.
inline int panelOfSlot(Layout layout, int slot)
{
    for (int i = 0; i < panelCount(layout); ++i)
        if (slotOfPanel(layout, i) == slot)
            return i;
    return -1;
}

/// Panel @p index as its share of the window: the panels of a layout tile it with
/// nothing left over. Where it sits is its grid slot's: the left column holds the
/// slots 0 and 2, the right one 1 and 3, the upper row 0 and 1, the lower 2 and 3.
inline Rect cell(Layout layout, int index)
{
    const int r = rows(layout), c = columns(layout);
    const int slot = slotOfPanel(layout, std::clamp(index, 0, panelCount(layout) - 1));
    const int row = r == 2 ? slot / 2 : 0;
    const int col = c == 2 ? (visivo::panes::inLeftColumn(slot) ? 0 : 1) : 0;
    Rect out;
    out.x0 = static_cast<double>(col) / c;
    out.x1 = static_cast<double>(col + 1) / c;
    out.y1 = 1.0 - static_cast<double>(row) / r;
    out.y0 = 1.0 - static_cast<double>(row + 1) / r;
    return out;
}

/// The viewport of panel @p index in a window @p widthPx by @p heightPx: its
/// cell, pulled in by half of @p gapPx on each edge it shares with another panel,
/// so two panels are @p gapPx apart. The window's own border stays where it is.
inline Rect viewport(Layout layout, int index, int widthPx, int heightPx, int gapPx)
{
    Rect out = cell(layout, index);
    if (widthPx <= 0 || heightPx <= 0 || gapPx <= 0)
        return out;
    const double dx = 0.5 * gapPx / widthPx;
    const double dy = 0.5 * gapPx / heightPx;
    if (out.x0 > 0.0)
        out.x0 += dx;
    if (out.x1 < 1.0)
        out.x1 -= dx;
    if (out.y0 > 0.0)
        out.y0 += dy;
    if (out.y1 < 1.0)
        out.y1 -= dy;
    return out;
}

/// Where a panel's slice stands along the view axis. The overlays the window draws (probe
/// cursor, catalogue markers, regions) are at z = 0, and a slice at z = 0 too that is added to
/// a renderer after them covers them when it is opaque (the base layer; the others are
/// translucent, which only dims them). The stack that draws the layers in the plain view keeps
/// its images behind by passes; a panel draws its slice alone, so it stands this much behind.
inline constexpr double kSliceDepth = -0.01;

/// A rectangle in whole pixels of a widget, y counting DOWN from its top (a Qt
/// geometry), as opposed to the Rect of a VTK viewport.
struct PxRect
{
    int x{ 0 }, y{ 0 }, w{ 0 }, h{ 0 };
    bool operator==(const PxRect &o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

/// @p r in a widget @p widthPx by @p heightPx, rounded to pixels so that two panels that
/// share an edge share the pixel it falls on.
inline PxRect toPixels(const Rect &r, int widthPx, int heightPx)
{
    const int left = static_cast<int>(std::lround(r.x0 * widthPx));
    const int right = static_cast<int>(std::lround(r.x1 * widthPx));
    const int top = static_cast<int>(std::lround((1.0 - r.y1) * heightPx));
    const int bottom = static_cast<int>(std::lround((1.0 - r.y0) * heightPx));
    return { left, top, std::max(0, right - left), std::max(0, bottom - top) };
}

/// The strip a panel's header takes at the top of its @p frame (a viewport of a window
/// @p heightPx tall): the same strip the panes of the cube and the particle window have
/// above their views.
inline Rect headerRect(const Rect &frame, int heightPx, int headerPx)
{
    Rect out = frame;
    out.y0 = heightPx > 0 ? std::max(frame.y0, frame.y1 - static_cast<double>(headerPx) / heightPx)
                          : frame.y0;
    return out;
}

/// What is left of @p frame under its header: where the panel's plot and its colour bar are.
inline Rect bodyRect(const Rect &frame, int heightPx, int headerPx)
{
    Rect out = frame;
    out.y1 = heightPx > 0 ? std::max(frame.y0, frame.y1 - static_cast<double>(headerPx) / heightPx)
                          : frame.y1;
    return out;
}

/// The area the panel's picture is drawn in (the viewport of its renderer): the body of
/// @p frame without the gutter of @p gutterPx on its right, where its colour bar stands.
/// A bar is never drawn over the data, so the plot gives way to it; the gutter never takes
/// more than the body has. The plot moves @p shiftPx to the right inside the gutter's room
/// (never past the frame), so the block [axis labels + picture + bar] is centred in the frame
/// instead of the picture being, with the bar alone at the frame's edge (#846).
inline Rect plotRect(const Rect &frame, int widthPx, int heightPx, int headerPx, int gutterPx,
                     int shiftPx = 0)
{
    Rect out = bodyRect(frame, heightPx, headerPx);
    if (widthPx > 0 && gutterPx > 0) {
        out.x1 = std::max(out.x0, out.x1 - static_cast<double>(gutterPx) / widthPx);
        const double room = std::max(0.0, frame.x1 - out.x1);
        const double shift = std::min(std::clamp(static_cast<double>(shiftPx), 0.0, 0.5 * gutterPx) / widthPx, room);
        out.x0 += shift;
        out.x1 += shift;
    }
    return out;
}

/// The frame of panel @p index in a window @p widthPx by @p heightPx: its viewport, or the
/// whole window when @p maximised is that panel. -1 for @p maximised means none is.
inline Rect frameOf(Layout layout, int index, int widthPx, int heightPx, int gapPx, int maximised)
{
    if (maximised >= 0)
        return { 0.0, 0.0, 1.0, 1.0 };
    return viewport(layout, index, widthPx, heightPx, gapPx);
}

/// Whether panel @p index is on screen: all of them are, unless one is @p maximised.
inline bool panelShown(int index, int maximised) { return maximised < 0 || maximised == index; }

/// Width over height of a rectangle of the window, in pixels.
inline double aspectOf(const Rect &r, int widthPx, int heightPx)
{
    const double h = (r.y1 - r.y0) * heightPx;
    return h > 0.0 ? (r.x1 - r.x0) * widthPx / h : 1.0;
}

/// A sky extent in world units: the part of the plane a camera has to show whole.
struct Extent
{
    double w{ 0.0 }, h{ 0.0 };
};

/// A box of the sky plane in world units; empty when x1 <= x0 or y1 <= y0.
struct Box
{
    double x0{ 0.0 }, x1{ -1.0 }, y0{ 0.0 }, y1{ -1.0 };
    bool empty() const { return !(x1 > x0) || !(y1 > y0); }
};

/// What the plain view showed that a panel's plot has to keep whole, as the size of the box
/// around the camera's focal point (the camera stays on it) that holds it: the pictures'
/// @p picture box, or the part of it the view was zoomed or panned to. The camera stood on
/// (@p fx, @p fy) at half-height @p scale (VTK's parallel scale) over a view of aspect
/// @p viewAspect, so it showed 2 * scale high and 2 * scale * viewAspect wide; the picture
/// inside that is what was shown (ResetCamera stands at the picture's half diagonal, so a plain
/// view shows the picture with a margin that a plot must not keep). A picture not in view, or
/// not known (empty), leaves the view itself.
inline Extent keptExtent(double scale, double viewAspect, double fx, double fy, const Box &picture)
{
    const double hw = scale * viewAspect, hh = scale;
    Box shown{ fx - hw, fx + hw, fy - hh, fy + hh };
    if (!picture.empty()) {
        const Box in{ std::max(shown.x0, picture.x0), std::min(shown.x1, picture.x1),
                      std::max(shown.y0, picture.y0), std::min(shown.y1, picture.y1) };
        if (!in.empty())
            shown = in;
    }
    return { 2.0 * std::max(fx - shown.x0, shown.x1 - fx), 2.0 * std::max(fy - shown.y0, shown.y1 - fy) };
}

/// The room the window's WCS axes take inside a viewport, in pixels: the y labels and title
/// at the left, the x labels and title at the bottom, a little at the top and the right. The
/// axes run along the frame this leaves (vtkWindowImage::wcsGutter), so a picture that is to
/// stay inside them has to be fitted to the frame, not to the whole viewport.
struct Gutter
{
    double left{ 0.0 }, right{ 0.0 }, bottom{ 0.0 }, top{ 0.0 };
};

/// How the camera has to stand for the kept extent to fill the frame of a viewport.
struct Fit
{
    double zoomOut{ 1.0 };   ///< the camera's parallel scale over the scale the extent was measured at
    double shiftX{ 0.0 };    ///< how far the focal point moves from where the kept extent is centred
    double shiftY{ 0.0 };    ///< (world units), so that it is centred on the frame, not the viewport
};

/// The camera that puts @p kept inside the frame of a viewport @p viewportW x @p viewportH
/// pixels (the viewport less @p gutter): as large as the frame's limiting dimension allows,
/// centred on it. A parallel camera maps the viewport's height to twice its parallel scale,
/// so the scale is the one at which the extent's height fills the frame's height or its width
/// fills the frame's width, whichever asks for more; the frame is not centred on the viewport
/// (the gutters differ), so the focal point moves by the offset of the two. A viewport too
/// small for its gutter is fitted whole, as the overlays leave their axes out there.
/// @p startScale is the scale @p kept was measured at.
inline Fit fitInFrame(const Extent &kept, double viewportW, double viewportH, const Gutter &gutter,
                      double startScale)
{
    if (!(kept.w > 0.0) || !(kept.h > 0.0) || !(viewportW > 0.0) || !(viewportH > 0.0)
        || !(startScale > 0.0))
        return {};
    Gutter g = gutter;
    if (viewportW - g.left - g.right < 16.0 || viewportH - g.bottom - g.top < 16.0)
        g = {};
    const double frameW = viewportW - g.left - g.right;
    const double frameH = viewportH - g.bottom - g.top;
    const double scale = std::max(0.5 * viewportH * kept.h / frameH, 0.5 * viewportH * kept.w / frameW);
    // World units per pixel is 2 * scale / viewportH; the frame's centre is off the viewport's.
    const double perPixel = 2.0 * scale / viewportH;
    Fit out;
    out.zoomOut = scale / startScale;
    out.shiftX = -0.5 * (g.left - g.right) * perPixel;
    out.shiftY = -0.5 * (g.bottom - g.top) * perPixel;
    return out;
}

/// Where fitInFrame() leaves the picture in a viewport, in that viewport's pixels (x from the
/// left, y DOWN from the top): the frame's centre plus or minus half the picture's size. The
/// panel's colour bar stands a gap right of it (#846) and is as tall as it (#883).
struct PictureBox
{
    double left{ 0.0 }, right{ 0.0 }, top{ 0.0 }, bottom{ 0.0 };
    /// The frame the axes leave around the picture: the bar never goes past it.
    double frameTop{ 0.0 }, frameBottom{ 0.0 };
};

inline PictureBox pictureBox(const Extent &kept, double viewportW, double viewportH, const Gutter &gutter)
{
    Gutter g = gutter;
    if (viewportW - g.left - g.right < 16.0 || viewportH - g.bottom - g.top < 16.0)
        g = {};
    const double frameW = viewportW - g.left - g.right;
    const double frameH = viewportH - g.bottom - g.top;
    // Not known: the whole frame, as a picture that fills it.
    PictureBox box{ g.left, g.left + frameW, g.top, g.top + frameH, g.top, g.top + frameH };
    if (!(kept.w > 0.0) || !(kept.h > 0.0) || !(frameW > 0.0) || !(frameH > 0.0))
        return box;
    const double perPixel = std::max(kept.h / frameH, kept.w / frameW);
    const double halfW = 0.5 * kept.w / perPixel, halfH = 0.5 * kept.h / perPixel;
    box.left = g.left + 0.5 * frameW - halfW;
    box.right = g.left + 0.5 * frameW + halfW;
    box.top = g.top + 0.5 * frameH - halfH;
    box.bottom = g.top + 0.5 * frameH + halfH;
    return box;
}

/// The x of the right edge of the picture fitInFrame() leaves in a viewport @p viewportW by
/// @p viewportH with @p gutter around it, in that viewport's pixels. The panel's colour bar
/// stands a gap right of it (#846).
inline double pictureRight(const Extent &kept, double viewportW, double viewportH, const Gutter &gutter)
{
    return pictureBox(kept, viewportW, viewportH, gutter).right;
}

/// The least height of a panel's colour bar in logical pixels: a very wide picture is a thin
/// strip, and a bar as short would hold no labels.
inline constexpr int kBarMinPx = 60;

/// The vertical extent a panel's colour bar takes, (top, height) in whole pixels counted down
/// from the top of the widget the bar stands in: the picture's own height, so the bar is level
/// with the image and never runs under the x axis' labels or titles (#883). A picture shorter
/// than kBarMinPx gets a bar of that height, centred on it, kept inside the frame the axes
/// leave. @p plotTop is where the plot's viewport starts in that widget, @p scale the device
/// pixels per logical one (the viewport and its gutter are in device pixels).
inline std::pair<int, int> pictureSpan(const PictureBox &box, double plotTop, double scale)
{
    const double s = scale > 0.0 ? scale : 1.0;
    double top = box.top, bottom = box.bottom;
    const double least = kBarMinPx * s;
    if (bottom - top < least) {
        const double room = box.frameBottom - box.frameTop;
        const double height = std::min(least, std::max(room, bottom - top));
        const double centre = 0.5 * (top + bottom);
        top = std::clamp(centre - 0.5 * height, box.frameTop, std::max(box.frameTop, box.frameBottom - height));
        bottom = top + height;
    }
    const int first = static_cast<int>(std::lround(plotTop + top / s));
    const int last = static_cast<int>(std::lround(plotTop + bottom / s));
    return { first, std::max(1, last - first) };
}

/// The panel that holds the point (@p fx, @p fy), given as fractions of the window
/// with y pointing up; -1 for a point outside the window. On a shared edge the
/// point goes to the panel above and to the right, and the window's own far edge
/// belongs to the last panel on that side, so every point of the window has one.
inline int panelAt(Layout layout, double fx, double fy)
{
    if (!std::isfinite(fx) || !std::isfinite(fy) || fx < 0.0 || fx > 1.0 || fy < 0.0 || fy > 1.0)
        return -1;
    const int r = rows(layout), c = columns(layout);
    const int col = std::min(c - 1, static_cast<int>(fx * c));
    // y counts from the bottom; panels are numbered from the top.
    const int fromBottom = std::min(r - 1, static_cast<int>(fy * r));
    return (r - 1 - fromBottom) * c + col;
}

/// A layer row for each panel.
using Assignment = std::vector<int>;

/// The panels of @p layout with the layers they show, taking over what @p previous
/// had: a panel that stays keeps its layer; a panel that is new shows the first
/// layer no panel shows yet, or none when every layer is on screen. A layer that
/// is not among the @p layerCount rows any more is dropped first.
inline Assignment fitted(const Assignment &previous, Layout layout, int layerCount)
{
    const int count = panelCount(layout);
    Assignment out(static_cast<std::size_t>(count), -1);
    for (int i = 0; i < count && i < static_cast<int>(previous.size()); ++i)
        out[static_cast<std::size_t>(i)] = previous[static_cast<std::size_t>(i)] < layerCount
                ? previous[static_cast<std::size_t>(i)]
                : -1;
    for (int &slot : out) {
        if (slot >= 0)
            continue;
        for (int row = 0; row < layerCount; ++row) {
            if (std::find(out.begin(), out.end(), row) == out.end()) {
                slot = row;
                break;
            }
        }
    }
    return out;
}

/// The panel that shows @p row, -1 when none does.
inline int panelOfRow(const Assignment &assignment, int row)
{
    const auto it = std::find(assignment.begin(), assignment.end(), row);
    return it == assignment.end() || row < 0 ? -1 : static_cast<int>(it - assignment.begin());
}

/// Panel @p panel takes layer @p row. A layer is on one panel at a time: when
/// another panel had it, the two exchange layers (the same rule as Swipe's pair),
/// so choosing never leaves a panel empty by accident. A row of -1 empties the panel.
inline Assignment withPanel(Assignment assignment, int panel, int row)
{
    if (panel < 0 || panel >= static_cast<int>(assignment.size()))
        return assignment;
    const int other = panelOfRow(assignment, row);
    if (other >= 0 && other != panel)
        assignment[static_cast<std::size_t>(other)] = assignment[static_cast<std::size_t>(panel)];
    assignment[static_cast<std::size_t>(panel)] = row;
    return assignment;
}

/// After a layer was inserted at @p row: the rows from it on move down by one,
/// and the new layer goes on the first panel that has none, if any.
inline Assignment afterInsert(Assignment assignment, int row)
{
    for (int &slot : assignment)
        if (slot >= row)
            ++slot;
    for (int &slot : assignment) {
        if (slot < 0) {
            slot = row;
            break;
        }
    }
    return assignment;
}

/// After the layer at @p row was removed, @p layerCount layers being left: the
/// rows below it move up, and the panel that showed it takes the first layer no
/// panel shows, or goes empty.
inline Assignment afterRemoval(Assignment assignment, int row, int layerCount)
{
    for (int &slot : assignment) {
        if (slot == row)
            slot = -1;
        else if (slot > row)
            --slot;
    }
    for (int &slot : assignment) {
        if (slot >= 0)
            continue;
        for (int candidate = 0; candidate < layerCount; ++candidate) {
            if (std::find(assignment.begin(), assignment.end(), candidate) == assignment.end()) {
                slot = candidate;
                break;
            }
        }
    }
    return assignment;
}

/// After the layer at @p source was moved so that it ends at @p insertIndex (the
/// index it has once taken out and put back): each panel keeps its layer, which is
/// now on another row.
inline Assignment afterMove(Assignment assignment, int source, int insertIndex)
{
    for (int &slot : assignment)
        if (slot >= 0)
            slot = visivo::layersel::rowAfterMove(slot, source, insertIndex);
    return assignment;
}

/// The rows that are shown by some panel, as one flag per layer.
inline std::vector<bool> shownRows(const Assignment &assignment, int layerCount)
{
    std::vector<bool> shown(static_cast<std::size_t>(std::max(0, layerCount)), false);
    for (int row : assignment)
        if (row >= 0 && row < layerCount)
            shown[static_cast<std::size_t>(row)] = true;
    return shown;
}

/// Whether a layer's user transform (ImageLayer::updateImageTransform: a rotation about the
/// image's lower-left corner) turns it, from the first column of its matrix. A pop-out window
/// draws the pixels as the layer holds them, so a rotated layer is shown unrotated there and
/// the base's sky axes would be wrong for it (#920).
inline bool isRotatedLayer(double m00, double m10)
{
    return std::abs(m10) > 1e-9 || std::abs(m00 - 1.0) > 1e-9;
}

}   // namespace visivo::panels
