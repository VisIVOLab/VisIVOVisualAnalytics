#include "TestDockRowLayout.h"

#include "gui/ProductBadge.h"
#include "gui/theme/DockRowLayout.h"

#include <QtTest>

namespace dock = visivo::dock;

void TestDockRowLayout::theLabelColumnIsTheSameWidthInEveryRow()
{
    // Both docks: the left one is 272 px open and the Inspector 320 px, from
    // the narrowest to the widest it can be dragged to. Whatever the width, the
    // values of two rows start at the same x: that is what "one column" means.
    for (const int dockWidth : { 272, 320, 480, 640 }) {
        const int row = dockWidth - 20;   // a section's side margins
        const auto a = dock::rowColumns(row);
        const auto b = dock::rowColumns(row);
        QCOMPARE(a.label, dock::kLabelColumn);
        QCOMPARE(a.label, b.label);
        QVERIFY2(a.value >= dock::kMinValueColumn, "the value keeps its minimum");
    }
}

void TestDockRowLayout::aNarrowRowTakesTheRoomFromTheLabelNotTheValue()
{
    // A row 10 px short of both columns: the label gives, down to its minimum.
    const int narrow = dock::kLabelColumn + dock::kColumnGap + dock::kMinValueColumn - 10;
    const auto c = dock::rowColumns(narrow);
    QVERIFY(c.label < dock::kLabelColumn);
    QVERIFY(c.label >= dock::kMinLabelColumn);
    QVERIFY(c.value >= dock::kMinValueColumn);
    // Even narrower: the label stops at its minimum, the value takes what is left.
    const auto tiny = dock::rowColumns(60);
    QCOMPARE(tiny.label, dock::kMinLabelColumn);
}

void TestDockRowLayout::aValueTooWideForItsColumnGoesUnderTheLabel()
{
    const int row = 252;
    const int column = row - dock::kColumnGap - dock::kLabelColumn;
    QVERIFY(!dock::dropsUnderLabel(row, column));       // exactly fits: stays beside
    QVERIFY(dock::dropsUnderLabel(row, column + 1));    // one px more: goes under
    QVERIFY(!dock::dropsUnderLabel(row, 0));            // a text value needs nothing
    QVERIFY(!dock::dropsUnderLabel(0, 500));            // not sized yet: no decision
    // Widening the row brings it back beside the label.
    QVERIFY(!dock::dropsUnderLabel(row + 20, column + 1));
}

void TestDockRowLayout::columnsNeverExceedTheRow()
{
    for (int w = 0; w < 700; w += 7) {
        const auto c = dock::rowColumns(w);
        QVERIFY2(c.label >= 0 && c.value >= 0, "no negative width");
        if (w >= dock::kMinLabelColumn + dock::kColumnGap + dock::kMinValueColumn)
            QVERIFY2(c.label + dock::kColumnGap + c.value <= w, "the columns fit the row");
    }
}

void TestDockRowLayout::anEditableRowIsTallerThanAnInfoRow()
{
    QVERIFY(dock::rowHeight(true) > dock::rowHeight(false));
    // The control's step is the left dock's: a 26 px field in a 28 px row.
    QCOMPARE(dock::rowHeight(true), 28);
    QVERIFY(dock::kFieldHeight <= dock::kRowHeight);
}

void TestDockRowLayout::aValueFieldShrinksAndGrowsBackWithItsColumn()
{
    const int wanted = 250;   // a long value: wider than any column
    // Not sized yet: only the overall limit applies.
    QCOMPARE(dock::fittedValueWidth(wanted, 0), dock::kMaxValueWidth);
    // A narrow dock caps it at the column ...
    QCOMPARE(dock::fittedValueWidth(wanted, 164), 164);
    // ... and widening the dock gives the width back, up to the limit.
    QCOMPARE(dock::fittedValueWidth(wanted, 300), dock::kMaxValueWidth);
    // A short value keeps the width of its text whatever the column.
    QCOMPARE(dock::fittedValueWidth(80, 164), 80);
    QCOMPARE(dock::fittedValueWidth(80, 300), 80);
}

void TestDockRowLayout::theHeaderGlyphFollowsTheState()
{
    QCOMPARE(dock::sectionHeaderText(QStringLiteral("FIELDS"), true),
             QStringLiteral("▼  FIELDS"));
    QCOMPARE(dock::sectionHeaderText(QStringLiteral("FIELDS"), false),
             QStringLiteral("▶  FIELDS"));
}

void TestDockRowLayout::aFieldRowReadsFieldNotFiel()
{
    QCOMPARE(visivo::productBadge(QStringLiteral("field")), QStringLiteral("FIELD"));
}

void TestDockRowLayout::otherKindsKeepTheirChip()
{
    QCOMPARE(visivo::productBadge(QStringLiteral("pv")), QStringLiteral("PV"));
    QCOMPARE(visivo::productBadge(QStringLiteral("spectrum")), QStringLiteral("SPEC"));
    // Not listed: the first four letters, as before.
    QCOMPARE(visivo::productBadge(QStringLiteral("histogram")), QStringLiteral("HIST"));
}
