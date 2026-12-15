// test_image_panels.cpp
// See TestImagePanels.h.

#include "TestImagePanels.h"

#include "ImagePanels.h"

#include <QtTest>

using namespace visivo::panels;

namespace {

const Layout kAll[] = { Layout::OneByOne, Layout::OneByTwo, Layout::TwoByOne, Layout::TwoByTwo };

double area(const Rect &r) { return (r.x1 - r.x0) * (r.y1 - r.y0); }

}   // namespace

void TestImagePanels::layout_countsRowsAndColumns()
{
    QCOMPARE(panelCount(Layout::OneByOne), 1);
    QCOMPARE(panelCount(Layout::OneByTwo), 2);
    QCOMPARE(panelCount(Layout::TwoByOne), 2);
    QCOMPARE(panelCount(Layout::TwoByTwo), 4);
    // One row of two is side by side; two rows of one is stacked.
    QCOMPARE(columns(Layout::OneByTwo), 2);
    QCOMPARE(rows(Layout::OneByTwo), 1);
    QCOMPARE(columns(Layout::TwoByOne), 1);
    QCOMPARE(rows(Layout::TwoByOne), 2);
}

void TestImagePanels::cells_tileTheWindowWithNothingLeftOver()
{
    for (Layout layout : kAll) {
        double total = 0.0;
        for (int i = 0; i < panelCount(layout); ++i)
            total += area(cell(layout, i));
        QVERIFY2(std::abs(total - 1.0) < 1e-12, "the cells add up to the window");
    }
}

void TestImagePanels::cells_areNumberedFromTheTopLeft()
{
    // Panel 0 is the top left; y points up, so the top row has the high y.
    const Rect first = cell(Layout::TwoByTwo, 0);
    QCOMPARE(first.x0, 0.0);
    QCOMPARE(first.x1, 0.5);
    QCOMPARE(first.y0, 0.5);
    QCOMPARE(first.y1, 1.0);
    const Rect second = cell(Layout::TwoByTwo, 1);
    QCOMPARE(second.x0, 0.5);
    QCOMPARE(second.y1, 1.0);
    const Rect third = cell(Layout::TwoByTwo, 2);
    QCOMPARE(third.x0, 0.0);
    QCOMPARE(third.y1, 0.5);
    const Rect stackedSecond = cell(Layout::TwoByOne, 1);
    QCOMPARE(stackedSecond.y0, 0.0);
    QCOMPARE(stackedSecond.y1, 0.5);
}

void TestImagePanels::viewport_gapOnlyOnSharedEdges()
{
    const Rect tl = viewport(Layout::TwoByTwo, 0, 1000, 500, 4);
    // The window's own left and top borders stay; the edges it shares are pulled in.
    QCOMPARE(tl.x0, 0.0);
    QCOMPARE(tl.y1, 1.0);
    QVERIFY(std::abs(tl.x1 - (0.5 - 2.0 / 1000)) < 1e-12);
    QVERIFY(std::abs(tl.y0 - (0.5 + 2.0 / 500)) < 1e-12);
    // Two neighbours end up gapPx apart.
    const Rect tr = viewport(Layout::TwoByTwo, 1, 1000, 500, 4);
    QVERIFY(std::abs((tr.x0 - tl.x1) * 1000 - 4.0) < 1e-9);
}

void TestImagePanels::viewport_noGapForASinglePanelOrAnEmptyWindow()
{
    QVERIFY(viewport(Layout::OneByOne, 0, 800, 600, 6) == (Rect{ 0.0, 0.0, 1.0, 1.0 }));
    QVERIFY(viewport(Layout::TwoByTwo, 3, 0, 0, 6) == cell(Layout::TwoByTwo, 3));
    QVERIFY(viewport(Layout::OneByTwo, 1, 800, 600, 0) == cell(Layout::OneByTwo, 1));
}

