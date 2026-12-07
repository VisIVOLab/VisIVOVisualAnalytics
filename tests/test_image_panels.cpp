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
