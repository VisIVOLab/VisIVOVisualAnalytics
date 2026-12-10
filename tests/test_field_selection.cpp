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

void TestFieldSelection::anEndResetToThePlanesExtremeIsAutoAgain()
{
    // Typed Min, Max left on the plane's own: only Min is the user's.
    auto r = rangeAfterEditor(2.0, 10.0, 0.5, 10.0);
    QVERIFY(r.lo && *r.lo == 2.0);
    QVERIFY(!r.hi);
    // Both ends reset (the editor's two reset buttons): both auto.
    r = rangeAfterEditor(0.5, 10.0, 0.5, 10.0);
    QVERIFY(!r.lo && !r.hi);
    // Neither at the plane's extreme: both typed.
    r = rangeAfterEditor(1.0, 5.0, 0.5, 10.0);
    QVERIFY(r.lo && r.hi);
    // A plane with no finite value (own range 1..-1 as GetFiniteRange leaves it, or NaN)
    // never matches: the ends stay as the user left them.
    r = rangeAfterEditor(0.0, 1.0, std::nan(""), std::nan(""));
    QVERIFY(r.lo && r.hi);
    // Tiny values compare relatively, not by a fixed tolerance.
    r = rangeAfterEditor(1e-20, 1.0, 2e-20, 1.0);
    QVERIFY(r.lo);
}