void TestImagePanels::panelAt_everyPointHasOnePanel()
{
    for (Layout layout : kAll) {
        for (double fx = 0.0; fx <= 1.0; fx += 0.125) {
            for (double fy = 0.0; fy <= 1.0; fy += 0.125) {
                const int panel = panelAt(layout, fx, fy);
                QVERIFY2(panel >= 0 && panel < panelCount(layout),
                         qPrintable(QStringLiteral("point %1,%2").arg(fx).arg(fy)));
            }
        }
    }
}

void TestImagePanels::panelAt_outsideTheWindowIsNone()
{
    QCOMPARE(panelAt(Layout::TwoByTwo, -0.01, 0.5), -1);
    QCOMPARE(panelAt(Layout::TwoByTwo, 0.5, 1.01), -1);
    QCOMPARE(panelAt(Layout::TwoByTwo, std::nan(""), 0.5), -1);
}

void TestImagePanels::panelAt_matchesTheCellItIsIn()
{
    for (Layout layout : kAll) {
        for (int i = 0; i < panelCount(layout); ++i) {
            const Rect r = cell(layout, i);
            // The middle of a cell is in that cell.
            QCOMPARE(panelAt(layout, 0.5 * (r.x0 + r.x1), 0.5 * (r.y0 + r.y1)), i);
        }
    }
    // The corners of the window are in the panels at those corners.
    QCOMPARE(panelAt(Layout::TwoByTwo, 0.0, 1.0), 0);
    QCOMPARE(panelAt(Layout::TwoByTwo, 1.0, 1.0), 1);
    QCOMPARE(panelAt(Layout::TwoByTwo, 0.0, 0.0), 2);
    QCOMPARE(panelAt(Layout::TwoByTwo, 1.0, 0.0), 3);
}

void TestImagePanels::fitted_newPanelsTakeTheFirstUnshownLayers()
{
    QCOMPARE(fitted({}, Layout::TwoByTwo, 5), (Assignment{ 0, 1, 2, 3 }));
    QCOMPARE(fitted({}, Layout::OneByTwo, 3), (Assignment{ 0, 1 }));
}

void TestImagePanels::fitted_keepsWhatAPanelShowed()
{
    // Going from two panels to four keeps the two choices and adds the first layers
    // not on screen.
    QCOMPARE(fitted({ 3, 0 }, Layout::TwoByTwo, 5), (Assignment{ 3, 0, 1, 2 }));
    // And back to two keeps the first two.
    QCOMPARE(fitted({ 3, 0, 1, 2 }, Layout::OneByTwo, 5), (Assignment{ 3, 0 }));
}

void TestImagePanels::fitted_dropsLayersThatAreGone()
{
    QCOMPARE(fitted({ 4, 1 }, Layout::OneByTwo, 3), (Assignment{ 0, 1 }));
}

void TestImagePanels::fitted_moreLayersThanPanelsLeavesTheRestOff()
{
    // Fewer layers than panels: the extra panels stay empty, never a repeat.
    QCOMPARE(fitted({}, Layout::TwoByTwo, 2), (Assignment{ 0, 1, -1, -1 }));
}

void TestImagePanels::withPanel_aLayerIsOnOnePanelAtATime()
{
    // Panel 0 takes the layer that panel 2 had: they exchange.
    QCOMPARE(withPanel({ 0, 1, 2, 3 }, 0, 2), (Assignment{ 2, 1, 0, 3 }));
    // Taking its own layer changes nothing.
    QCOMPARE(withPanel({ 0, 1 }, 1, 1), (Assignment{ 0, 1 }));
    // A layer no panel has just replaces.
    QCOMPARE(withPanel({ 0, 1 }, 1, 4), (Assignment{ 0, 4 }));
    // An empty panel taking the layer another has: the other goes empty.
    QCOMPARE(withPanel({ 0, -1 }, 1, 0), (Assignment{ -1, 0 }));
}

