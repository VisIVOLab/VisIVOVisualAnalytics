// test_pluto_companions.cpp — see TestPlutoCompanions.h.

#include "TestPlutoCompanions.h"
#include "app/PlutoCompanions.h"

#include <QJsonDocument>
#include <QTest>

using namespace visivo::plutocompanions;

namespace {

QJsonObject object(const char *json)
{
    return QJsonDocument::fromJson(json).object();
}

// What the backend sends for rho.0000.dbl with its grid.out nowhere to be found.
const char *kIncomplete = R"({
    "data": "/runs/a/out/rho.0000.dbl", "complete": false, "deduced": false,
    "reason": "The grid.out that gives the grid was not found: choose it.",
    "files": [
      {"role": "out", "label": "dbl.out / flt.out", "required": false, "path": "",
       "how": "", "note": "optional: the variable is read from the file name and size"},
      {"role": "grid", "label": "grid.out", "required": true, "path": "",
       "how": "", "note": ""},
      {"role": "definitions", "label": "definitions.h / pluto.ini", "required": false,
       "path": "/runs/a/src/definitions.h", "how": "found", "note": ""}]})";

}   // namespace

void TestPlutoCompanions::parseStatus_readsTheRowsOfAnIncompleteOutput()
{
    const Status s = parseStatus(object(kIncomplete));
    QVERIFY(s.valid && s.present());
    QVERIFY(!s.complete && !s.deduced);
    QCOMPARE(s.rows.size(), 3);
    QCOMPARE(s.data, QStringLiteral("/runs/a/out/rho.0000.dbl"));
    QVERIFY(s.reason.contains(QStringLiteral("grid.out")));
    QVERIFY(s.row(QStringLiteral("grid")).required);
    QVERIFY(!s.row(QStringLiteral("out")).required);
    QCOMPARE(s.row(QStringLiteral("definitions")).path,
             QStringLiteral("/runs/a/src/definitions.h"));
    QCOMPARE(s.row(QStringLiteral("definitions")).how, QStringLiteral("found"));
    QVERIFY(s.row(QStringLiteral("nothing")).role.isEmpty());
}

void TestPlutoCompanions::parseStatus_hasNoRowsForAnythingElse()
{
    // A classify reply of any other file: the member is null or absent.
    QVERIFY(!parseStatus(QJsonValue()).present());
    QVERIFY(!parseStatus(QJsonValue(QJsonValue::Null)).present());
    QVERIFY(!parseStatus(object("{}")).present());
}

void TestPlutoCompanions::parseReply_carriesTheRefusalOfAChoice()
{
    const Status refused = parseReply(object(
            R"({"valid": false, "error": "grid.out: x.out is not a file this backend can read."})"));
    QVERIFY(!refused.valid);
    QVERIFY(refused.error.contains(QStringLiteral("grid.out")));

    const Status silent = parseReply(object(R"({"valid": false})"));
    QVERIFY(!silent.valid && !silent.error.isEmpty());

    QJsonObject ok;
    ok.insert(QStringLiteral("valid"), true);
    ok.insert(QStringLiteral("data"), QStringLiteral("/runs/a/out/rho.0000.dbl"));
    ok.insert(QStringLiteral("status"), object(kIncomplete));
    const Status kept = parseReply(ok);
    QVERIFY(kept.valid && kept.present());
    QCOMPARE(kept.data, QStringLiteral("/runs/a/out/rho.0000.dbl"));
}

void TestPlutoCompanions::missingRequired_followsWhatIsShown()
{
    const Status s = parseStatus(object(kIncomplete));
    QCOMPARE(missingRequired(s, {}), QStringList{ QStringLiteral("grid.out") });
    // Typed into the dialog: no longer missing; blanks do not count.
    QVERIFY(missingRequired(s, { { QStringLiteral("grid"), QStringLiteral("/runs/a/grid.out") } })
                    .isEmpty());
    QCOMPARE(missingRequired(s, { { QStringLiteral("grid"), QStringLiteral("  ") } }).size(), 1);
    // An optional one left empty is not asked for.
    QVERIFY(missingRequired(s, { { QStringLiteral("out"), QString() },
                                 { QStringLiteral("grid"), QStringLiteral("g") } })
                    .isEmpty());
}

