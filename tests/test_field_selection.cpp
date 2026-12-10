// test_field_selection.cpp
// Unit tests for FieldSelection: which field's settings the FIELDS section of the
// cube window's left dock shows (#684). The rules were implicit in a panel that
// listed every field's full block; with one block at a time they are decisions.

#include "TestFieldSelection.h"
#include "FieldSelection.h"

#include <QTest>

#include <cmath>

using namespace visivo::fields;

void TestFieldSelection::aWantedFieldTheViewHasIsDetailed()
{
    const QStringList names{ "rho", "prs", "vx1" };
    QCOMPARE(detailedField(names, "prs", "vx1"), QStringLiteral("prs"));
    // This window's own field can be the one detailed (its row, or the overview).
    QCOMPARE(detailedField(names, "rho", "vx1"), QStringLiteral("rho"));
}

void TestFieldSelection::aFieldThatIsGoneFallsBackToThePreviousOne()
{
    // prs was removed while it was detailed: the field still there that was
    // detailed before is kept, not reset to another.
    const QStringList names{ "rho", "vx1" };
    QCOMPARE(detailedField(names, "prs", "vx1"), QStringLiteral("vx1"));
    QCOMPARE(detailedField(names, QString(), "vx1"), QStringLiteral("vx1"));
}

void TestFieldSelection::withNoChoiceTheLastAddedFieldIsDetailed()
{
    // The field just added is the one the user is about to tune.
    const QStringList names{ "rho", "prs", "vx1" };
    QCOMPARE(detailedField(names, QString(), QString()), QStringLiteral("vx1"));
    QCOMPARE(detailedField(names, "gone", "alsogone"), QStringLiteral("vx1"));
}

void TestFieldSelection::aViewWithOnlyItsOwnFieldDetailsThat()
{
    QCOMPARE(detailedField({ "rho" }, QString(), QString()), QStringLiteral("rho"));
}

void TestFieldSelection::anEmptyViewHasNothingToDetail()
{
    QVERIFY(detailedField({}, "rho", "prs").isEmpty());
}

void TestFieldSelection::aRowResolvesToItsAddedField()
{
    const QList<QPair<QString, QString>> rows{ { "prs", "field-2@x#1" }, { "vx1", "field-3@x#1" } };
    QCOMPARE(fieldOfRow(rows, "field-3@x#1"), QStringLiteral("vx1"));
    // A row that is not an added field's (a moment, the 2D slice, a sibling not
    // added yet) leaves the detail where it was: the caller sees an empty name.
    QVERIFY(fieldOfRow(rows, "moment@x#1").isEmpty());
    QVERIFY(fieldOfRow(rows, QString()).isEmpty());
}

void TestFieldSelection::theOverviewLineStaysShort()
{
    QCOMPARE(overviewSummary("Viridis", QString()), QStringLiteral("Viridis"));
    QCOMPARE(overviewSummary("Viridis", "Log"), QStringLiteral("Viridis, Log"));
    QCOMPARE(overviewSummary(QString(), "Log"), QStringLiteral("Log"));
    QVERIFY(overviewSummary(QString(), QString()).isEmpty());
}

void TestFieldSelection::layerControls_showOnlyWithAnAddedField()
{
    QVERIFY(!visivo::fields::showsLayerControls(0));   // "Add Field..." alone
    QVERIFY(visivo::fields::showsLayerControls(1));    // this window's variable and one more
    QVERIFY(visivo::fields::showsLayerControls(3));
}

void TestFieldSelection::anEndTheEditorDidNotTouchStaysAsItWas()
{
    // A typed Min, the user then dragged Max only: Min stays typed, Max is the dragged value.
    auto lo = endAfterEditor(2.0, EndEdit::Untouched, 99.0);
    auto hi = endAfterEditor(std::nullopt, EndEdit::Typed, 7.0);
    QVERIFY(lo && *lo == 2.0);
    QVERIFY(hi && *hi == 7.0);
    // An auto end stays auto whatever the editor's table says (it floors a Log range itself).
    QVERIFY(!endAfterEditor(std::nullopt, EndEdit::Untouched, 1e-3));
    // The reset puts an end back to auto.
    QVERIFY(!endAfterEditor(2.0, EndEdit::Reset, 0.5));
}

void TestFieldSelection::aOneEndedRangeIsHonouredEndByEnd()
{
    const std::array<double, 2> plane{ 0.5, 10.0 }, locked{ 1.0, 4.0 };
    // Only Max typed: Min is the plane's.
    auto r = planeTableRange(std::nullopt, 8.0, false, locked, plane, false, 0.0);
    QCOMPARE(r[0], 0.5);
    QCOMPARE(r[1], 8.0);
    // Only Min typed.
    r = planeTableRange(2.0, std::nullopt, false, locked, plane, false, 0.0);
    QCOMPARE(r[0], 2.0);
    QCOMPARE(r[1], 10.0);
    // The locked range gives the auto end; a typed end overrides it.
    r = planeTableRange(std::nullopt, 8.0, true, locked, plane, false, 0.0);
    QCOMPARE(r[0], 1.0);
    QCOMPARE(r[1], 8.0);
    r = planeTableRange(2.0, std::nullopt, true, locked, plane, false, 0.0);
    QCOMPARE(r[0], 2.0);
    QCOMPARE(r[1], 4.0);
}

void TestFieldSelection::theLogFloorOnlyReplacesAnAutoMin()
{
    const std::array<double, 2> plane{ -3.0, 10.0 }, locked{ 0.0, 0.0 };
    auto r = planeTableRange(std::nullopt, std::nullopt, false, locked, plane, true, 0.01);
    QCOMPARE(r[0], 0.01);
    // A typed Min is the user's, floor or not.
    r = planeTableRange(0.5, std::nullopt, false, locked, plane, true, 0.01);
    QCOMPARE(r[0], 0.5);
    // Not in Log, no floor.
    r = planeTableRange(std::nullopt, std::nullopt, false, locked, plane, false, 0.01);
    QCOMPARE(r[0], -3.0);
}

void TestFieldSelection::aFlatRangeIsOpened()
{
    const std::array<double, 2> plane{ 4.0, 4.0 }, locked{ 0.0, 0.0 };
    const auto r = planeTableRange(std::nullopt, std::nullopt, false, locked, plane, false, 0.0);
    QVERIFY(r[1] > r[0]);
}