void TestImagePanels::withPanel_emptyingAPanel()
{
    QCOMPARE(withPanel({ 0, 1 }, 0, -1), (Assignment{ -1, 1 }));
    // A panel that does not exist changes nothing.
    QCOMPARE(withPanel({ 0, 1 }, 5, 2), (Assignment{ 0, 1 }));
}

void TestImagePanels::insert_shiftsRowsAndFillsAnEmptyPanel()
{
    // A layer inserted at row 1: the layers from row 1 on are one row lower; the
    // empty panel takes the new one.
    QCOMPARE(afterInsert({ 0, 1, -1, -1 }, 1), (Assignment{ 0, 2, 1, -1 }));
    QCOMPARE(afterInsert({ 0, -1 }, 2), (Assignment{ 0, 2 }));
}

void TestImagePanels::insert_withNoEmptyPanelOnlyShifts()
{
    QCOMPARE(afterInsert({ 0, 1 }, 0), (Assignment{ 1, 2 }));
    QCOMPARE(afterInsert({ 0, 1 }, 5), (Assignment{ 0, 1 }));
}

void TestImagePanels::removal_shiftsRowsAndRefillsThePanel()
{
    // Layer 1 of 4 goes (3 left). Panel 1 showed it and takes the first layer not
    // on screen; the rows below it moved up.
    QCOMPARE(afterRemoval({ 0, 1, 2 }, 1, 3), (Assignment{ 0, 2, 1 }));
    // Layers above the removed one keep their place.
    QCOMPARE(afterRemoval({ 0, 1 }, 3, 3), (Assignment{ 0, 1 }));
}

void TestImagePanels::removal_lastLayerLeavesThePanelEmpty()
{
    // Two layers, both on screen; one goes: the other panel has nothing to show.
    QCOMPARE(afterRemoval({ 0, 1 }, 1, 1), (Assignment{ 0, -1 }));
}

void TestImagePanels::move_panelsFollowTheirLayers()
{
    // The layer at row 0 is dragged to the end of a list of 3 (insert index 2):
    // the one that was on row 1 is now on row 0, and so on.
    QCOMPARE(afterMove({ 0, 1, 2 }, 0, 2), (Assignment{ 2, 0, 1 }));
    // A panel with no layer stays empty.
    QCOMPARE(afterMove({ 2, -1 }, 2, 0), (Assignment{ 0, -1 }));
}

void TestImagePanels::shownRows_flagsTheLayersOnScreen()
{
    const std::vector<bool> shown = shownRows({ 3, -1, 0 }, 5);
    QVERIFY(shown == (std::vector<bool>{ true, false, false, true, false }));
    // A row past the list is ignored.
    QVERIFY(shownRows({ 7 }, 2) == (std::vector<bool>{ false, false }));
}

// ── The controls: the cube's and the particle window's grid (issue #48) ─────

void TestImagePanels::layoutFor_followsTheToolbarChoice()
{
    QVERIFY(layoutFor(1, false) == Layout::OneByOne);
    QVERIFY(layoutFor(1, true) == Layout::OneByOne);
    // Two panels sit side by side, or one above the other when stacked.
    QVERIFY(layoutFor(2, false) == Layout::OneByTwo);
    QVERIFY(layoutFor(2, true) == Layout::TwoByOne);
    QVERIFY(layoutFor(4, false) == Layout::TwoByTwo);
    QVERIFY(layoutFor(4, true) == Layout::TwoByTwo);
    // Anything but 1, 2 or 4 reads as 1, as in the grid.
    QVERIFY(layoutFor(3, false) == Layout::OneByOne);
    QVERIFY(isStacked(Layout::TwoByOne));
    QVERIFY(!isStacked(Layout::OneByTwo));
    QVERIFY(!isStacked(Layout::TwoByTwo));
}