void TestPlutoCompanions::howText_saysHowEachFileGotThere()
{
    Row row;
    row.required = true;
    QCOMPARE(howText(row), QStringLiteral("not found: choose it"));
    row.required = false;
    row.note = QStringLiteral("optional: gives the physical units");
    QCOMPARE(howText(row), row.note);
    row.path = QStringLiteral("/x/grid.out");
    row.how = QStringLiteral("saved");
    QCOMPARE(howText(row), QStringLiteral("kept for this run folder"));
    row.how = QStringLiteral("chosen");
    QCOMPARE(howText(row), QStringLiteral("chosen"));
    row.how = QStringLiteral("found");
    QCOMPARE(howText(row), QStringLiteral("found next to the data"));
}

void TestPlutoCompanions::choiceBody_carriesOnlyWhatWasChosen()
{
    Choice c;
    QVERIFY(c.isEmpty());
    QVERIFY(choiceBody(c).isEmpty());
    c.grid = QStringLiteral("/runs/a/grid.out");
    QVERIFY(!c.isEmpty());
    const QJsonObject body = choiceBody(c);
    QCOMPARE(body.keys(), QStringList{ QStringLiteral("grid") });
    QCOMPARE(body.value(QStringLiteral("grid")).toString(), c.grid);

    Choice all{ QStringLiteral("/o/dbl.out"), QStringLiteral("/o/grid.out"),
                QStringLiteral("/o/definitions.h"), {}, true };
    const QJsonObject full = choiceBody(all);
    QCOMPARE(full.size(), 4);
    QVERIFY(full.value(QStringLiteral("forget")).toBool());

    Choice forgetting;
    forgetting.forget = true;
    QVERIFY(!forgetting.isEmpty());

    // An emptied file is sent as "" (the backend forgets that one), not left out.
    Choice cleared;
    cleared.cleared = { QStringLiteral("definitions") };
    QVERIFY(!cleared.isEmpty());
    const QJsonObject body2 = choiceBody(cleared);
    QVERIFY(body2.contains(QStringLiteral("definitions")));
    QVERIFY(body2.value(QStringLiteral("definitions")).toString().isEmpty());
    // ...unless a path was chosen for the same role in the same request.
    cleared.definitions = QStringLiteral("/d.h");
    QCOMPARE(choiceBody(cleared).value(QStringLiteral("definitions")).toString(),
             QStringLiteral("/d.h"));
}

void TestPlutoCompanions::requestBody_isTheDataFileAndTheChoice()
{
    const QString data = QStringLiteral("/runs/a/out/rho.0000.dbl::pluto-var=rho");
    const QJsonObject bare = requestBody(data, Choice{});
    QCOMPARE(bare.value(QStringLiteral("path")).toString(), data);
    QVERIFY(!bare.contains(QStringLiteral("choice")));

    Choice c;
    c.definitions = QStringLiteral("/runs/a/src/definitions.h");
    const QJsonObject body = requestBody(data, c);
    QCOMPARE(body.value(QStringLiteral("choice")).toObject().value(
                     QStringLiteral("definitions")).toString(),
             c.definitions);
}

void TestPlutoCompanions::isPlutoPath_knowsReferencesAndViews()
{
    QVERIFY(isPlutoPath(QStringLiteral("/r/rho.0000.dbl::pluto-var=rho")));
    QVERIFY(isPlutoPath(QStringLiteral("/exports/pluto-cartesian/rho.pluto-cartesian.fits")));
    QVERIFY(!isPlutoPath(QStringLiteral("/r/rho.0000.dbl")));
    QVERIFY(!isPlutoPath(QStringLiteral("/r/cube.fits")));
}

void TestPlutoCompanions::needsReopen_isForTheGridAndTheOutOnly()
{
    Choice c;
    c.definitions = QStringLiteral("/d.h");
    QVERIFY(needsReopen(c).isEmpty());       // units are read again at once
    c.grid = QStringLiteral("/g.out");
    QVERIFY(!needsReopen(c).isEmpty());
    Choice o;
    o.out = QStringLiteral("/dbl.out");
    QVERIFY(!needsReopen(o).isEmpty());
    Choice f;
    f.forget = true;
    QVERIFY(!needsReopen(f).isEmpty());
    Choice g;
    g.cleared = { QStringLiteral("grid") };
    QVERIFY(!needsReopen(g).isEmpty());
    Choice d;
    d.cleared = { QStringLiteral("definitions") };
    QVERIFY(needsReopen(d).isEmpty());
}
