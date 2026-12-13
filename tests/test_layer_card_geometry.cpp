// test_layer_card_geometry.cpp
// See TestLayerCardGeometry.h.

#include "TestLayerCardGeometry.h"

#include "LayerCardGeometry.h"

#include <QTest>

using visivo::LayerCardMetrics;
using visivo::layerCheckboxRect;
using visivo::layerStripRect;
using visivo::layerVisibilityHitRect;

namespace {
constexpr LayerCardMetrics kMetrics{};
const QRect kRow(0, 0, 260, kMetrics.height);
}   // namespace

void TestLayerCardGeometry::theCheckboxSitsInsideTheRow()
{
    const QRect box = layerCheckboxRect(kRow);
    QVERIFY(kRow.contains(box));
    QCOMPARE(box.width(), kMetrics.boxSide);
    QCOMPARE(box.height(), kMetrics.boxSide);
}

void TestLayerCardGeometry::theClickTargetCoversTheWholeLeftGutter()
{
    // 14 px is a small target for a pointer, so the padding around the box
    // counts as part of it.
    const QRect hit = layerVisibilityHitRect(kRow);
    QVERIFY(hit.contains(layerCheckboxRect(kRow)));
    QCOMPARE(hit.left(), kRow.left());
    QVERIFY(hit.height() > kMetrics.boxSide);
}

void TestLayerCardGeometry::theClickTargetStopsBeforeTheName()
{
    // It must not swallow a click meant to select the layer: the name starts a
    // full gap to the right of the box.
    const QRect hit = layerVisibilityHitRect(kRow);
    const int nameLeft = layerCheckboxRect(kRow).right() + kMetrics.gap;
    QVERIFY(hit.right() < nameLeft);
}

void TestLayerCardGeometry::theStripLeavesRoomForTheDetailText()
{
    const int detail = 60;
    const QRect strip = layerStripRect(kRow, detail);
    QVERIFY(strip.right() + detail <= kRow.right());
    QCOMPARE(strip.height(), kMetrics.stripHeight);
}

void TestLayerCardGeometry::theStripNeverInvertsInANarrowDock()
{
    // Dragged narrow enough, "what is left after the text" goes negative — a
    // QPainter warning on every repaint, and nothing drawn.
    for (int width : { 200, 140, 90, 60, 30, 10 }) {
        const QRect strip = layerStripRect(QRect(0, 0, width, kMetrics.height), 80);
        QVERIFY2(strip.width() >= kMetrics.minimumStripWidth,
                 qPrintable(QStringLiteral("width %1 gave strip %2")
                                    .arg(width).arg(strip.width())));
        QVERIFY(strip.isValid());
    }
}

void TestLayerCardGeometry::theStripSitsBelowTheCheckbox()
{
    const QRect strip = layerStripRect(kRow, 60);
    QVERIFY(strip.top() > layerCheckboxRect(kRow).bottom());
    QVERIFY(strip.bottom() <= kRow.bottom());
}

void TestLayerCardGeometry::theRemoveButtonSitsAtTheRightEndOfTheFirstRow()
{
    const QRect card = kRow.adjusted(4, 2, -4, -2);
    const QRect x = visivo::layerRemoveRect(card);
    QVERIFY(card.contains(x));
    QCOMPARE(x.width(), kMetrics.boxSide);
    // Level with the visibility box, and clear of the card's edge by the padding.
    QCOMPARE(x.top(), layerCheckboxRect(card).top());
    QCOMPARE(card.right() - x.right(), kMetrics.paddingX);
    // A click on it is in its target; one on the visibility box is not.
    QVERIFY(visivo::layerRemoveHitRect(card).contains(x.center()));
    QVERIFY(!visivo::layerRemoveHitRect(card).contains(layerCheckboxRect(card).center()));
}

void TestLayerCardGeometry::theRemoveClickTargetStopsBeforeTheSideChips()
{
    const QRect card = kRow.adjusted(4, 2, -4, -2);
    const auto chips = visivo::layerSideChipRects(card, visivo::layerRemoveReserve());
    const QRect hit = visivo::layerRemoveHitRect(card);
    // The chips of a removable card are left of the button, and the two targets
    // (the chips with their own slack, as the delegate hit-tests them) do not overlap.
    QVERIFY(chips.second.right() < hit.left());
    QVERIFY(!hit.intersects(chips.second.adjusted(-kMetrics.gap / 2, 0, kMetrics.gap / 2, 0)));
}

void TestLayerCardGeometry::theRemoveButtonTakesRoomFromWhatSitsLeftOfIt()
{
    const QRect card = kRow.adjusted(4, 2, -4, -2);
    const auto without = visivo::layerSideChipRects(card, 0);
    const auto with = visivo::layerSideChipRects(card, visivo::layerRemoveReserve());
    QCOMPARE(without.first.left() - with.first.left(), visivo::layerRemoveReserve());
    QCOMPARE(visivo::layerRemoveReserve(), kMetrics.boxSide + kMetrics.gap);
}

void TestLayerCardGeometry::theSwipeChipsSitAtTheRightEndOfTheFirstRow()
{
    // Issue #860: the L / R chips of a Swipe take the right end of the first row, side by
    // side and apart, inside the card, left of what the card reserves at its right edge.
    const QRect card = kRow.adjusted(4, 2, -4, -2);
    const int reserved = 30;
    const auto chips = visivo::layerSideChipRects(card, reserved);
    const QRect first = chips.first;
    const QRect second = chips.second;
    QVERIFY(first.right() < second.left());
    QVERIFY(second.right() <= card.right() - kMetrics.paddingX - reserved);
    QVERIFY(first.left() > card.left());
    QCOMPARE(first.top(), second.top());
    QCOMPARE(first.width(), second.width());
    // A click on the visibility gutter is not a click on a chip.
    QVERIFY(!first.intersects(visivo::layerVisibilityHitRect(card)));
}