void TestImagePanels::slots_followTheCubeAndParticleGrid()
{
    // PaneLayoutModel numbers the slots 0 and 2 in the left column, 1 and 3 in the right;
    // two panes in {0, 1}, or {0, 2} stacked. The panels take the slots the layout shows.
    QCOMPARE(slotOfPanel(Layout::OneByOne, 0), 0);
    QCOMPARE(slotOfPanel(Layout::OneByTwo, 0), 0);
    QCOMPARE(slotOfPanel(Layout::OneByTwo, 1), 1);
    QCOMPARE(slotOfPanel(Layout::TwoByOne, 0), 0);
    QCOMPARE(slotOfPanel(Layout::TwoByOne, 1), 2);
    for (int i = 0; i < 4; ++i)
        QCOMPARE(slotOfPanel(Layout::TwoByTwo, i), i);
    // And the panel sits where its slot does: the left column is x 0..0.5.
    for (Layout layout : kAll) {
        for (int i = 0; i < panelCount(layout); ++i) {
            const int slot = slotOfPanel(layout, i);
            const Rect c = cell(layout, i);
            if (columns(layout) == 2)
                QCOMPARE(c.x0 == 0.0, visivo::panes::inLeftColumn(slot));
            if (rows(layout) == 2)
                QCOMPARE(c.y1 == 1.0, slot < 2);
        }
    }
}

void TestImagePanels::slots_panelAndSlotAreInverse()
{
    for (Layout layout : kAll) {
        const auto visible = visivo::panes::visibleSlots(panelCount(layout), isStacked(layout));
        for (int slot = 0; slot < visivo::panes::kSlots; ++slot) {
            const int panel = panelOfSlot(layout, slot);
            QCOMPARE(panel >= 0, bool(visible[static_cast<std::size_t>(slot)]));
            if (panel >= 0)
                QCOMPARE(slotOfPanel(layout, panel), slot);
        }
    }
}

void TestImagePanels::toPixels_sharedEdgesShareAPixel()
{
    // A VTK viewport has y pointing up, a Qt geometry down; neighbours meet on one pixel.
    const Rect left = cell(Layout::TwoByTwo, 2);
    const PxRect a = toPixels(left, 1001, 501);
    QCOMPARE(a.x, 0);
    QCOMPARE(a.y, static_cast<int>(std::lround(0.5 * 501)));
    const PxRect topLeft = toPixels(cell(Layout::TwoByTwo, 0), 1001, 501);
    QCOMPARE(topLeft.y, 0);
    QCOMPARE(topLeft.y + topLeft.h, a.y);
    const PxRect topRight = toPixels(cell(Layout::TwoByTwo, 1), 1001, 501);
    QCOMPARE(topLeft.x + topLeft.w, topRight.x);
    QCOMPARE(topRight.x + topRight.w, 1001);
    // The whole window, and nothing.
    QVERIFY(toPixels({ 0, 0, 1, 1 }, 800, 600) == (PxRect{ 0, 0, 800, 600 }));
    QVERIFY(toPixels({ 0.5, 0.5, 0.5, 0.5 }, 800, 600) == (PxRect{ 400, 300, 0, 0 }));
}

void TestImagePanels::chrome_headerBodyAndPlotAreNested()
{
    const int w = 1000, h = 600, header = 34, gutter = 120;
    const Rect frame = viewport(Layout::OneByTwo, 0, w, h, 3);
    const Rect head = headerRect(frame, h, header);
    const Rect body = bodyRect(frame, h, header);
    const Rect plot = plotRect(frame, w, h, header, gutter);
    // The header is the top strip, the body the rest: they tile the frame.
    QVERIFY(std::abs((head.y1 - head.y0) * h - header) < 1e-9);
    QCOMPARE(head.y1, frame.y1);
    QCOMPARE(head.y0, body.y1);
    QCOMPARE(body.y0, frame.y0);
    // The plot is the body without the bar's gutter on its right, nothing taken elsewhere.
    QCOMPARE(plot.x0, body.x0);
    QCOMPARE(plot.y0, body.y0);
    QCOMPARE(plot.y1, body.y1);
    QVERIFY(std::abs((body.x1 - plot.x1) * w - gutter) < 1e-9);
    // No gutter: the plot is the body.
    QVERIFY(plotRect(frame, w, h, header, 0) == body);
}

void TestImagePanels::chrome_theBlockIsCentredInTheFrame()
{
    // A wide frame, a bar column of 122 px (a 10 px gap, a 100 px bar, a 12 px margin): the plot
    // moves right by half of what the gutter holds beyond the gap and the bar, never past the
    // frame; the bar then stands a gap right of the picture, and the margins either side of the
    // block [labels + picture + gap + bar] are equal.
    const int w = 2000, h = 600, header = 34, gutter = 122, barsPart = 110;
    const Rect frame = viewport(Layout::OneByTwo, 0, w, h, 3);
    const int shift = (gutter - barsPart) / 2;
    const Rect plain = plotRect(frame, w, h, header, gutter);
    const Rect moved = plotRect(frame, w, h, header, gutter, shift);
    QVERIFY(std::abs((moved.x0 - plain.x0) * w - shift) < 1e-9);
    QVERIFY(std::abs((moved.x1 - plain.x1) * w - shift) < 1e-9);
    QVERIFY(moved.x1 <= frame.x1);
    // The plot never moves past the frame, whatever the shift asked for.
    QVERIFY(plotRect(frame, w, h, header, gutter, 100000).x1 <= frame.x1 + 1e-12);

    const Gutter room{ 100.0, 8.0, 58.0, 14.0 };
    const double frameWidthPx = (frame.x1 - frame.x0) * w;
    const double viewportW = (moved.x1 - moved.x0) * w, viewportH = (moved.y1 - moved.y0) * h;
    // A square picture (height-bound here) and a wide one (width-bound): both centre.
    for (const Extent &kept : { Extent{ 100.0, 100.0 }, Extent{ 1000.0, 100.0 } }) {
        const double right = pictureRight(kept, viewportW, viewportH, room);
        const double frameW = viewportW - room.left - room.right;
        const double frameH = viewportH - room.bottom - room.top;
        const double perPixel = std::max(kept.h / frameH, kept.w / frameW);
        const double pictureW = kept.w / perPixel;
        QVERIFY(std::abs(right - (room.left + 0.5 * frameW + 0.5 * pictureW)) < 1e-9);
        // The axes hug the picture: the block starts room.left before it, in the frame's pixels.
        const double plotStart = (moved.x0 - frame.x0) * w;
        const double pictureLeft = plotStart + right - pictureW;
        const double leftMargin = pictureLeft - room.left;
        const double barRight = plotStart + right + 10.0 + 100.0;
        const double rightMargin = frameWidthPx - barRight;
        // Equal to within the axes' right room (the x labels' overhang), which the shift leaves out.
        QVERIFY(std::abs(leftMargin - rightMargin) <= room.right + 1e-9);
    }
}

void TestImagePanels::chrome_theBarIsLevelWithThePictureNotThePanel()
{
    // A panel's bar ran from the header to the foot of the panel: under the x axis, over its
    // labels (#883). It is now as tall as the picture, inside the plot's frame whatever the shape.
    const Gutter room{ 100.0, 8.0, 58.0, 14.0 };
    const double viewportW = 300.0, viewportH = 260.0;
    for (const Extent &kept : { Extent{ 100.0, 100.0 }, Extent{ 1000.0, 100.0 }, Extent{ 100.0, 1000.0 } }) {
        const PictureBox box = pictureBox(kept, viewportW, viewportH, room);
        QVERIFY(box.top >= room.top - 1e-9);
        QVERIFY(box.bottom <= viewportH - room.bottom + 1e-9);
        QVERIFY(box.right <= viewportW - room.right + 1e-9);
        QCOMPARE(box.right, pictureRight(kept, viewportW, viewportH, room));
        // Centred in the frame the axes leave.
        QVERIFY(std::abs((box.top - room.top) - (viewportH - room.bottom - box.bottom)) < 1e-9);
        // The bar: plot starting 5 px under the host's top, on a 2x display.
        const auto [top, height] = pictureSpan(box, 5.0, 2.0);
        QVERIFY(height >= 1);
        QVERIFY(top >= 5 + static_cast<int>(std::lround(room.top / 2.0)) - 1);
        QVERIFY(top + height <= 5 + static_cast<int>(std::lround((viewportH - room.bottom) / 2.0)) + 1);
    }
    // A wide picture is far shorter than the frame: the bar is as short, not the frame's height.
    const PictureBox wide = pictureBox({ 1000.0, 100.0 }, viewportW, viewportH, room);
    QVERIFY(wide.bottom - wide.top < 0.5 * (viewportH - room.bottom - room.top));
    // A picture that is not known (nothing kept yet): the frame the axes leave.
    const PictureBox unknown = pictureBox({}, viewportW, viewportH, room);
    QCOMPARE(unknown.top, room.top);
    QCOMPARE(unknown.bottom, viewportH - room.bottom);
    // A viewport too small for its gutter is fitted whole, and a bar is at least a pixel tall.
    QCOMPARE(pictureSpan(pictureBox({ 1.0, 1.0 }, 20.0, 20.0, room), 0.0, 1.0).first, 0);
    QVERIFY(pictureSpan(PictureBox{ 0.0, 0.0, 10.0, 10.0 }, 0.0, 1.0).second >= 1);
}

void TestImagePanels::chrome_aVeryWideLevelBarKeepsAReadableLength()
{
    // A 20:1 picture is a thin strip; its bar is not a 10 px stub (#883).
    const Gutter room{ 100.0, 8.0, 58.0, 14.0 };
    for (const double scale : { 1.0, 2.0 }) {
        const double viewportW = 400.0 * scale, viewportH = 300.0 * scale;
        const PictureBox box = pictureBox({ 2000.0, 100.0 }, viewportW, viewportH, room);
        QVERIFY((box.bottom - box.top) / scale < kBarMinPx);
        const auto [top, height] = pictureSpan(box, 0.0, scale);
        QCOMPARE(height, kBarMinPx);
        // Centred on the picture, inside the frame the axes leave.
        const double centre = 0.5 * (box.top + box.bottom) / scale;
        QVERIFY(std::abs(top + 0.5 * height - centre) <= 1.0);
        QVERIFY(top >= std::lround(room.top / scale) - 1);
        QVERIFY(top + height <= std::lround((viewportH - room.bottom) / scale) + 1);
    }
    // A frame shorter than the least: the bar is the frame, not past it.
    const PictureBox squat = pictureBox({ 2000.0, 100.0 }, 400.0, 130.0, { 100.0, 8.0, 40.0, 10.0 });
    const auto [top, height] = pictureSpan(squat, 0.0, 1.0);
    QVERIFY(top >= 10 - 1);
    QVERIFY(top + height <= 130 - 40 + 1);
}

void TestImagePanels::chrome_gutterNeverTakesMoreThanTheBody()
{
    const Rect frame = viewport(Layout::TwoByTwo, 3, 400, 300, 3);
    const Rect plot = plotRect(frame, 400, 300, 34, 100000);
    QVERIFY(plot.x1 >= plot.x0);
    // A frame shorter than its header has no body.
    const Rect flat = headerRect(Rect{ 0.0, 0.0, 1.0, 0.05 }, 600, 34);
    QVERIFY(flat.y0 >= 0.0);
    const Rect none = bodyRect(Rect{ 0.0, 0.0, 1.0, 0.05 }, 600, 34);
    QVERIFY(none.y1 >= none.y0);
}

void TestImagePanels::frameOf_maximisedFillsTheWindow()
{
    for (int i = 0; i < 4; ++i)
        QVERIFY(frameOf(Layout::TwoByTwo, i, 800, 600, 3, i) == (Rect{ 0.0, 0.0, 1.0, 1.0 }));
    QVERIFY(frameOf(Layout::TwoByTwo, 2, 800, 600, 3, -1) == viewport(Layout::TwoByTwo, 2, 800, 600, 3));
}

void TestImagePanels::panelShown_onlyTheMaximisedOne()
{
    for (int i = 0; i < 4; ++i) {
        QVERIFY(panelShown(i, -1));
        QCOMPARE(panelShown(i, 2), i == 2);
    }
}

void TestImagePanels::zoomOut_keepsWhatTheSingleViewShowedWhole()
{
    // The plain view of a square picture, 1000 x 1000 world units, at ResetCamera's scale
    // (half the diagonal) in a 1.6 : 1 view: the picture is what it showed, with a margin.
    const double start = 0.5 * std::sqrt(2.0) * 1000.0;
    const Box square{ 0.0, 1000.0, 0.0, 1000.0 };
    const Extent kept = keptExtent(start, 1.6, 500.0, 500.0, square);
    QCOMPARE(kept.w, 1000.0);
    QCOMPARE(kept.h, 1000.0);
    // Zoomed in to a part of it, the part is what is kept.
    const Extent part = keptExtent(100.0, 1.6, 500.0, 500.0, square);
    QCOMPARE(part.h, 200.0);
    QVERIFY(std::abs(part.w - 320.0) < 1e-9);
    // A picture of unknown size, or one not in view, is the view.
    QVERIFY(std::abs(keptExtent(100.0, 1.6, 500.0, 500.0, Box{}).w - 320.0) < 1e-9);
    QVERIFY(std::abs(keptExtent(100.0, 1.6, 5000.0, 500.0, square).w - 320.0) < 1e-9);
    // Panned: the whole picture in view with the camera on its right half. The camera stays
    // on its focal point, so the box around it has to reach the picture's far edge.
    const Extent panned = keptExtent(start, 1.6, 750.0, 500.0, square);
    QVERIFY(std::abs(panned.w - 1500.0) < 1e-9);   // from x = 0 to 1500 about 750
    QCOMPARE(panned.h, 1000.0);

    // Where the picture [0, 1000]^2, centred on the focal point (500, 500) when the panels
    // began, lands in a viewport of w x h pixels once the camera stands as fitInFrame says;
    // the WCS axes run along the viewport less the gutter.
    struct Landing { double left, right, bottom, top; };
    const auto land = [&](const Extent &k, double w, double h, const Gutter &g) {
        const Fit fit = fitInFrame(k, w, h, g, start);
        const double perPixel = 2.0 * start * fit.zoomOut / h;
        const double fx = 500.0 + fit.shiftX, fy = 500.0 + fit.shiftY;   // the focal point now
        return Landing{ w / 2 + (0.0 - fx) / perPixel, w / 2 + (1000.0 - fx) / perPixel,
                        h / 2 + (0.0 - fy) / perPixel, h / 2 + (1000.0 - fy) / perPixel };
    };
    const Gutter axes{ 136.0, 34.0, 58.0, 28.0 };   // vtkWindowImage::wcsGutter
    // The 1 x 2 layout of a 1280 x 800 window: a plot 560 x 766 has a frame 390 x 680; it is
    // narrower than tall, so the width limits: the picture fills the frame's width and stays
    // inside the axes (the viewport's whole width, as before, put it 98 px over the y axis).
    Landing a = land(kept, 560.0, 766.0, axes);
    QVERIFY(std::abs(a.left - 136.0) < 1e-6 && std::abs(a.right - (560.0 - 34.0)) < 1e-6);
    QVERIFY(a.bottom >= 58.0 && a.top <= 766.0 - 28.0);
    // Centred on the frame, not on the viewport.
    QVERIFY(std::abs((a.bottom + a.top) / 2 - (58.0 + 766.0 - 28.0) / 2) < 1e-6);
    // A wide plot (2 x 1: 1264 x 382): the frame is 1094 x 296, the height limits.
    Landing b = land(kept, 1264.0, 382.0, axes);
    QVERIFY(std::abs(b.bottom - 58.0) < 1e-6 && std::abs(b.top - (382.0 - 28.0)) < 1e-6);
    QVERIFY(b.left >= 136.0 && b.right <= 1264.0 - 34.0);
    // 2 x 2 (560 x 364): the frame is 390 x 278, the height limits; nothing over the x axis.
    Landing c = land(kept, 560.0, 364.0, axes);
    QVERIFY(std::abs(c.bottom - 58.0) < 1e-6 && std::abs(c.top - (364.0 - 28.0)) < 1e-6);
    QVERIFY(c.left >= 136.0 - 1e-6 && c.right <= 560.0 - 34.0 + 1e-6);
    // A wide picture (2000 x 500) in the 1 x 2 plot is limited by the frame's width.
    const Extent strip{ 2000.0, 500.0 };
    const Fit sf = fitInFrame(strip, 560.0, 766.0, axes, 1030.0);
    QVERIFY(std::abs(2.0 * 1030.0 * sf.zoomOut / 766.0 * (560.0 - 136.0 - 34.0) - 2000.0) < 1e-6);
    // A viewport smaller than its gutter is fitted whole (the axes are left out there).
    const Fit tiny = fitInFrame(kept, 150.0, 100.0, axes, start);
    QVERIFY(std::abs(tiny.zoomOut - 500.0 / start) < 1e-9);   // the picture's width over 150 px, whole
    QCOMPARE(tiny.shiftX, 0.0);
    QCOMPARE(tiny.shiftY, 0.0);
    // Nothing known says nothing.
    QCOMPARE(fitInFrame(Extent{}, 560.0, 766.0, axes, start).zoomOut, 1.0);
    QCOMPARE(fitInFrame(kept, 0.0, 766.0, axes, start).zoomOut, 1.0);
    QCOMPARE(fitInFrame(kept, 560.0, 766.0, axes, 0.0).zoomOut, 1.0);
    // aspectOf reads the plot in pixels, the gutter and the header included.
    const Rect frame = viewport(Layout::OneByTwo, 0, 1000, 600, 0);
    const Rect plot = plotRect(frame, 1000, 600, 36, 140);
    QVERIFY(std::abs(aspectOf(plot, 1000, 600) - (500.0 - 140.0) / (600.0 - 36.0)) < 1e-9);
    QCOMPARE(aspectOf(Rect{ 0, 0, 1, 0 }, 100, 100), 1.0);
}

void TestImagePanels::sliceDepth_isBehindTheOverlays()
{
    // The probe cursor, the catalogue markers and the regions are at z = 0; the slice of a
    // panel stands behind them (an opaque base layer added after them covered them). The
    // step is small: it must not change what a camera along z sees.
    QVERIFY(kSliceDepth < 0.0);
    QVERIFY(kSliceDepth > -1.0);
}

void TestImagePanels::aRotatedLayerIsToldFromAnUpright()
{
    // ImageLayer's transform is a rotation about the corner: its matrix starts (cos, sin).
    const double angle = 30.0 * M_PI / 180.0;
    QVERIFY(!isRotatedLayer(1.0, 0.0));
    QVERIFY(isRotatedLayer(std::cos(angle), std::sin(angle)));
    QVERIFY(isRotatedLayer(-1.0, 0.0));   // a half turn
    QVERIFY(!isRotatedLayer(1.0, 1e-12));
}
